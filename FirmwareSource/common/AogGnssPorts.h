// AogGnssPorts - added to the AgOpenGPS Teensy firmwares (not part of the original AgOpenGPS Boards code).
//
// Teensy glue for AogGnssAutoBaud::setPorts: the position receiver is looked for on more serial ports than the one
// the firmware expects it on, for boards wired another way. The firmware gives the list (its own port first, then
// only ports it leaves free or whose use is known: the heading receiver's, the radio's) and its port pointers; this
// switches the pointers and puts every port the search leaves back as it was:
//  - the heading receiver's port is skipped while a heading receiver (valid data, no GGA) sends on it; found there (no
//    heading receiver), the heading receiver is looked for on the position receiver's usual port instead;
//  - the radio's port: a radio sends RTCM only, which is never taken for a receiver there (AogGnssAutoBaud); a
//    receiver found there stops the radio input (radioFree);
//  - a free port gets a large receive buffer, and end() when left.
// The port the receiver was found on is kept in EEPROM, so the next start begins there without a search.
//
// Include once, from the main .ino (it holds its own state). GPL-3.0, as the firmware it is part of.

#pragma once
#include <Arduino.h>
#include <EEPROM.h>
#include "AogGnssAutoBaud.h"

namespace AogGnssPorts
{
    static const uint8_t MaxPorts = 6;
    static const int EepMark = 300, EepPort = 301;   // after the firmwares' own settings, which end below 100
    static const uint8_t Mark = 0xA8;   // 0xA7: Keya's port list had Serial5 then (other numbering)
    static const uint32_t HeadingAliveMs = 3000;

    static AogGnssAutoBaud* baud1 = nullptr;
    static AogGnssAutoBaud* baud2 = nullptr;
    static HardwareSerial** gps = nullptr;        // the firmware's pointer to the position receiver's port
    static HardwareSerial** gps2 = nullptr;       // to the heading receiver's port (none: nullptr)
    static HardwareSerial* gps2Home = nullptr;    // where the heading receiver is when the board is wired as usual
    static HardwareSerial* radio = nullptr;       // the RTK radio's port (none: nullptr)
    static uint32_t radioBaud = 115200;
    static HardwareSerial* list[MaxPorts];
    static const char* names[MaxPorts];
    static uint8_t count = 0;
    static HardwareSerial* reserved = nullptr;    // no receiver there but something else (an IMU in its socket)
    static uint8_t saved = 0;
    static uint32_t gps2Items = 0, gps2SeenMs = 0, gps2Gga = 0, gps2GgaMs = 0;
    static uint8_t spareRx[8192];                 // receive buffer of a free port while the receiver is there

    static void say(const char* text, const char* name)
    {
        Serial.print("GPS1 ");
        Serial.print(text);
        Serial.println(name);
    }

    // a heading receiver sends valid data on its port: valid data, but no GGA (a receiver sending GGA there is a
    // position receiver wired to the heading receiver's port, and the search may take it)
    static bool headingAlive()
    {
        if (baud2 == nullptr || gps2 == nullptr || gps2SeenMs == 0) return false;
        uint32_t now = millis();
        if (now - gps2SeenMs >= HeadingAliveMs) return false;
        return gps2GgaMs == 0 || now - gps2GgaMs >= HeadingAliveMs;
    }

    // a port the search leaves goes back to what it was
    static void release(HardwareSerial* p)
    {
        if (gps2 != nullptr && p == *gps2) p->begin(baud2 != nullptr ? baud2->baud() : 460800);
        else if (p == list[0]) return;                 // the usual GPS port: its speed is set when the search is back
        else if (p == radio) p->begin(radioBaud);
        else p->end();                                 // a free port, as it was
    }

    static bool portFn(uint8_t index)
    {
        if (index >= count) return false;
        HardwareSerial* next = list[index];
        if (reserved != nullptr && next == reserved) return false;
        if (gps2 != nullptr && next == *gps2 && headingAlive()) return false;   // the heading receiver is there
        if (next == *gps) return true;
        release(*gps);
        *gps = next;
        if (next != list[0] && (gps2 == nullptr || next != gps2Home) && next != radio)
            next->addMemoryForRead(spareRx, sizeof(spareRx));
        return true;
    }

    // ports: the position receiver's usual port first. gps2 / radio: nullptr when the firmware has none.
    static void setup(AogGnssAutoBaud& b1, AogGnssAutoBaud* b2, HardwareSerial*& gpsPtr, HardwareSerial** gps2Ptr,
                      HardwareSerial* radioPort, uint32_t radioSpeed,
                      HardwareSerial* const* ports, const char* const* portNames, uint8_t n)
    {
        baud1 = &b1;
        baud2 = b2;
        gps = &gpsPtr;
        gps2 = gps2Ptr;
        gps2Home = gps2Ptr != nullptr ? *gps2Ptr : nullptr;
        radio = radioPort;
        radioBaud = radioSpeed;
        count = n > MaxPorts ? MaxPorts : n;
        for (uint8_t i = 0; i < count; i++) { list[i] = ports[i]; names[i] = portNames[i]; }
        b1.setPorts(count, portFn);

        Serial.print("GPS1 serial ports searched when no receiver is found:");
        for (uint8_t i = 0; i < count; i++) { Serial.print(' '); Serial.print(names[i]); }
        Serial.println();

        saved = 0;
        if (EEPROM.read(EepMark) == Mark)
        {
            uint8_t p = EEPROM.read(EepPort);
            if (p < count) saved = p;
        }
        if (saved != 0)
        {
            say("starting on the serial port it was found on last time: ", names[saved]);
            b1.startOn(saved, millis());
        }
    }

    // from the loop, after baud1.poll
    static void poll()
    {
        if (baud1 == nullptr) return;
        if (baud2 != nullptr && baud2->validItems() != gps2Items)
        {
            gps2Items = baud2->validItems();
            gps2SeenMs = millis();
        }
        if (baud2 != nullptr && baud2->ggaItems() != gps2Gga)
        {
            gps2Gga = baud2->ggaItems();
            gps2GgaMs = millis();
        }

        // the firmware moved the pointer itself (pass-through modes): follow it
        uint8_t at = baud1->port();
        if (at < count && *gps != list[at])
        {
            for (uint8_t i = 0; i < count; i++)
                if (list[i] == *gps) { baud1->startOn(i, millis()); break; }
            return;
        }

        if (baud1->searching()) return;

        // found on the heading receiver's port: the heading receiver is looked for on the usual GPS port
        if (gps2 != nullptr && *gps == *gps2)
        {
            *gps2 = *gps == list[0] ? gps2Home : list[0];
            (*gps2)->begin(baud2 != nullptr ? baud2->baud() : 460800);
            Serial.print("GPS2 heading receiver looked for on the other port now: ");
            Serial.println(*gps2 == list[0] ? names[0] : "its usual one");
            gps2SeenMs = 0;
            gps2GgaMs = 0;
        }

        // keep where it was found (written only when it changes)
        if (at != saved && at < count)
        {
            saved = at;
            EEPROM.write(EepMark, Mark);
            EEPROM.write(EepPort, saved);
            say("serial port saved for the next start: ", names[saved]);
        }
    }

    // the radio input may be read: the position receiver is not on the radio's port
    static bool radioFree() { return gps == nullptr || radio == nullptr || *gps != radio; }

    // the port is something else's from now on: neither receiver is looked for there, nothing is written to it
    static void reserve(HardwareSerial* p) { reserved = p; }

    // the heading receiver's port may be read: the position receiver (or its search) is not on it, nor something else
    static bool gps2Free() { return gps == nullptr || gps2 == nullptr || (*gps != *gps2 && (reserved == nullptr || *gps2 != reserved)); }
}
