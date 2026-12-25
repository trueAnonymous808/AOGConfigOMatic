// GNSS bridge glue (added, not in the original firmware):
//  - raw RTCM / UBX-RXM measurement frames of the position receiver -> AgIO (TDCP)
//  - receiver answers to configuration commands -> AgIO in PGN 0xB0 (position receiver: commands on the NTRIP
//    port 2233; heading receiver: UDP port 2234)
//  - a second F9P on Serial2 (dual antenna with two F9Ps): its NAV-RELPOSNED becomes the dual heading and roll,
//    as in the AgOpenGPS AIO firmware
//  - firmware update over Ethernet from AgIO (AogNetUpdate.h, UDP port 2235)
// The firmware's own NMEA parser keeps handling GGA / VTG / HPR (UM982). Single or dual antenna is found as it runs.

AogGnssBridge gnss1, gnss2;
AogNetUpdate netUpdate;                   // firmware update over Ethernet (UDP 2235)
HardwareSerial* SerialGPS2 = &Serial2;    // the heading F9P of a two-F9P dual antenna (AiO board GPS2)
EthernetUDP Eth_udpGps2Cmd;               // In port 2234: bytes for the heading receiver
const unsigned int AOGGps2CmdPort = 2234;
char Eth_GPS2_packetBuffer[512];

// Receiver speed search (added, AogGnssAutoBaud.h): each receiver is found at whatever speed it is set to and set to
// baudGPS (at any time, not only at start as um982Autoconfig does); the position receiver also gets GGA / VTG at
// 10 Hz when it does not send them. Not in udpPassthrough (the receiver sends KSXT only then).
AogGnssAutoBaud gpsBaud1, gpsBaud2;
void gpsBaud1Begin(uint32_t baud) { SerialGPS->begin(baud); }
void gpsBaud2Begin(uint32_t baud) { SerialGPS2->begin(baud); }
void gpsBaud1Write(const uint8_t* data, size_t len) { SerialGPS->write(data, len); }
void gpsBaud2Write(const uint8_t* data, size_t len) { SerialGPS2->write(data, len); }
void gpsBaudLog1(const char* text, uint32_t value) { Serial.print("GPS1 "); Serial.print(text); Serial.print(' '); Serial.println(value); }
bool gnssBaudSearching() { return gpsBaud1.searching(); }   // corrections wait while the speed is searched
void gpsBaudLog2(const char* text, uint32_t value) { Serial.print("GPS2 "); Serial.print(text); Serial.print(' '); Serial.println(value); }

// Port search (added, AogGnssPorts.h): when the position receiver is not on Serial7 (a board wired another way than
// the AiO), it is looked for on the other serial ports this firmware leaves free or knows. Not Serial4 (16/17: Wire1),
// Serial6 (24/25: pin 24 is the pressure sensor, A10), Serial8 (34/35: pin 34 is the work switch) or Serial5 (20/21:
// the IMU socket on the AiO board: a TM171 or a BNO085 in RVC mode is listened for there).
// On all but Serial7 the search only listens (Serial1 = pins 0/1 is CAN2 on the AiO board).
HardwareSerial* const gpsPorts[] = { &Serial7, &Serial2, &Serial1, &Serial3 };
const char* const gpsPortNames[] = { "Serial7", "Serial2", "Serial1", "Serial3" };
bool rtkRadioFree() { return AogGnssPorts::radioFree(); }   // the radio input, unless the receiver is on its port

void gnssBridgeSend(const uint8_t* data, size_t len)
{
    if (!Ethernet_running) return;
    Eth_udpPAOGI.beginPacket(Eth_ipDestination, portDestination);
    Eth_udpPAOGI.write(data, len);
    Eth_udpPAOGI.endPacket();
}

// IMU summary (added): the I2C BNO085 sends two reports now (rotation and acceleration) - a few packets read, the
// newest of each kept; a sensor that started again is told anew what to report
AogImuReader imuReader;
bool imuSummaryI2cAvailable()
{
    return imuReader.read(bno08x, REPORT_INTERVAL, millis());
}

// TM171 IMU (added, AogTm171.h): found on Serial5 or in the heading receiver's socket; once taken it is the IMU, in the
// variables the I2C BNO08x fills. Silent: no IMU, until it sends again.
void imuTm171Poll()
{
    if (AogTm171Ports::poll(watchdogTimer < WATCHDOG_THRESHOLD, bnoI2C))
    {
        imuSummary.restart();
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

// added: the serial IMU port: a TM171, or a BNO08x in RVC mode when none answered on I2C
void imuSerialPoll()
{
    imuTm171Poll();
    if (tm171.used() || bnoI2C) return;
    if (rvc.read(&bnoData))
    {
        rvcSeenMs = millis();
        float h = bnoData.yawX100 * 0.01f;
        correctionHeading = h * DEG_TO_RAD;
        if (h < 0) h += 360;
        yaw = bnoData.yawX10;
        roll = steerConfig.IsUseY_Axis ? bnoData.rollX10 : bnoData.pitchX10;   // the axes as in the AiO firmware
        pitch = steerConfig.IsUseY_Axis ? bnoData.pitchX10 : bnoData.rollX10;
        imuSummary.add(h, roll * 0.1f, 1, bnoData.accX * MILLI_G_TO_MS2, bnoData.accY * MILLI_G_TO_MS2, bnoData.accZ * MILLI_G_TO_MS2);
    }
    useBNO08x = rvcSeenMs != 0 && millis() - rvcSeenMs <= AogTm171::SilentMs;
}

// there was a serial IMU and it does not send now
bool imuLost()
{
    return !useBNO08x && (tm171.used() || rvcSeenMs != 0);
}

void gnssBridgeText1(char c)
{
    parser << c;
}

static int32_t relPosI32(const uint8_t* f, int o)
{
    return (int32_t)f[o] | ((int32_t)f[o + 1] << 8) | ((int32_t)f[o + 2] << 16) | ((int32_t)f[o + 3] << 24);
}

// UBX-NAV-RELPOSNED of the heading F9P (offsets in the whole frame, as the AIO firmware reads it)
void gnssBridgeRelPos(const uint8_t* f, size_t len)
{
    if (len < 72 || f[2] != 0x01 || f[3] != 0x3C) return;
    uint32_t flags = f[66];
    bool gnssFixOk = flags & 1, diffSoln = flags & 2, relPosValid = flags & 4;
    int carrSoln = (flags & 24) >> 3;
    // only a fixed solution makes the dual mode; without one the single antenna way goes on
    if (!gnssFixOk || !diffSoln || !relPosValid || carrSoln != 2) return;

    double h = relPosI32(f, 30) * 0.00001 + 90;   // antennas left / right: the tractor's heading is 90 degrees on
    while (h >= 360) h -= 360;
    while (h < 0) h += 360;
    double baseline = relPosI32(f, 26) + (int8_t)f[41] * 0.01;   // cm
    double relPosD = relPosI32(f, 22) + (int8_t)f[40] * 0.01;
    if (baseline == 0) baseline = 0.01;
    double ratio = relPosD / baseline;
    if (ratio > 1) ratio = 1;
    if (ratio < -1) ratio = -1;

    heading = h;
    rollDual = asin(ratio) * -RAD_TO_DEG;
    headingcorr = 900;   // antennas left / right (the IMU fusion corrects its roll for that)
    dualSeenMs = systick_millis_count;
    makeOGI = true;
    digitalWrite(GPSRED_LED, LOW);
    digitalWrite(GPSGREEN_LED, HIGH);
    if (useBNO08x && baseLineCheck)
    {
        imuDualDelta();          // the IMU runs, corrected by this dual reading
        dualReadyRelPos = false;
    }
    else
    {
        imuHandler();            // the dual data direct
        dualReadyRelPos = true;
    }
}

uint8_t GPS2bridgeRx[2048];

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
    gnss1.begin(1, true, gnssBridgeSend, gnssBridgeText1, nullptr);
    gnss2.begin(2, false, gnssBridgeSend, nullptr, nullptr, gnssBridgeRelPos);
    SerialGPS2->begin(baudGPS);
    SerialGPS2->addMemoryForRead(GPS2bridgeRx, sizeof(GPS2bridgeRx));
    gpsBaud1.begin(baudGPS, true, gpsBaud1Begin, gpsBaud1Write, gpsBaudLog1, millis());
    gpsBaud2.begin(baudGPS, false, gpsBaud2Begin, gpsBaud2Write, gpsBaudLog2, millis());
    AogGnssPorts::setup(gpsBaud1, &gpsBaud2, SerialGPS, &SerialGPS2, &SerialRTK, baudRTK, gpsPorts, gpsPortNames,
                        sizeof(gpsPorts) / sizeof(gpsPorts[0]));
    AogTm171Ports::setup(&Serial5, &SerialGPS2, &gpsBaud2);
    if (Ethernet_running)
    {
        netUpdate.begin(FIRMWARE_NAME ", " __DATE__ " " __TIME__, netUpdateAllowed, netUpdateStopOutputs);
        if (Eth_udpGps2Cmd.begin(AOGGps2CmdPort))
        {
            Serial.print("Ethernet GPS2 command UDP listening to port: ");
            Serial.println(AOGGps2CmdPort);
        }
    }
}

void gnssBridgeFeed1(uint8_t b)
{
    gpsBaud1.feed(b);
    gnss1.feed(b);
}

// added: no GGA for 2 s - the GPS LED goes off (it stayed lit for good before). Not in udpPassthrough, where the
// LED follows the passed-through sentences.
void gnssBridgeLedTimeout()
{
    if (udpPassthrough || systick_millis_count - gpsReadyTime <= 2000) return;
    digitalWrite(GPSRED_LED, LOW);
    digitalWrite(GPSGREEN_LED, LOW);
}

void gnssBridgeReceive()
{
    gnssBridgeLedTimeout();
    if (!udpPassthrough)
    {
        gpsBaud1.poll(millis());
        AogGnssPorts::poll();
    }

    // the heading F9P, when there is one (not while the position receiver is looked for on its port)
    if (AogGnssPorts::gps2Free())
    {
        gpsBaud2.poll(millis());
        for (int n = 0; n < 512 && SerialGPS2->available(); n++)
        {
            uint8_t b = SerialGPS2->read();
            AogTm171Ports::heard(b);
            gpsBaud2.feed(b);
            gnss2.feed(b);
        }
    }

    // parsePacket() blocks when Ethernet is not running
    if (!Ethernet_running) return;
    netUpdate.poll();
    unsigned int len = Eth_udpGps2Cmd.parsePacket();
    if (len == 0) return;
    if (len > sizeof(Eth_GPS2_packetBuffer)) len = sizeof(Eth_GPS2_packetBuffer);
    Eth_udpGps2Cmd.read(Eth_GPS2_packetBuffer, len);
    if (AogGnssPorts::gps2Free()) SerialGPS2->write(Eth_GPS2_packetBuffer, len);
}
