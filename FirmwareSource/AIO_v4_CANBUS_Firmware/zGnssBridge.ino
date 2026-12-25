// GNSS bridge glue (added, not in the original AgOpenGPS Boards firmware):
//  - raw RTCM / UBX-RXM measurement frames of the position receiver -> AgIO (TDCP)
//  - receiver answers to configuration commands -> AgIO in PGN 0xB0
//  - commands for the heading receiver (GPS2) <- AgIO on UDP port 2234 (GPS1 keeps using the NTRIP port 2233)
//  - firmware update over Ethernet from AgIO (AogNetUpdate.h, UDP port 2235)
//  - UM982 dual antenna: $GNHPR heading / roll used as the dual heading, as an F9P RELPOSNED would be
// The forwarding modes (gpsMode 1 / 2) pass the receiver's stream through the bridge as well: AgIO gets whole NMEA
// lines and whole binary frames (it threw a line away when a chunk began inside a frame), the firmware parses
// nothing itself there, and the receiver's speed and port are left alone. The network update works in every mode.

AogGnssBridge gnss1, gnss2;
AogNetUpdate netUpdate;                   // firmware update over Ethernet (UDP 2235)
#ifdef isAllInOneBoard
EthernetUDP Eth_udpGps2Cmd;               // In port 2234: bytes for the heading receiver
#endif
const unsigned int AOGGps2CmdPort = 2234;
char Eth_GPS2_packetBuffer[512];

// Receiver speed search (added, AogGnssAutoBaud.h): each receiver is found at whatever speed it is set to and set to
// 460800 in both Panda / dual modes, as on the AiO (mode 3 at 115200 once set an F9P found at 460800 to 115200 for
// good, too slow for the raw data); the position receiver also gets GGA / VTG at 10 Hz when it does not send them.
// Only in the Panda / dual modes (polled from Panda_GPS): the forwarding modes are left alone.
AogGnssAutoBaud gpsBaud1, gpsBaud2;
void gpsBaud1Begin(uint32_t baud) { GPS.begin(baud); }
void gpsBaud1Write(const uint8_t* data, size_t len) { GPS.write(data, len); }
void gpsBaudLog1(const char* text, uint32_t value) { Serial.print("GPS1 "); Serial.print(text); Serial.print(' '); Serial.println(value); }
bool gnssBaudSearching() { return gpsBaud1.searching(); }   // corrections wait while the speed is searched
#ifdef isAllInOneBoard
void gpsBaud2Begin(uint32_t baud) { GPS_Dual.begin(baud); }
void gpsBaud2Write(const uint8_t* data, size_t len) { GPS_Dual.write(data, len); }
void gpsBaudLog2(const char* text, uint32_t value) { Serial.print("GPS2 "); Serial.print(text); Serial.print(' '); Serial.println(value); }
#endif

// Port search (added, AogGnssPorts.h): when the position receiver is not on its usual port, it is looked for on the
// other ports this firmware knows: All-In-One: Serial2 (the heading receiver's, while none sends there) and Serial3
// (the radio's: RTCM alone is never taken for a receiver). Not Serial1 (pins 0/1: CAN2, the ISO bus), Serial5 (the
// serial IMU), Serial6 (pin 24: engage LED), Serial8 (pin 34: work switch) or Serial4 (16/17: not known).
// CommonRail board: Serial7 (the radio's) only; Serial2 is the switches there (pins 7 / 8).
#ifdef isAllInOneBoard
HardwareSerial* const gpsPorts[] = { &Serial7, &Serial2, &Serial3 };
const char* const gpsPortNames[] = { "Serial7", "Serial2", "Serial3" };
#else
HardwareSerial* const gpsPorts[] = { &Serial3, &Serial7 };
const char* const gpsPortNames[] = { "Serial3", "Serial7" };
#endif

void gnssBridgeSend(const uint8_t* data, size_t len)
{
    Udp.beginPacket(ipDestination, AOGPort);
    Udp.write(data, len);
    Udp.endPacket();
}

// ---- forwarding modes (gpsMode 1 / 2) ----

bool gnssForwarding() { return gpsMode == 1 || gpsMode == 2; }

char forwardLine[256];
size_t forwardLen = 0;
bool forwardInLine = false;

// the text the bridge passes on, gathered into whole lines ($ or # to the line end), one datagram each
void gnssForwardText(char c)
{
    uint8_t b = (uint8_t)c;
    if (b == '$' || b == '#')
    {
        forwardInLine = true;
        forwardLen = 0;
    }
    if (!forwardInLine) return;
    if ((b < 0x20 || b > 0x7E) && b != '\r' && b != '\n') { forwardInLine = false; return; }   // not a line
    if (forwardLen >= sizeof(forwardLine)) { forwardInLine = false; return; }                // too long
    forwardLine[forwardLen++] = c;
    if (b == '\n')
    {
        gnssBridgeSend((const uint8_t*)forwardLine, forwardLen);
        forwardInLine = false;
    }
}

// any other checked UBX frame (NAV-PVT, ...): on to AgIO whole, as the stream had it
void gnssForwardUbx(const uint8_t* frame, size_t len)
{
    AogGnssBridge::sendSplit(gnssBridgeSend, frame, len);
}

// every byte the receiver sends in the forwarding modes
void gnssForwardFeed(uint8_t b)
{
    gnss1.feed(b);
}

// ---- firmware update over the network (added) ----

// erasing / installing stops the loop for seconds: never while the module steers or the tractor moves (PGN 254)
bool netUpdateAllowed()
{
    return watchdogTimer >= WATCHDOG_THRESHOLD && gpsSpeed < 0.5f;
}

// every steering output off: CAN steering off (one setCurve frame with "not steering" goes out at once), the safety
// valve off, the PWM output 0
void netUpdateStopOutputs()
{
    watchdogTimer = WATCHDOG_FORCE_VALUE;
    intendToSteer = 0;
    digitalWrite(PWM2_RPWM, 0);
    if (Brand != 7)
    {
        pwmDrive = 0;
        motorDrive();
    }
    VBus_Send();
}

// IMU summary (added): every serial BNO085 reading (100 Hz) into the summary sent with the next fix
void imuSummaryRvc()
{
    float h = bnoData.yawX100 * 0.01f;   // the raw yaw, 0.01 degree steps
    if (h < 0) h += 360;
    float r = (steerConfig.IsUseY_Axis ? bnoData.rollX10 : bnoData.pitchX10) * 0.1f;   // the roll as the PANDA has it
    imuSummary.add(h, r, 1, bnoData.accX * MILLI_G_TO_MS2, bnoData.accY * MILLI_G_TO_MS2, bnoData.accZ * MILLI_G_TO_MS2);
}

// IMU summary (added): the I2C BNO085 sends two reports now (rotation and acceleration) - a few packets read, the
// newest of each kept; a sensor that started again is told anew what to report
AogImuReader imuReader;
bool imuSummaryI2cAvailable()
{
    return imuReader.read(bno08x, GYRO_LOOP_TIME, millis());
}

// TM171 IMU (added, AogTm171.h): found on the serial IMU port or, on the All-In-One board, in the heading receiver's
// socket; once taken it is the IMU, in the variables the I2C BNO08x fills. Silent: no IMU, until it sends again.
void imuTm171Poll()
{
    if (AogTm171Ports::poll(watchdogTimer < WATCHDOG_THRESHOLD, bnoI2C))
    {
        imuSummary.restart();
        useBNO08xRVC = false;
    }
    AogTm171Reading r;
    if (tm171.next(r))
    {
        yaw = (int16_t)(r.headingDeg * 10);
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

void gnssBridgeSetup()
{
    gnss2.begin(2, false, gnssBridgeSend, nullptr, nullptr);
    if (gnssForwarding())
    {
        // the stream to AgIO in whole lines and frames; the speed search and the port search are not run
        gnss1.begin(1, true, gnssBridgeSend, gnssForwardText, nullptr, gnssForwardUbx);
        gpsBaud1.begin(gpsMode == 1 ? 115200 : 460800, true, gpsBaud1Begin, gpsBaud1Write, gpsBaudLog1, millis());
    }
    else
    {
        gnss1.begin(1, true, gnssBridgeSend, gnssBridgeText1, gnssBridgeHpr);
        // 460800 in both Panda modes, as on the AiO: mode 3 opened the ports at 115200, they follow now; a receiver
        // still at 115200 is found there by the search and set to 460800 (one that does not follow is used as it is)
        const uint32_t gpsTarget = 460800;
        if (gpsMode == 3)
        {
            gpsBaud1Begin(gpsTarget);
#ifdef isAllInOneBoard
            gpsBaud2Begin(gpsTarget);
#endif
        }
        gpsBaud1.begin(gpsTarget, true, gpsBaud1Begin, gpsBaud1Write, gpsBaudLog1, millis());
#ifdef isAllInOneBoard
        gpsBaud2.begin(gpsTarget, false, gpsBaud2Begin, gpsBaud2Write, gpsBaudLog2, millis());
        AogGnssPorts::setup(gpsBaud1, &gpsBaud2, gpsPort, &gpsDualPort, &GPS_RTK, RTK_Baud, gpsPorts, gpsPortNames,
                            sizeof(gpsPorts) / sizeof(gpsPorts[0]));
        AogTm171Ports::setup(SerialIMU, &gpsDualPort, &gpsBaud2);
#else
        AogGnssPorts::setup(gpsBaud1, nullptr, gpsPort, nullptr, &GPS_RTK, RTK_Baud, gpsPorts, gpsPortNames,
                            sizeof(gpsPorts) / sizeof(gpsPorts[0]));
        AogTm171Ports::setup(SerialIMU, nullptr, nullptr);
#endif
    }
    netUpdate.begin("CANBUS All-In-One (OTA & RawGNSS), " __DATE__ " " __TIME__, netUpdateAllowed, netUpdateStopOutputs);
#ifdef isAllInOneBoard
    if (Eth_udpGps2Cmd.begin(AOGGps2CmdPort))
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
    gpsBaud1.poll(millis());
    AogGnssPorts::poll();
#ifdef isAllInOneBoard
    if (AogGnssPorts::gps2Free()) gpsBaud2.poll(millis());
#endif
    gnssBridgeDualWatch();
    gnssBridgeNetwork();
}

// the network update and the heading receiver's commands: in every GPS mode
void gnssBridgeNetwork()
{
    netUpdate.poll();
#ifdef isAllInOneBoard
    unsigned int len = Eth_udpGps2Cmd.parsePacket();
    if (len == 0) return;
    if (len > sizeof(Eth_GPS2_packetBuffer)) len = sizeof(Eth_GPS2_packetBuffer);
    Eth_udpGps2Cmd.read(Eth_GPS2_packetBuffer, len);
    if (AogGnssPorts::gps2Free()) GPS_Dual.write(Eth_GPS2_packetBuffer, len);
#endif
}
