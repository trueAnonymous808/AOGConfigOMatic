// GNSS bridge glue (added, not in the original AgOpenGPS Boards firmware):
//  - raw RTCM / UBX-RXM measurement frames of the position receiver -> AgIO (TDCP)
//  - receiver answers to configuration commands -> AgIO in PGN 0xB0
//  - commands for the heading receiver (GPS2) <- AgIO on UDP port 2234 (GPS1 keeps using the NTRIP port 2233)
//  - firmware update over Ethernet from AgIO (AogNetUpdate.h, UDP port 2235)
//  - UM982 dual antenna: $GNHPR heading / roll used as the dual heading, as an F9P RELPOSNED would be
// Only in the Panda / dual GPS modes: the forwarding modes send the receiver's lines on as they come.

AogGnssBridge gnss1, gnss2;
AogNetUpdate netUpdate;                   // firmware update over Ethernet (UDP 2235)
#ifdef isAllInOneBoard
EthernetUDP Eth_udpGps2Cmd;               // In port 2234: bytes for the heading receiver
#endif
const unsigned int AOGGps2CmdPort = 2234;
char Eth_GPS2_packetBuffer[512];

// Receiver speed search (added, AogGnssAutoBaud.h): each receiver is found at whatever speed it is set to and set to
// the speed of the GPS mode (3: 115200, 4: 460800); the position receiver also gets GGA / VTG at 10 Hz when it does
// not send them. Only in the Panda / dual modes (polled from Panda_GPS): the forwarding modes are left alone.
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

// IMU summary (added): every serial BNO085 reading (100 Hz) into the summary sent with the next fix
void imuSummaryRvc()
{
    float h = bnoData.yawX100 * 0.01f;   // the raw yaw, 0.01 degree steps
    if (h < 0) h += 360;
    float r = (steerConfig.IsUseY_Axis ? bnoData.rollX10 : bnoData.pitchX10) * 0.1f;   // the roll as the PANDA has it
    imuSummary.add(h, r, 1, bnoData.accX * MILLI_G_TO_MS2, bnoData.accY * MILLI_G_TO_MS2, bnoData.accZ * MILLI_G_TO_MS2);
}

// IMU summary (added): the I2C BNO085 sends two reports now (rotation and acceleration) - a few packets read, the
// newest of each kept
bool imuSummaryI2cAvailable()
{
    bool any = false;
    for (int k = 0; k < 3 && bno08x.dataAvailable(); k++) any = true;
    return any;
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
    gnss1.begin(1, true, gnssBridgeSend, gnssBridgeText1, gnssBridgeHpr);
    gnss2.begin(2, false, gnssBridgeSend, nullptr, nullptr);
    uint32_t gpsSpeed = (gpsMode == 1 || gpsMode == 3) ? 115200 : 460800;   // as GPS_setup opened the ports
    gpsBaud1.begin(gpsSpeed, true, gpsBaud1Begin, gpsBaud1Write, gpsBaudLog1, millis());
#ifdef isAllInOneBoard
    gpsBaud2.begin(gpsSpeed, false, gpsBaud2Begin, gpsBaud2Write, gpsBaudLog2, millis());
#endif
#ifdef isAllInOneBoard
    AogGnssPorts::setup(gpsBaud1, &gpsBaud2, gpsPort, &gpsDualPort, &GPS_RTK, RTK_Baud, gpsPorts, gpsPortNames,
                        sizeof(gpsPorts) / sizeof(gpsPorts[0]));
#else
    AogGnssPorts::setup(gpsBaud1, nullptr, gpsPort, nullptr, &GPS_RTK, RTK_Baud, gpsPorts, gpsPortNames,
                        sizeof(gpsPorts) / sizeof(gpsPorts[0]));
#endif
    netUpdate.begin("CANBUS All-In-One (OTA & RawGNSS), " __DATE__);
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
    netUpdate.poll();
#ifdef isAllInOneBoard
    unsigned int len = Eth_udpGps2Cmd.parsePacket();
    if (len == 0) return;
    if (len > sizeof(Eth_GPS2_packetBuffer)) len = sizeof(Eth_GPS2_packetBuffer);
    Eth_udpGps2Cmd.read(Eth_GPS2_packetBuffer, len);
    if (AogGnssPorts::gps2Free()) GPS_Dual.write(Eth_GPS2_packetBuffer, len);
#endif
}
