// Host tests of common/AogTm171.h: the TM171's packets read out of any stream, and when it is taken as the IMU.
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include "../common/AogTm171.h"
#include <cstdio>
#include <vector>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

typedef std::vector<uint8_t> Bytes;

static Bytes packet(uint8_t kind, const Bytes& content)
{
    Bytes p;
    p.push_back(0xAA); p.push_back(0x55);
    p.push_back((uint8_t)(content.size() + 4));
    p.push_back((uint8_t)(kind | 0x80));   // the bit above the kind is not part of it
    p.push_back(0x01); p.push_back(0x02); p.push_back(0x03);
    p.insert(p.end(), content.begin(), content.end());
    uint16_t c = AogTm171Parser::crc16(&p[2], p.size() - 2);
    p.push_back((uint8_t)c); p.push_back((uint8_t)(c >> 8));
    return p;
}

static Bytes rpy(float roll, float pitch, float yaw)
{
    Bytes c(16, 0x11);
    memcpy(&c[4], &roll, 4); memcpy(&c[8], &pitch, 4); memcpy(&c[12], &yaw, 4);
    return packet(35, c);
}

static int parse(AogTm171Parser& p, const Bytes& b, AogTm171Reading& r)
{
    int n = 0;
    for (size_t i = 0; i < b.size(); i++) if (p.feed(b[i], r)) n++;
    return n;
}
static void feed(AogTm171& t, AogTm171::Place at, const Bytes& b, uint32_t ms)
{
    for (size_t i = 0; i < b.size(); i++) t.feed(at, b[i], ms);
}
static bool near(float a, float b) { return fabsf(a - b) < 0.001f; }

int main()
{
    AogTm171Reading r;
    {
        std::printf("the checksum and a packet\n");
        CHECK(AogTm171Parser::crc16((const uint8_t*)"123456789", 9) == 0x4B37);
        AogTm171Parser p;
        Bytes b = rpy(1.5f, -2.25f, 90.5f);
        CHECK(b.size() == 25 && b[2] == 20);
        CHECK(parse(p, b, r) == 1);
        CHECK(near(r.rollDeg, 1.5f) && near(r.pitchDeg, -2.25f) && near(r.headingDeg, 90.5f));
        parse(p, rpy(0, 0, -90), r); CHECK(near(r.headingDeg, 270));
        parse(p, rpy(0, 0, 360), r); CHECK(near(r.headingDeg, 0));
        parse(p, rpy(0, 0, -0.00001f), r); CHECK(r.headingDeg >= 0 && r.headingDeg < 360);
    }
    {
        std::printf("other packets, damaged ones and noise\n");
        AogTm171Parser p;
        CHECK(parse(p, packet(41, Bytes(36, 0xAA)), r) == 0);         // raw data
        Bytes bad = rpy(1, 2, 3); bad[12] ^= 1;
        CHECK(parse(p, bad, r) == 0);
        CHECK(parse(p, rpy(4, 5, 6), r) == 1);
        // a false start that promises a long packet: the real ones inside it are not lost
        Bytes f; f.push_back(0xAA); f.push_back(0x55); f.push_back(60);
        CHECK(parse(p, f, r) == 0);
        int got = 0;
        for (int i = 0; i < 5; i++) got += parse(p, rpy(1, 2, 3), r) > 0;
        CHECK(got >= 2 && near(r.pitchDeg, 2));
        // AA AA 55: starts at the second
        Bytes g; g.push_back(0xAA);
        parse(p, g, r);
        CHECK(parse(p, rpy(7, 8, 9), r) == 1);
        float nan = NAN;
        CHECK(parse(p, rpy(nan, 0, 0), r) == 0);
        CHECK(parse(p, rpy(0, 1e9f, 0), r) == 0);
        uint32_t x = 12345; int noise = 0;
        for (int i = 0; i < 2000000; i++) { x = x * 1664525 + 1013904223; if (p.feed((uint8_t)(x >> 24), r)) noise++; }
        CHECK(noise == 0);
        got = 0;
        for (int i = 0; i < 10; i++) got += parse(p, rpy(1, 2, 3), r);
        CHECK(got >= 5);
    }
    {
        std::printf("a BNO08x in RVC mode is not a TM171\n");
        AogTm171Parser p;
        int n = 0;
        for (int k = 0; k < 20000; k++)
        {
            uint8_t b[19] = { 0xAA, 0xAA, (uint8_t)k };
            for (int i = 3; i < 18; i++) b[i] = (uint8_t)(k * i);
            for (int i = 0; i < 19; i++) if (p.feed(b[i], r)) n++;
        }
        CHECK(n == 0);
    }
    {
        std::printf("taken after three good packets, not while steering\n");
        AogTm171 t;
        uint32_t ms = 1000;
        for (int i = 0; i < 2; i++) { feed(t, AogTm171::HeadingPort, rpy(1, 2, 3), ms += 40); CHECK(!t.take(false, true, ms)); }
        feed(t, AogTm171::HeadingPort, rpy(1, 2, 3), ms += 40);
        CHECK(!t.take(true, true, ms) && !t.used() && !t.next(r));
        CHECK(!t.take(false, false, ms));               // the position receiver is looked for there now
        CHECK(!t.take(false, true, ms + 600));          // heard too long ago
        CHECK(t.take(false, true, ms) && t.place() == AogTm171::HeadingPort);
        CHECK(!t.take(false, true, ms));                // once
        feed(t, AogTm171::HeadingPort, rpy(5, 6, 7), ms += 40);
        CHECK(t.next(r) && near(r.rollDeg, 5) && !t.next(r) && t.alive(ms));
        feed(t, AogTm171::ImuPort, rpy(9, 9, 9), ms);   // the other place is not listened to any more
        CHECK(!t.next(r));

        std::printf("silent: no IMU, and back when it sends again\n");
        CHECK(t.alive(ms + 500) && !t.alive(ms + 501));
        ms += 5000;
        feed(t, AogTm171::HeadingPort, rpy(1, 1, 1), ms);
        CHECK(t.alive(ms) && t.next(r));
    }
    {
        std::printf("packets far apart do not count together\n");
        AogTm171 t;
        for (uint32_t ms = 1000; ms < 9000; ms += 700) { feed(t, AogTm171::ImuPort, rpy(1, 2, 3), ms); CHECK(!t.take(false, true, ms)); }
        feed(t, AogTm171::ImuPort, rpy(1, 2, 3), 9000);
        // the clock's roll-over
        AogTm171 u;
        uint32_t w = 0xFFFFFFF0u;
        for (int i = 0; i < 3; i++) feed(u, AogTm171::ImuPort, rpy(1, 2, 3), w += 20);
        CHECK(u.take(false, true, w) && u.alive(w + 100));
    }
    std::printf(failures ? "%d FAILED\n" : "all TM171 tests passed\n", failures);
    return failures ? 1 : 0;
}
