// AogTm171 - added to the AgOpenGPS Teensy firmwares (not part of the original AgOpenGPS Boards code).
//
// The SYD Dynamics TM171 IMU (TransducerM, "EasyProfile" packets), found by itself:
//  - on the serial IMU port (Serial5, 115200), where a BNO08x in RVC mode may be instead, and
//  - in the socket of the heading receiver (an adapter in the free F9P socket of the AiO board): the bytes heard there
//    while the heading receiver is looked for (AogGnssAutoBaud goes through the speeds) are read here as well.
// Three good packets in a row and it is taken, but never while the module steers: the heading and the roll of another
// IMU would come in the middle of the work. From then on it is the IMU until the next start: a BNO08x on the board is
// left alone, and when the TM171 falls silent there is no IMU ("no value") rather than another one, which sits
// differently and has another zero roll.
//
// A packet: AA 55, length, 4 bytes (the low 7 bits of the first: the kind of packet), content, CRC-16 (Modbus) of
// everything after AA 55, low byte first. Kind 35: time stamp, roll, pitch, yaw (floats, degrees).
//
// Header only, no Arduino dependencies: the firmware feeds the bytes and tells the time. GPL-3.0, as the firmware.

#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

struct AogTm171Reading
{
    float headingDeg;   // 0..360, clockwise (AgIO takes no negative heading)
    float rollDeg;      // about the axis the sensor calls roll
    float pitchDeg;
};

class AogTm171Parser
{
public:
    // one byte; true: a roll-pitch-yaw packet is complete
    bool feed(uint8_t b, AogTm171Reading& out)
    {
        buf_[n_++] = b;
        bool got = false;
        while (n_ > 0)
        {
            if (buf_[0] != 0xAA || (n_ > 1 && buf_[1] != 0x55)) { drop(1); continue; }
            if (n_ < 3) break;
            size_t len = buf_[2];
            if (len < 4 || len > MaxLength) { drop(1); continue; }   // not a packet: AA 55 by chance
            if (n_ < len + 5) break;
            uint16_t crc = (uint16_t)(buf_[len + 3] | (buf_[len + 4] << 8));
            if (crc16(buf_ + 2, len + 1) != crc) { drop(1); continue; }   // the real packet may begin inside
            if ((buf_[3] & 0x7F) == KindRollPitchYaw && len >= 20 && decode(out)) got = true;
            drop(len + 5);
        }
        return got;
    }

    void clear() { n_ = 0; }

    static uint16_t crc16(const uint8_t* p, size_t n)
    {
        uint16_t c = 0xFFFF;
        while (n--)
        {
            c ^= *p++;
            for (int i = 0; i < 8; i++) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1);
        }
        return c;
    }

private:
    static const uint8_t KindRollPitchYaw = 35;
    static const size_t MaxLength = 100;
    uint8_t buf_[MaxLength + 5];
    size_t n_ = 0;

    void drop(size_t k)
    {
        n_ -= k;
        memmove(buf_, buf_ + k, n_);
    }

    bool decode(AogTm171Reading& out) const
    {
        float v[3];
        memcpy(v, buf_ + 11, 12);   // after the 4 bytes of the header and the time stamp
        for (int i = 0; i < 3; i++) if (!(fabsf(v[i]) <= 360.5f)) return false;   // (NaN too)
        out.rollDeg = v[0];
        out.pitchDeg = v[1];
        float h = v[2];
        while (h < 0) h += 360;
        while (h >= 360) h -= 360;
        out.headingDeg = h;
        return true;
    }
};

class AogTm171
{
public:
    enum Place { None = 0, ImuPort = 1, HeadingPort = 2 };
    static const uint8_t NeedPackets = 3;
    static const uint32_t GapMs = 500;      // the packets that find it may not be further apart
    static const uint32_t SilentMs = 500;   // silent this long: no IMU

    // a byte heard at a place. Nothing is read from the other place once it is taken.
    void feed(Place from, uint8_t b, uint32_t nowMs)
    {
        if (from == None || (at_ != None && at_ != from)) return;
        AogTm171Reading r;
        Source& s = source_[from - 1];
        if (!s.parser.feed(b, r)) return;
        s.good = s.good > 0 && nowMs - s.lastMs <= GapMs ? (uint8_t)(s.good < 255 ? s.good + 1 : 255) : 1;
        s.lastMs = nowMs;
        reading_ = r;
        if (at_ == from) fresh_ = true;
    }

    // from the loop; true: it has just been taken. headingPort: the heading receiver's port is that receiver's now (the
    // position receiver is not looked for there)
    bool take(bool steering, bool headingPort, uint32_t nowMs)
    {
        if (at_ != None || steering) return false;
        for (int i = 0; i < 2; i++)
        {
            if (i + 1 == HeadingPort && !headingPort) continue;
            if (source_[i].good < NeedPackets || nowMs - source_[i].lastMs > GapMs) continue;
            at_ = (Place)(i + 1);
            return true;
        }
        return false;
    }

    bool used() const { return at_ != None; }
    Place place() const { return at_; }
    bool alive(uint32_t nowMs) const { return at_ != None && nowMs - source_[at_ - 1].lastMs <= SilentMs; }

    // a new reading since the last call
    bool next(AogTm171Reading& out)
    {
        if (!fresh_) return false;
        fresh_ = false;
        out = reading_;
        return true;
    }

private:
    struct Source { AogTm171Parser parser; uint8_t good = 0; uint32_t lastMs = 0; };
    Source source_[2];
    Place at_ = None;
    AogTm171Reading reading_ = { 0, 0, 0 };
    bool fresh_ = false;
};
