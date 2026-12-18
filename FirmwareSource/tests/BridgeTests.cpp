// Host tests of common/AogGnssBridge.h: NMEA text on to the parser, raw frames whole to AgIO (large ones in pieces
// of at most one datagram), receiver answers in PGN 0xB0, HPR, and a false frame start inside other data that must
// not swallow the GGA after it.
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include "../common/AogGnssBridge.h"
#include <cstdio>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static std::vector<std::vector<uint8_t>> sent;
static std::string text;
static int hprs = 0;
static float hprHeading = 0;
static std::vector<std::vector<uint8_t>> ubxOther;

static void onSend(const uint8_t* d, size_t n) { sent.push_back(std::vector<uint8_t>(d, d + n)); }
static void onText(char c) { text += c; }
static void onHpr(float h, float, float, int) { hprs++; hprHeading = h; }
static void onUbx(const uint8_t* f, size_t n) { ubxOther.push_back(std::vector<uint8_t>(f, f + n)); }

static void clear()
{
    sent.clear();
    text.clear();
    hprs = 0;
    ubxOther.clear();
}

static void feed(AogGnssBridge& b, const std::vector<uint8_t>& d) { for (uint8_t x : d) b.feed(x); }
static void feed(AogGnssBridge& b, const std::string& s) { for (char c : s) b.feed((uint8_t)c); }

static std::string nmea(const std::string& body)
{
    uint8_t x = 0;
    for (char c : body) x ^= (uint8_t)c;
    char t[8];
    std::snprintf(t, sizeof t, "*%02X\r\n", x);
    return "$" + body + t;
}

static std::vector<uint8_t> ubx(uint8_t cls, uint8_t id, size_t len)
{
    std::vector<uint8_t> f = { 0xB5, 0x62, cls, id, (uint8_t)len, (uint8_t)(len >> 8) };
    for (size_t i = 0; i < len; i++) f.push_back((uint8_t)(i * 13 + 5));
    uint8_t a = 0, b = 0;
    for (size_t i = 2; i < f.size(); i++) { a += f[i]; b += a; }
    f.push_back(a);
    f.push_back(b);
    return f;
}

static std::vector<uint8_t> rtcm(size_t len)
{
    std::vector<uint8_t> f = { 0xD3, (uint8_t)((len >> 8) & 3), (uint8_t)len };
    for (size_t i = 0; i < len; i++) f.push_back((uint8_t)(i * 31 + 1));
    uint32_t crc = AogGnssBridge::crc24q(f.data(), f.size());
    f.push_back((uint8_t)(crc >> 16));
    f.push_back((uint8_t)(crc >> 8));
    f.push_back((uint8_t)crc);
    return f;
}

static std::vector<uint8_t> joined()
{
    std::vector<uint8_t> all;
    for (auto& s : sent) all.insert(all.end(), s.begin(), s.end());
    return all;
}

int main()
{
    const std::string gga = nmea("GNGGA,123519.00,4807.0381,N,01131.0001,E,4,12,0.9,545.4,M,46.9,M,1.0,0000");
    {
        std::printf("NMEA: on to the parser unchanged, nothing to AgIO\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        feed(b, gga);
        CHECK(text == gga);
        CHECK(sent.empty());
    }
    {
        std::printf("RTCM and RAWX between NMEA: frames whole to AgIO, the NMEA around them intact\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> r = rtcm(200), x = ubx(0x02, 0x15, 16 + 32 * 20);
        feed(b, gga);
        feed(b, r);
        feed(b, gga);
        feed(b, x);
        feed(b, gga);
        CHECK(text == gga + gga + gga);
        CHECK(sent.size() == 2 && sent[0] == r && sent[1] == x);
        CHECK(b.rawFrames() == 2 && b.badFrames() == 0);
    }
    {
        std::printf("a RAWX with 100 signals (3224 bytes): two datagrams of at most 2048 bytes, joined it is the frame\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> x = ubx(0x02, 0x15, 16 + 32 * 100);
        feed(b, x);
        feed(b, gga);
        CHECK(sent.size() == 2);
        CHECK(sent.size() == 2 && sent[0].size() == 2048 && sent[1].size() == x.size() - 2048);
        CHECK(joined() == x);
        CHECK(b.rawFrames() == 1);
        CHECK(text == gga);
    }
    {
        std::printf("the largest RAWX (255 signals, 8184 bytes): taken, sent in four pieces\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> x = ubx(0x02, 0x15, 16 + 32 * 255);
        CHECK(x.size() == 8184);
        feed(b, x);
        CHECK(sent.size() == 4);
        CHECK(joined() == x);
        for (auto& s : sent) CHECK(s.size() <= AogGnssBridge::MaxDatagram);
        CHECK(b.badFrames() == 0);
    }
    {
        std::printf("raw forwarding off (heading receiver): frames not sent\n");
        clear();
        AogGnssBridge b;
        b.begin(2, false, onSend, onText, onHpr);
        feed(b, ubx(0x02, 0x15, 100));
        CHECK(sent.empty());
    }
    {
        std::printf("a false RTCM start (0xD3 0x00 in other data) does not swallow the GGA after it\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> junk = { 0x01, 0xD3, 0x00, 0x30 };   // a frame of 48 bytes, it seems
        feed(b, junk);
        feed(b, gga);
        feed(b, gga);
        CHECK(text.find(gga + gga) != std::string::npos);
        CHECK(b.badFrames() >= 1);
    }
    {
        std::printf("a false UBX start (B5 62 in other data) does not swallow the GGA after it\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> junk = { 0xB5, 0x62, 0x02, 0x15, 0x20, 0x00 };   // 32 bytes of payload, it seems
        feed(b, junk);
        feed(b, gga);
        std::vector<uint8_t> x = ubx(0x02, 0x15, 64);
        feed(b, x);   // and a real frame after it still comes out whole
        CHECK(text.find(gga) != std::string::npos);
        CHECK(!sent.empty() && sent.back() == x);
    }
    {
        std::printf("a false start inside the false frame: still found again\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> junk = { 0xB5, 0x62, 0x02, 0x15, 0x40, 0x00, 0xD3, 0x00, 0x10, 0xB5, 0x62, 0x01 };
        feed(b, junk);
        feed(b, gga);
        feed(b, gga);
        CHECK(text.find(gga + gga) != std::string::npos);
    }
    {
        std::printf("a frame with a broken checksum: not sent, the NMEA after it intact\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> x = ubx(0x02, 0x15, 300);
        x[100] ^= 0xFF;
        feed(b, x);
        feed(b, gga);
        CHECK(sent.empty());
        CHECK(text.size() >= gga.size() && text.compare(text.size() - gga.size(), gga.size(), gga) == 0);
    }
    {
        std::printf("a UBX frame claiming more than the largest: dropped, the data after it read again\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> junk = { 0xB5, 0x62, 0x02, 0x15, 0xFF, 0xFF };
        feed(b, junk);
        feed(b, gga);
        CHECK(text.find(gga) != std::string::npos);
    }
    {
        std::printf("receiver answers: UBX ACK and a Unicore $command line to AgIO in PGN 0xB0, port first\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        std::vector<uint8_t> ack = ubx(0x05, 0x01, 2);
        feed(b, ack);
        std::string cmd = "$command,CONFIG COM1 460800,response: OK*12\r\n";
        feed(b, cmd);
        CHECK(sent.size() == 2);
        if (sent.size() == 2)
        {
            const std::vector<uint8_t>& p = sent[0];
            CHECK(p[0] == 0x80 && p[1] == 0x81 && p[2] == 0x78 && p[3] == 0xB0 && p[4] == ack.size() + 1 && p[5] == 1);
            CHECK(std::vector<uint8_t>(p.begin() + 6, p.end() - 1) == ack);
            uint8_t crc = 0;
            for (size_t i = 2; i < p.size() - 1; i++) crc += p[i];
            CHECK(crc == p.back());
            const std::vector<uint8_t>& q = sent[1];
            CHECK(std::string(q.begin() + 6, q.end() - 1) == cmd.substr(0, cmd.size() - 2));
        }
    }
    {
        std::printf("other UBX (NAV-RELPOSNED) to the firmware's own handler\n");
        clear();
        AogGnssBridge b;
        b.begin(2, false, onSend, onText, onHpr, onUbx);
        std::vector<uint8_t> rel = ubx(0x01, 0x3C, 64);
        feed(b, rel);
        CHECK(ubxOther.size() == 1 && ubxOther[0] == rel);
    }
    {
        std::printf("UM982 HPR: heading handed to the firmware\n");
        clear();
        AogGnssBridge b;
        b.begin(1, true, onSend, onText, onHpr);
        feed(b, nmea("GNHPR,123519.00,271.50,-1.20,0.40,4,20,0.01,0999"));
        CHECK(hprs == 1 && hprHeading > 271.4f && hprHeading < 271.6f);
    }
    {
        std::printf("sendSplit: exact multiples, empty\n");
        clear();
        std::vector<uint8_t> d(4096, 7);
        AogGnssBridge::sendSplit(onSend, d.data(), d.size());
        CHECK(sent.size() == 2 && sent[0].size() == 2048 && sent[1].size() == 2048);
        clear();
        AogGnssBridge::sendSplit(onSend, d.data(), 0);
        CHECK(sent.empty());
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
