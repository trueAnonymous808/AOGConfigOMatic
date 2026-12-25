// GNSS bridge glue (added, not in the original AgOpenGPS Boards firmware):
//  - raw RTCM / UBX-RXM measurement frames of the position receiver -> AgIO (TDCP)
//  - receiver answers to configuration commands -> AgIO in PGN 0xB0
//  - commands for the heading receiver (GPS2) <- AgIO on UDP port 2234 (GPS1 keeps using the NTRIP port 2233)
//  - firmware update over Ethernet from AgIO (AogNetUpdate.h, UDP port 2235)
//  - UM982 dual antenna: $GNHPR heading / roll used as the dual heading, as an F9P RELPOSNED would be

AogGnssBridge gnss1, gnss2;
AogNetUpdate netUpdate;                   // firmware update over Ethernet (UDP 2235)
#ifdef ARDUINO_TEENSY41
EthernetUDP Eth_udpGps2Cmd;               // In port 2234: bytes for the heading receiver
#endif
const unsigned int AOGGps2CmdPort = 2234;
char Eth_GPS2_packetBuffer[serial_buffer_size];

// Receiver speed search (added, AogGnssAutoBaud.h): each receiver is found at whatever speed it is set to and set to
// baudGPS; the position receiver also gets GGA / VTG at 10 Hz when it does not send them. Not while a port is passed
// through to USB (the configuration utility owns the receiver then). SerialGPS / SerialGPS2 are whichever ports
// they point to.
AogGnssAutoBaud gpsBaud1, gpsBaud2;
void gpsBaud1Begin(uint32_t baud) { SerialGPS->begin(baud); }
void gpsBaud2Begin(uint32_t baud) { SerialGPS2->begin(baud); }
void gpsBaud1Write(const uint8_t* data, size_t len) { SerialGPS->write(data, len); }
void gpsBaud2Write(const uint8_t* data, size_t len) { SerialGPS2->write(data, len); }
void gpsBaudLog1(const char* text, uint32_t value) { Serial.print("GPS1 "); Serial.print(text); Serial.print(' '); Serial.println(value); }
void gpsBaudLog2(const char* text, uint32_t value) { Serial.print("GPS2 "); Serial.print(text); Serial.print(' '); Serial.println(value); }
bool gnssBaudSearching() { return gpsBaud1.searching(); }

// Port search (added, AogGnssPorts.h): when the position receiver is not on Serial7, it is looked for on Serial2 (the
// heading receiver's, while none sends there; the T4.0 / Basic Panda boards have the GPS there) and Serial3 (the
// radio's: RTCM alone is never taken for a receiver). This replaces the old Serial2 / Serial7 swap. Not Serial4
// (16/17: Wire1), Serial6 (pin 24: pressure sensor) or Serial8 (pin 34: work switch); not Serial1 / Serial5 either,
// their use on these boards is not known.
HardwareSerial* const gpsPorts[] = { &Serial7, &Serial2, &Serial3 };
const char* const gpsPortNames[] = { "Serial7", "Serial2", "Serial3" };

void gnssBridgeSend(const uint8_t* data, size_t len)
{
#ifdef ARDUINO_TEENSY41
    if (!Ethernet_running) return;   // nobody to send to: a T4.0 or Ethernet not up
    Eth_udpPAOGI.beginPacket(Eth_ipDestination, portDestination);
    Eth_udpPAOGI.write(data, len);
    Eth_udpPAOGI.endPacket();
#endif
}

// IMU summary (added): the I2C BNO085 sends two reports now (rotation and acceleration) - a few packets read, the
// newest of each kept; a sensor that started again is told anew what to report
AogImuReader imuReader;
bool imuSummaryI2cAvailable()
{
    return imuReader.read(bno08x, REPORT_INTERVAL, millis());
}

// TM171 IMU (added, AogTm171.h): found in the heading receiver's socket (whether these boards have a serial IMU port is
// not known); once taken it is the IMU, in the variables the I2C BNO08x fills. Silent: no IMU, until it sends again.
void imuTm171Poll()
{
    if (AogTm171Ports::poll(watchdogTimer < WATCHDOG_THRESHOLD, false))
    {
        imuSummary.restart();
        useCMPS = false;
    }
    AogTm171Reading r;
    if (tm171.next(r))
    {
        yaw = (int16_t)(r.headingDeg * 10);
        correctionHeading = (r.headingDeg > 180 ? r.headingDeg - 360 : r.headingDeg) * DEG_TO_RAD;
        roll = (steerConfig.IsUseY_Axis ? r.pitchDeg : r.rollDeg) * 10;
        pitch = (steerConfig.IsUseY_Axis ? r.rollDeg : r.pitchDeg) * 10;
        imuSummary.add(r.headingDeg, roll * 0.1f, 3);
    }
    if (tm171.used()) useBNO08x = tm171.alive(millis());
    AogTm171Ports::fellSilent();
}

void gnssBridgeText1(char c)
{
    parser << c;
}

// UM982 HPR: the receiver turns its heading to the tractor's already (CONFIG HEADING OFFSET 90 / TRACTOR).
// Only a fixed dual solution makes the dual mode; without one (a single antenna, or the heading lost) the position
// goes on as with a single antenna - see gnssBridgeDualWatch.
bool hprDual = false;
uint32_t hprSeenMs = 0;

void gnssBridgeHpr(float headingDeg, float pitchDeg, float rollDeg, int quality)
{
    if (quality != 4) return;
    hprSeenMs = millis();
    hprDual = true;
    useDual = true;
    double h = headingDeg;
    while (h >= 360) h -= 360;
    while (h < 0) h += 360;
    heading = h;
    // tractor mode reports the side tilt as roll; without it the baseline's pitch is the side tilt
    rollDual = rollDeg != 0 ? rollDeg : pitchDeg;
#ifdef GPSGREEN_LED
    digitalWrite(GPSGREEN_LED, HIGH);
#endif
    imuHandler();
    dualReadyRelPos = true;
}

// no fixed dual heading from the HPR for 1.5 s: back to the single antenna way, so the position never stops
void gnssBridgeDualWatch()
{
    if (hprDual && millis() - hprSeenMs > 1500)
    {
        hprDual = false;
        useDual = false;
        dualReadyRelPos = false;
        dualReadyGGA = false;
    }
}

// ---- firmware update over the network (added) ----

// erasing / installing stops the loop for seconds: never while the module steers or the tractor moves (PGN 254)
bool netUpdateAllowed()
{
    return watchdogTimer >= WATCHDOG_THRESHOLD && gpsSpeed < 0.5f;
}

// every steering output off, as when AgOpenGPS stops steering: the driver's enable / relay off and the PWM 0 (the
// Keya gets its disable command from motorDrive)
void netUpdateStopOutputs()
{
    watchdogTimer = WATCHDOG_FORCE_VALUE;
    if (steerConfig.CytronDriver) digitalWrite(PWM2_RPWM, steerConfig.IsRelayActiveHigh ? 1 : 0);
    else digitalWrite(DIR1_RL_ENABLE, 0);
    pwmDrive = 0;
    motorDrive();
}

void gnssBridgeSetup()
{
    gnss1.begin(1, true, gnssBridgeSend, gnssBridgeText1, gnssBridgeHpr);
    gnss2.begin(2, false, gnssBridgeSend, nullptr, nullptr);
    gpsBaud1.begin(baudGPS, true, gpsBaud1Begin, gpsBaud1Write, gpsBaudLog1, millis());
    gpsBaud2.begin(baudGPS, false, gpsBaud2Begin, gpsBaud2Write, gpsBaudLog2, millis());
    AogGnssPorts::setup(gpsBaud1, &gpsBaud2, SerialGPS, &SerialGPS2, &SerialRTK, baudRTK, gpsPorts, gpsPortNames,
                        sizeof(gpsPorts) / sizeof(gpsPorts[0]));
    AogTm171Ports::setup(nullptr, &SerialGPS2, &gpsBaud2);
#ifdef ARDUINO_TEENSY41
    if (Ethernet_running) netUpdate.begin("AIO v2.5 (OTA & RawGNSS), " __DATE__ " " __TIME__, netUpdateAllowed, netUpdateStopOutputs);
    if (Ethernet_running && Eth_udpGps2Cmd.begin(AOGGps2CmdPort))
    {
        Serial.print("Ethernet GPS2 command UDP listening to port: ");
        Serial.println(AOGGps2CmdPort);
    }
#endif
}

void gnssBridgeFeed1(uint8_t b)
{
    gpsBaud1.feed(b);
    gnss1.feed(b);
}

void gnssBridgeFeed2(uint8_t b)
{
    AogTm171Ports::heard(b);
    gpsBaud2.feed(b);
    gnss2.feed(b);
}

// commands from AgIO for the heading receiver
void gnssBridgeReceive()
{
    if (!passThroughGPS && !passThroughGPS2)
    {
        gpsBaud1.poll(millis());
        AogGnssPorts::poll();
    }
    if (!passThroughGPS2 && AogGnssPorts::gps2Free()) gpsBaud2.poll(millis());
    gnssBridgeDualWatch();
#ifdef ARDUINO_TEENSY41
    // parsePacket() blocks when Ethernet is not running
    if (!Ethernet_running) return;
    netUpdate.poll();
    unsigned int len = Eth_udpGps2Cmd.parsePacket();
    if (len == 0) return;
    if (len > serial_buffer_size) len = serial_buffer_size;
    Eth_udpGps2Cmd.read(Eth_GPS2_packetBuffer, len);
    if (AogGnssPorts::gps2Free()) SerialGPS2->write(Eth_GPS2_packetBuffer, len);
#endif
}
