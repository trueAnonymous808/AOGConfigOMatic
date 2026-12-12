// Host tests of common/AogGnssAutoBaud.h against a simulated receiver (u-blox or Unicore) on a serial line.
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include "../common/AogGnssAutoBaud.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

// ---- a receiver on the other end of the line ----

struct Receiver
{
    bool connected = true;
    uint8_t port = 0;             // which serial port of the Teensy it is wired to
    bool ublox = true;            // false: Unicore UM982
    uint32_t baud = 460800;
    bool gga = true;              // GGA/VTG on its port
    bool rawOnly = false;         // sends RXM-RAWX frames (u-blox) / RTCM (Unicore)
    bool takesBaud = true;        // false: ignores a speed change
    int rateMs = 1000;
    bool saved = false;
    std::vector<uint8_t> pending; // answers waiting to go out
};

static Receiver rx;
static uint32_t portBaud = 460800;   // the current port's speed
static uint8_t curPort = 0;
static uint32_t portBauds[8];
static int portSwitches = 0, writesElsewhere = 0;
static std::vector<std::string> sentText;
static int ubxSent = 0, valsets = 0;
static std::vector<uint32_t> valsetKeys;
static uint32_t seed = 12345;

static uint8_t rnd()
{
    seed = seed * 1103515245u + 12345u;
    return (uint8_t)(seed >> 16);
}

static void onBegin(uint32_t b) { portBaud = b; portBauds[curPort] = b; }
static int busyPort = -1;   // a port the firmware refuses (another receiver is on it)
static int radioPort = -1;   // a port with an RTK radio on it (115200)
static bool onPort(uint8_t p) { if (p == busyPort) return false; curPort = p; portBaud = portBauds[p]; portSwitches++; return true; }
static void onLog(const char*, uint32_t) {}

static std::string nmea(const std::string& body)
{
    uint8_t x = 0;
    for (char c : body) x ^= (uint8_t)c;
    char t[8];
    std::snprintf(t, sizeof t, "*%02X\r\n", x);
    return "$" + body + t;
}

static void queue(const std::vector<uint8_t>& d) { rx.pending.insert(rx.pending.end(), d.begin(), d.end()); }
static void queue(const std::string& s) { queue(std::vector<uint8_t>(s.begin(), s.end())); }

static std::vector<uint8_t> ubx(uint8_t cls, uint8_t id, std::vector<uint8_t> payload)
{
    std::vector<uint8_t> f(payload.size() + 8);
    f.resize(AogGnssAutoBaud::ubxFrame(f.data(), cls, id, payload.data(), payload.size()));
    return f;
}

// what the receiver makes of bytes written to it (only at its own speed)
static void onWrite(const uint8_t* d, size_t n)
{
    std::vector<uint8_t> b(d, d + n);
    if (n >= 8 && d[0] == 0xB5 && d[1] == 0x62) ubxSent++;
    else sentText.push_back(std::string(d, d + n));
    if (curPort != 0 && curPort != rx.port) writesElsewhere++;   // written where something else may be wired
    if (!rx.connected || curPort != rx.port || portBaud != rx.baud) return;

    if (rx.ublox && n >= 8 && d[0] == 0xB5 && d[1] == 0x62)
    {
        uint8_t cls = d[2], id = d[3];
        size_t len = d[4] | (d[5] << 8);
        if (cls == 0x0A && id == 0x04)
        {
            std::vector<uint8_t> p(40 + 30, 0);
            std::string mod = "MOD=ZED-F9P";
            std::copy(mod.begin(), mod.end(), p.begin() + 40);
            queue(ubx(0x0A, 0x04, p));
        }
        if (cls == 0x06 && id == 0x8A)
        {
            valsets++;
            uint32_t newBaud = 0;
            size_t i = 6 + 4;
            while (i + 4 <= 6 + len)
            {
                uint32_t key = d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | ((uint32_t)d[i + 3] << 24);
                i += 4;
                int size = (int)((key >> 28) & 7) == 4 ? 4 : (int)((key >> 28) & 7) == 3 ? 2 : 1;
                uint32_t v = 0;
                for (int k = 0; k < size; k++) v |= (uint32_t)d[i + k] << (8 * k);
                i += size;
                valsetKeys.push_back(key);
                if (key == 0x40520001) newBaud = v;
                if (key == 0x209100BB) rx.gga = v != 0;
                if (key == 0x30210001) rx.rateMs = (int)v;
            }
            queue(ubx(0x05, 0x01, { 0x06, 0x8A }));
            if (newBaud && rx.takesBaud) { rx.baud = newBaud; rx.pending.clear(); }
            rx.saved = true;
        }
        return;
    }
    if (!rx.ublox)
    {
        std::string s(d, d + n);
        if (s.find("VERSIONA") != std::string::npos)
        {
            queue(nmea("command,VERSIONA,response: OK"));
            queue("#VERSIONA,97,GPS,FINE,2190,1;\"UM982\",\"R4.10\"*1A2B3C4D\r\n");
        }
        if (s.find("GPGGA COM1") != std::string::npos) { rx.gga = true; rx.rateMs = 100; }
        if (s.find("SAVECONFIG") != std::string::npos) rx.saved = true;
        size_t c = s.find("CONFIG COM1 ");
        if (c != std::string::npos && rx.takesBaud) { rx.baud = (uint32_t)std::atol(s.c_str() + c + 12); rx.pending.clear(); }
    }
}

// one 10 ms step: what the receiver sends arrives (as garbage at a wrong speed), then the loop polls
static void step(AogGnssAutoBaud& a, uint32_t now)
{
    if (rx.connected && now % rx.rateMs == 0)
    {
        if (rx.gga)
        {
            queue(nmea("GNGGA,123519,4807.038,N,01131.000,E,4,08,0.9,545.4,M,46.9,M,,"));
            queue(nmea("GNVTG,054.7,T,034.4,M,005.5,N,010.2,K"));
        }
        if (rx.rawOnly) queue(rx.ublox ? ubx(0x02, 0x15, std::vector<uint8_t>(40, 7)) : std::vector<uint8_t>{ 0xD3, 0x00, 0x00, 0x47, 0xEA, 0x4B });
    }
    if (curPort == rx.port)
    for (uint8_t b : rx.pending)
        a.feed(portBaud == rx.baud ? b : rnd());   // a wrong speed: noise
    rx.pending.clear();
    if (!rx.connected && rnd() < 8) a.feed(rnd());   // an open line picks up a little noise
    if (curPort == radioPort && now % 200 == 0)   // a correction radio: RTCM only
        for (uint8_t b : { 0xD3, 0x00, 0x00, 0x47, 0xEA, 0x4B }) a.feed(portBaud == 115200 ? b : rnd());
    a.poll(now);
}

static void reset(Receiver r)
{
    rx = r;
    portBaud = 460800;
    curPort = 0;
    for (uint32_t& p : portBauds) p = 460800;
    portSwitches = writesElsewhere = 0;
    busyPort = -1;
    radioPort = -1;
    sentText.clear();
    valsetKeys.clear();
    ubxSent = valsets = 0;
}

static void run(AogGnssAutoBaud& a, bool output, uint32_t seconds)
{
    a.begin(460800, output, onBegin, onWrite, onLog, 0);
    for (uint32_t t = 10; t <= seconds * 1000; t += 10) step(a, t);
}

static bool has(uint32_t key)
{
    for (uint32_t k : valsetKeys) if (k == key) return true;
    return false;
}

int main()
{
    {
        std::printf("set up receiver at the firmware's speed: left alone\n");
        Receiver r; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        run(a, true, 120);
        CHECK(!a.searching());
        CHECK(a.baud() == 460800);
        CHECK(ubxSent == 0);
        CHECK(sentText.empty());
    }
    {
        std::printf("fresh F9P (38400, 1 Hz): found, set to 460800 and 10 Hz\n");
        Receiver r; r.baud = 38400; r.rateMs = 1000;
        reset(r);
        AogGnssAutoBaud a;
        run(a, true, 60);
        CHECK(rx.baud == 460800);
        CHECK(portBaud == 460800);
        CHECK(!a.searching());
        CHECK(a.kind() == AogGnssAutoBaud::KindUblox);
        CHECK(rx.rateMs == 100);
        CHECK(rx.saved);
        CHECK(has(0x10730004));   // corrections taken in
    }
    {
        std::printf("UM982 at 115200: found, set to 460800 and saved\n");
        Receiver r; r.ublox = false; r.baud = 115200; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        run(a, true, 60);
        CHECK(rx.baud == 460800);
        CHECK(portBaud == 460800);
        CHECK(a.kind() == AogGnssAutoBaud::KindUnicore);
        CHECK(rx.saved);
    }
    {
        std::printf("F9P at 460800 sending raw data but no GGA: GGA switched on, speed kept\n");
        Receiver r; r.gga = false; r.rawOnly = true; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        run(a, true, 60);
        CHECK(rx.gga);
        CHECK(rx.baud == 460800);
        CHECK(valsets == 1);
    }
    {
        std::printf("heading F9P (no output set-up) at 38400: only its speed changed\n");
        Receiver r; r.baud = 38400; r.gga = false; r.rawOnly = true; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        run(a, false, 60);
        CHECK(rx.baud == 460800);
        CHECK(!rx.gga);
        CHECK(!has(0x209100BB));
        CHECK(!a.searching());
    }
    {
        std::printf("receiver that keeps its speed (115200): worked with at 115200\n");
        Receiver r; r.baud = 115200; r.takesBaud = false; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        run(a, true, 90);
        CHECK(rx.baud == 115200);
        CHECK(portBaud == 115200);
        CHECK(!a.searching());
    }
    {
        std::printf("receiver re-set to 9600 while running: found again\n");
        Receiver r; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        uint32_t t = 10;
        for (; t <= 20000; t += 10) step(a, t);
        rx.baud = 9600;
        for (; t <= 80000; t += 10) step(a, t);
        CHECK(rx.baud == 460800);
        CHECK(portBaud == 460800);
        CHECK(!a.searching());
    }
    {
        std::printf("nothing connected: keeps coming back to 460800, no harm\n");
        Receiver r; r.connected = false;
        reset(r);
        AogGnssAutoBaud a;
        run(a, true, 300);
        CHECK(a.validItems() == 0);
        // most of the time at the firmware's own speed
        int at = 0, all = 0;
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        for (uint32_t t = 10; t <= 300000; t += 10) { step(a, t); all++; if (portBaud == 460800) at++; }
        CHECK(at * 2 > all);
    }
    {
        std::printf("noise is never taken for a receiver\n");
        AogGnssAutoBaud a;
        reset(Receiver());
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        for (int i = 0; i < 2000000; i++) a.feed(rnd());
        CHECK(a.validItems() <= 1);
    }

    // ---- several serial ports (setPorts) ----
    {
        std::printf("ports: receiver on the firmware's own port: no other port is touched\n");
        Receiver r; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        run(a, true, 120);
        CHECK(portSwitches == 0);
        CHECK(a.port() == 0);
        CHECK(!a.searching());
    }
    {
        std::printf("ports: fresh F9P wired to the 3rd port (38400): found there and set to 460800\n");
        Receiver r; r.port = 2; r.baud = 38400; r.rateMs = 1000;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        run(a, true, 120);
        CHECK(a.port() == 2);
        CHECK(curPort == 2);
        CHECK(rx.baud == 460800);
        CHECK(portBaud == 460800);
        CHECK(rx.rateMs == 100);
        CHECK(!a.searching());
        CHECK(writesElsewhere == 0);   // ports with something else on them only listened to
    }
    {
        std::printf("ports: UM982 on the 2nd port at 115200: found and saved\n");
        Receiver r; r.ublox = false; r.port = 1; r.baud = 115200; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        run(a, true, 120);
        CHECK(a.port() == 1);
        CHECK(rx.baud == 460800);
        CHECK(rx.saved);
        CHECK(writesElsewhere == 0);
    }
    {
        std::printf("ports: nothing connected anywhere: back on the own port, nothing written elsewhere\n");
        Receiver r; r.connected = false;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        uint32_t t = 10;
        for (; t <= 200000; t += 10) step(a, t);
        // run on until the search is over, then look
        for (; t <= 400000 && a.searching(); t += 10) step(a, t);
        CHECK(!a.searching());
        CHECK(a.port() == 0);
        CHECK(curPort == 0);
        CHECK(portBaud == 460800);
        CHECK(writesElsewhere == 0);
        CHECK(portSwitches > 0);
    }
    {
        std::printf("ports: receiver lost on another port later: searched for again from the own port\n");
        Receiver r; r.port = 3; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        uint32_t t = 10;
        for (; t <= 120000; t += 10) step(a, t);
        CHECK(a.port() == 3);
        rx.port = 0;   // re-wired to the right port
        for (; t <= 300000; t += 10) step(a, t);
        CHECK(a.port() == 0);
        CHECK(!a.searching());
    }
    {
        std::printf("ports: started on the saved port (3rd, set up): no search at all\n");
        Receiver r; r.port = 2; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        a.startOn(2, 0);
        int switchesAtStart = portSwitches;
        bool searched = false;
        for (uint32_t t = 10; t <= 120000; t += 10) { step(a, t); if (a.searching()) searched = true; }
        CHECK(!searched);
        CHECK(switchesAtStart == 1);
        CHECK(portSwitches == 1);
        CHECK(a.port() == 2);
        CHECK(writesElsewhere == 0);
    }
    {
        std::printf("ports: saved port wrong (receiver back on the own port): found there\n");
        Receiver r; r.port = 0; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        a.startOn(3, 0);
        for (uint32_t t = 10; t <= 200000; t += 10) step(a, t);
        CHECK(a.port() == 0);
        CHECK(!a.searching());
    }
    {
        std::printf("ports: a saved port out of range (blank EEPROM) is ignored\n");
        Receiver r; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        a.startOn(255, 0);
        CHECK(a.port() == 0);
        CHECK(portSwitches == 0);
    }
    {
        std::printf("ports: an RTK radio on another port (RTCM only) is not taken for the receiver\n");
        Receiver r; r.port = 3; r.baud = 38400; r.rateMs = 1000;
        reset(r);
        radioPort = 1;
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        run(a, true, 150);
        CHECK(a.port() == 3);
        CHECK(rx.baud == 460800);
        CHECK(writesElsewhere == 0);
    }
    {
        std::printf("ports: only a radio there, nothing else: never stays on the radio's port\n");
        Receiver r; r.connected = false;
        reset(r);
        radioPort = 1;
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        bool locked1 = false;
        for (uint32_t t = 10; t <= 400000; t += 10) { step(a, t); if (!a.searching() && a.port() == 1) locked1 = true; }
        CHECK(!locked1);
        CHECK(writesElsewhere == 0);
    }
    {
        std::printf("ports: a port the firmware refuses (heading receiver on it) is skipped\n");
        Receiver r; r.port = 3; r.baud = 115200; r.rateMs = 1000;
        reset(r);
        busyPort = 1;
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        bool on1 = false;
        for (uint32_t t = 10; t <= 150000; t += 10) { step(a, t); if (curPort == 1) on1 = true; }
        CHECK(!on1);
        CHECK(a.port() == 3);
        CHECK(rx.baud == 460800);
    }

    {
        std::printf("ports: receiver silent for 40 s (settings saved, unplugged): only its own port searched, found again\n");
        Receiver r; r.port = 2; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        uint32_t t = 10;
        for (; t <= 120000; t += 10) step(a, t);
        CHECK(a.port() == 2);
        rx.connected = false;
        bool left = false;
        for (; t <= 160000; t += 10) { step(a, t); if (curPort != 2) left = true; }
        rx.connected = true;
        for (; t <= 200000; t += 10) { step(a, t); if (curPort != 2) left = true; }
        CHECK(!left);
        CHECK(a.port() == 2);
        CHECK(!a.searching());
    }
    {
        std::printf("ports: started on the saved port, receiver not there yet: that port only for a minute\n");
        Receiver r; r.port = 2; r.rateMs = 100; r.connected = false;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        a.startOn(2, 0);
        bool left = false;
        uint32_t t = 10;
        for (; t <= 55000; t += 10) { step(a, t); if (curPort != 2) left = true; }
        CHECK(!left);
        rx.connected = true;
        for (; t <= 90000; t += 10) step(a, t);
        CHECK(a.port() == 2);
        CHECK(!a.searching());
    }
    {
        std::printf("ports: receiver moved to another port for good: other ports searched after a minute\n");
        Receiver r; r.rateMs = 100;
        reset(r);
        AogGnssAutoBaud a;
        a.setPorts(5, onPort);
        a.begin(460800, true, onBegin, onWrite, onLog, 0);
        uint32_t t = 10;
        for (; t <= 30000; t += 10) step(a, t);
        rx.port = 3;
        uint32_t movedAt = t;
        bool earlyElsewhere = false;
        for (; t <= movedAt + 55000; t += 10) { step(a, t); if (curPort != 0) earlyElsewhere = true; }
        CHECK(!earlyElsewhere);
        for (; t <= movedAt + 240000; t += 10) step(a, t);
        CHECK(a.port() == 3);
        CHECK(!a.searching());
        CHECK(writesElsewhere == 0);
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
