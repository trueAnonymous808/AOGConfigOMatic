
#ifdef isAllInOneBoard
// added: GPS and GPS_Dual are pointers now, so the port search (AogGnssPorts.h) can move them; the names stay
HardwareSerial* gpsPort = &Serial7;
HardwareSerial* gpsDualPort = &Serial2;
#define GPS (*gpsPort)
#define GPS_Dual (*gpsDualPort)
#define GPS_RTK Serial3
#define RTK_Baud 115200
#else
HardwareSerial* gpsPort = &Serial3;   // added: a pointer, as above
#define GPS (*gpsPort)
#define GPS_RTK Serial7
#define RTK_Baud 115200
#endif // isAllInOneBoard

char rxbuffer[8192];        //Extra serial rx buffer (bigger: raw measurements for TDCP come too)
char txbuffer[1023];        //Extra serial tx buffer

char rxbuffer_GPS_Dual[512];   //Extra serial rx buffer
char rxbuffer_RTK[1023];       //Extra serial rx buffer

char nmeaBuffer[200];
int count=0;
bool stringComplete = false;

int test = 0;

byte CK_A = 0;
byte CK_B = 0;
byte ackPacket[72] = { 0xB5, 0x62, 0x01, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

int relposnedByteCount = 0;

//**************************************************************

void GPS_setup()
{
  if(gpsMode == 1 || gpsMode == 3)  GPS.begin(115200);
  else GPS.begin(460800);
  GPS.addMemoryForRead(rxbuffer, sizeof(rxbuffer));
  GPS.addMemoryForWrite(txbuffer, 1023);

  GPS_RTK.begin(RTK_Baud);
  GPS_RTK.addMemoryForRead(rxbuffer_RTK, 1023);

  // the dash means wildcard
  parser.setErrorHandler(errorHandler);
  parser.addHandler("G-GGA", GGA_Handler);
  parser.addHandler("G-VTG", VTG_Handler);
  parser.addHandler("G-ZDA", ZDA_Handler);

 #ifdef isAllInOneBoard
    if (gpsMode == 1 || gpsMode == 3)  GPS_Dual.begin(115200);
    else GPS_Dual.begin(460800);
    GPS_Dual.addMemoryForRead(rxbuffer_GPS_Dual, 512);
 #endif // isAllInOneBoard

}

//**************************************************************

void Read_IMU()
{
  //Gyro Timmed loop
  IMU_currentTime = millis();

  if ((IMU_currentTime - lastGyroTime) >= GYRO_LOOP_TIME)
    {
      lastGyroTime = IMU_currentTime;
      
      if(useBNO08x)
      {
        if (imuSummaryI2cAvailable())   // (added: two reports now)
        {
            float dqx, dqy, dqz, dqw, dacr;
            uint8_t dac;

            //get quaternion
            bno08x.getQuat(dqx, dqy, dqz, dqw, dacr, dac);

            float norm = sqrt(dqw * dqw + dqx * dqx + dqy * dqy + dqz * dqz);
            dqw = dqw / norm;
            dqx = dqx / norm;
            dqy = dqy / norm;
            dqz = dqz / norm;

            float ysqr = dqy * dqy;

            // yaw (z-axis rotation)
            float t3 = +2.0 * (dqw * dqz + dqx * dqy);
            float t4 = +1.0 - 2.0 * (ysqr + dqz * dqz);
            yaw = atan2(t3, t4);
            float imuSumHeading = yaw * -RAD_TO_DEG;   // added: the heading unrounded, for the IMU summary
            if (imuSumHeading < 0) imuSumHeading += 360;

            // Convert yaw to degrees x10
            yaw = (int16_t)((yaw * -RAD_TO_DEG_X_10));
            if (yaw < 0) yaw += 3600;

            // pitch (y-axis rotation)
            float t2 = +2.0 * (dqw * dqy - dqz * dqx);
            t2 = t2 > 1.0 ? 1.0 : t2;
            t2 = t2 < -1.0 ? -1.0 : t2;
            //            pitch = asin(t2) * RAD_TO_DEG_X_10;

                        // roll (x-axis rotation)
            float t0 = +2.0 * (dqw * dqx + dqy * dqz);
            float t1 = +1.0 - 2.0 * (dqx * dqx + ysqr);
            //            roll = atan2(t0, t1) * RAD_TO_DEG_X_10;

            if (steerConfig.IsUseY_Axis)
            {
                roll = asin(t2) * RAD_TO_DEG_X_10;
                pitch = atan2(t0, t1) * RAD_TO_DEG_X_10;
            }
            else
            {
                pitch = asin(t2) * RAD_TO_DEG_X_10;
                roll = atan2(t0, t1) * RAD_TO_DEG_X_10;
            }
            imuSummary.add(imuSumHeading, roll * 0.1f, 2, bno08x.getAccelX(), bno08x.getAccelY(), bno08x.getAccelZ());   // added
        }
      }     
    }
  //-----End Gyro Timed Loop-----

}

//**************************************************************

void Panda_GPS()
{
    // bounded: raw measurements make the stream several times the NMEA alone
    for (int n = 0; n < 1024 && GPS.available(); n++)
    {
        gnssBridgeFeed1(GPS.read());   // NMEA to the parser, raw frames and answers to AgIO
    }
    gnssBridgeReceive();               // commands for the heading receiver via UDP

 #ifdef isAllInOneBoard
    while (AogGnssPorts::gps2Free() && GPS_Dual.available())   // added: not while the position receiver is on its port
    {
        uint8_t incoming_char = GPS_Dual.read();
        gnssBridgeFeed2(incoming_char);   // the heading receiver's answers to AgIO

        // Just increase the byte counter for the first 3 bytes
        if (relposnedByteCount < 4 && incoming_char == ackPacket[relposnedByteCount])
        {
            relposnedByteCount++;
        }
        else if (relposnedByteCount > 3)
        {
            // Real data, put the received bytes in the buffer
            ackPacket[relposnedByteCount] = incoming_char;
            relposnedByteCount++;
        }
        else
        {
            // Reset the counter, becaues the start sequence was broken
            relposnedByteCount = 0;
        }

        // Check the message when the buffer is full
        if (relposnedByteCount > 71)
        {
            if (calcChecksum())
            {
                digitalWrite(GPSRED_LED, LOW);   //Turn red GPS LED OFF (we are now in dual mode so green LED)
                useDual = true;
                relPosDecode();
            }

            relposnedByteCount = 0;
        }
    }
 #endif // isAllInOneBoard
}

bool calcChecksum()
{
    CK_A = 0;
    CK_B = 0;

    for (int i = 2; i < 70; i++)
    {
        CK_A = CK_A + ackPacket[i];
        CK_B = CK_B + CK_A;
    }

    return (CK_A == ackPacket[70] && CK_B == ackPacket[71]);
}

void relPosDecode() {

    int carrSoln;
    bool gnssFixOk, diffSoln, relPosValid;

    heading = (int32_t)ackPacket[30] + ((int32_t)ackPacket[31] << 8)
        + ((int32_t)ackPacket[32] << 16) + ((int32_t)ackPacket[33] << 24);
    heading *= 0.0001;

    heading += 900;
    if (heading >= 3600) heading -= 3600;
    if (heading < 0) heading += 3600;
    heading *= 0.1;

    baseline = (int32_t)ackPacket[26] + ((int32_t)ackPacket[27] << 8)
        + ((int32_t)ackPacket[28] << 16) + ((int32_t)ackPacket[29] << 24);
    double baseHP = (signed char)ackPacket[41];
    baseHP *= 0.01;
    baseline += baseHP;

    relPosD = (int32_t)ackPacket[22] + ((int32_t)ackPacket[23] << 8)
        + ((int32_t)ackPacket[24] << 16) + ((int32_t)ackPacket[25] << 24);
    double relPosHPD = (signed char)ackPacket[40];
    relPosHPD *= 0.01;
    relPosD += relPosHPD;

    uint32_t flags = ackPacket[66];

    gnssFixOk = flags & 1;
    diffSoln = flags & 2;
    relPosValid = flags & 4;
    carrSoln = (flags & 24) >> 3;

    //must be all ok
    if (!gnssFixOk || !diffSoln || !relPosValid) return;

    if (carrSoln == 2 && baseline > 1)
    {
        rollDual = (asin(relPosD / baseline)) * -RAD_TO_DEG;

        if (dualReadyGGA)
        {
            BuildNmea();
            dualReadyGGA = false;
        }
        else
        {
            dualReadyRelPos = true;   //RelPos ready is true so PAOGI will send when the GGA is also ready
        }
    }
    else
    {
        rollDual *= 0.9;
        dualReadyRelPos = false;   //RelPos ready is true so PAOGI will send when the GGA is also ready
    }

}

//**************************************************************

// changed: through the GNSS bridge (zGnssBridge.ino), so AgIO gets whole NMEA lines and whole binary frames - a
// 200 byte / line end chunk that began inside a raw frame made AgIO throw away the GGA after it
void Forward_GPS()
{
  for (int n = 0; n < 1024 && GPS.available(); n++)
  {
    gnssForwardFeed(GPS.read());
  }
  gnssBridgeNetwork();   // the network update and the heading receiver's commands, as in the Panda modes
}

//**************************************************************

void Forward_Ntrip()
{

//Check for UDP Packet (Ntrip 2233)
    int NtripSize = NtripUdp.parsePacket();

    // changed: read in pieces of the buffer's size (a datagram longer than the buffer overran it)
    while (NtripSize > 0)
    {
        int n = NtripSize > (int)sizeof(NtripData) ? (int)sizeof(NtripData) : NtripSize;
        n = NtripUdp.read(NtripData, n);
        if (n <= 0) break;
        if (!gnssBaudSearching()) GPS.write(NtripData, n);   // added: not while the receiver's speed is searched
        NtripSize -= n;
    }

//Check for Radio RTK
    if (AogGnssPorts::radioFree() && GPS_RTK.available())   // added: not when the position receiver is on the radio port
    {
        uint8_t c = GPS_RTK.read();
        if (!gnssBaudSearching()) GPS.write(c);   // added: not while the receiver's speed is searched
    }
}
    
//-------------------------------------------------------------------------------------------------

void clearBufferArray()
{
  /*
  for (int i=0; i<count; i++)
  {
    nmeaBuffer[i]=NULL;
    stringComplete = false;
  }
  */
  
  strcpy(nmeaBuffer, "");
  stringComplete = false;

}
     