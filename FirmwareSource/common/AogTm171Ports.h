// AogTm171Ports - added to the AgOpenGPS Teensy firmwares (not part of the original AgOpenGPS Boards code).
//
// Teensy glue for AogTm171.h: the ports the TM171 is heard on, and the hand-over of the heading receiver's port to it.
// Found in a receiver's socket once, that port is opened at the TM171's speed at the next start (kept in EEPROM), so it
// is there at once and not only after the search for a heading receiver has come to that speed.
//
// Include once, from the main .ino, after AogGnssPorts.h (it holds its own state). GPL-3.0, as the firmware.

#pragma once
#include <Arduino.h>
#include <EEPROM.h>
#include "AogTm171.h"
#include "AogGnssPorts.h"

AogTm171 tm171;

// The serial IMU port as the BNO08x's RVC reader sees it: what it reads, the TM171's reader gets as well
class AogTm171Tee : public Stream
{
public:
    void begin(HardwareSerial* port) { port_ = port; }
    int available() override { return port_->available(); }
    int peek() override { return port_->peek(); }
    int read() override
    {
        int b = port_->read();
        if (b >= 0) tm171.feed(AogTm171::ImuPort, (uint8_t)b, millis());
        return b;
    }
    size_t write(uint8_t) override { return 0; }

private:
    HardwareSerial* port_ = nullptr;
};

namespace AogTm171Ports
{
    static const int EepHeadingPort = 302;      // next to AogGnssPorts' 300 / 301
    static const uint8_t Mark = 0xA9;
    static const uint32_t Baud = 115200;

    static HardwareSerial* imuPort = nullptr;   // the serial IMU port (none: nullptr)
    static HardwareSerial** gps2 = nullptr;     // the firmware's pointer to the heading receiver's port (none: nullptr)
    static AogGnssAutoBaud* baud2 = nullptr;
    static HardwareSerial* opened = nullptr;    // opened at the TM171's speed because it was there last time
    static HardwareSerial* taken = nullptr;     // where it is, when it is in a receiver's socket
    static bool expected = false, lost = false;
    static uint8_t imuRx[512];                  // more receive buffer: a slow turn of the loop loses nothing

    // after AogGnssPorts::setup
    static void setup(HardwareSerial* imu, HardwareSerial** gps2Ptr, AogGnssAutoBaud* b2)
    {
        imuPort = imu;
        if (imuPort != nullptr) imuPort->addMemoryForRead(imuRx, sizeof(imuRx));
        gps2 = gps2Ptr;
        baud2 = b2;
        expected = gps2 != nullptr && EEPROM.read(EepHeadingPort) == Mark;
    }

    // what is read on the heading receiver's port while it is looked for
    static void heard(uint8_t b) { tm171.feed(AogTm171::HeadingPort, b, millis()); }

    static void drain(HardwareSerial* port, AogTm171::Place place)
    {
        for (int n = 0; n < 512 && port->available(); n++) tm171.feed(place, (uint8_t)port->read(), millis());
    }

    // From the loop. readImuPort: nobody else reads the serial IMU port now. True: the TM171 has just been taken.
    static bool poll(bool steering, bool readImuPort)
    {
        if (imuPort != nullptr && (tm171.place() == AogTm171::ImuPort || (readImuPort && !tm171.used())))
            drain(imuPort, AogTm171::ImuPort);
        if (taken != nullptr) drain(taken, AogTm171::HeadingPort);

        if (expected && !tm171.used())
        {
            if (baud2->validItems() > 0)
            {
                expected = false;               // a heading receiver is there now
                EEPROM.update(EepHeadingPort, 0xFF);
            }
            else if (*gps2 != opened && !baud2->searching() && AogGnssPorts::gps2Free())
            {
                opened = *gps2;                 // (again when the ports were changed over)
                opened->begin(Baud);
            }
        }

        if (!tm171.take(steering, gps2 != nullptr && AogGnssPorts::gps2Free(), millis())) return false;
        if (tm171.place() == AogTm171::HeadingPort)
        {
            taken = *gps2;
            AogGnssPorts::reserve(taken);
            taken->begin(Baud);                 // (the search may have just gone on to the next speed)
            EEPROM.update(EepHeadingPort, Mark);
            Serial.println("TM171 IMU found in a receiver's socket");
        }
        else Serial.println("TM171 IMU found on the serial IMU port");
        return true;
    }

    // true once each time it falls silent
    static bool fellSilent()
    {
        bool now = tm171.used() && !tm171.alive(millis());
        bool just = now && !lost;
        if (just) Serial.println("TM171 IMU silent: no IMU");
        lost = now;
        return just;
    }
}
