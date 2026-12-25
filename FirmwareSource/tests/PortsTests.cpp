// Host tests of the port glue (common/AogGnssPorts.h, common/AogTm171Ports.h): receivers and a TM171 plugged into the
// sockets in every order, the firmware's loop run on them.
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include "Arduino.h"
#include <cstdio>
#include <deque>
#include <string>

// ---- stand-ins for the Teensy's serial ports ----

struct Stream
{
    virtual ~Stream() {}
    virtual int available() = 0;
    virtual int peek() = 0;
    virtual int read() = 0;
    virtual size_t write(uint8_t) = 0;
};

enum Device { Nothing, Receiver, HeadingReceiver, Tm171 };

struct HardwareSerial : public Stream
{
    uint32_t speed = 0;
    std::deque<uint8_t> rx;
    Device device = Nothing;
    uint32_t deviceSpeed = 0;
    int written = 0;
    void begin(uint32_t b) { speed = b; rx.clear(); }
    void end() { speed = 0; rx.clear(); }
    void addMemoryForRead(void*, size_t) {}
    int available() override { return (int)rx.size(); }
    int peek() override { return rx.empty() ? -1 : rx.front(); }
    int read() override { if (rx.empty()) return -1; int b = rx.front(); rx.pop_front(); return b; }
    size_t write(uint8_t) override { written++; return 1; }
    size_t write(const uint8_t*, size_t n) { written += (int)n; return n; }
    void receive(const uint8_t* d, size_t n)
    {
        for (size_t i = 0; i < n && rx.size() < 2000; i++)
            if (speed == deviceSpeed) rx.push_back(d[i]); else if (speed != 0) rx.push_back((uint8_t)(d[i] * 7 + 13));
    }
};

struct ShimSerial { template <class T> void print(T) {} template <class T> void println(T) {} void println() {} };
static ShimSerial Serial;

#include "../common/AogTm171Ports.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

// ---- the board and the firmware's loop (as AIO v4: position receiver on Serial7, heading receiver on Serial2) ----

static HardwareSerial Serial7, Serial2, Serial1, Serial3, Serial5;
static HardwareSerial* gps1 = &Serial7;
static HardwareSerial* gps2 = &Serial2;
static AogGnssAutoBaud baud1, baud2;
static HardwareSerial* const ports[] = { &Serial7, &Serial2, &Serial1, &Serial3 };
static const char* const names[] = { "Serial7", "Serial2", "Serial1", "Serial3" };
static bool steering = false;
static AogTm171Reading last;
static uint32_t takenAt = 0;
static int silences = 0;

static void begin1(uint32_t b) { gps1->begin(b); }
static void begin2(uint32_t b) { gps2->begin(b); }
static void write1(const uint8_t* d, size_t n) { gps1->write(d, n); }
static void write2(const uint8_t* d, size_t n) { gps2->write(d, n); }

static void start()   // power on; the EEPROM stays
{
    HardwareSerial* all[] = { &Serial7, &Serial2, &Serial1, &Serial3, &Serial5 };
    for (HardwareSerial* p : all) *p = HardwareSerial();
    gps1 = &Serial7; gps2 = &Serial2;
    baud1 = AogGnssAutoBaud(); baud2 = AogGnssAutoBaud();
    tm171 = AogTm171();
    AogTm171Ports::taken = AogTm171Ports::opened = nullptr;
    AogTm171Ports::expected = AogTm171Ports::lost = false;
    AogGnssPorts::reserved = nullptr;
    AogGnssPorts::gps2Items = AogGnssPorts::gps2SeenMs = AogGnssPorts::gps2Gga = AogGnssPorts::gps2GgaMs = 0;
    steering = false;
    takenAt = 0;
    last = AogTm171Reading();
    shimMillis = 1000;
    Serial7.begin(460800); Serial2.begin(460800); Serial3.begin(115200); Serial5.begin(115200);
    baud1.begin(460800, true, begin1, write1, nullptr, millis());
    baud2.begin(460800, false, begin2, write2, nullptr, millis());
    AogGnssPorts::setup(baud1, &baud2, gps1, &gps2, &Serial3, 115200, ports, names, 4);
    AogTm171Ports::setup(&Serial5, &gps2, &baud2);
}

static void plug(HardwareSerial& p, Device d, uint32_t speed) { p.device = d; p.deviceSpeed = speed; }

static void nmea(HardwareSerial& p, const char* body)
{
    uint8_t x = 0;
    for (const char* c = body; *c; c++) x ^= (uint8_t)*c;
    char line[120];
    int n = std::snprintf(line, sizeof(line), "$%s*%02X\r\n", body, x);
    p.receive((const uint8_t*)line, (size_t)n);
}

static void sendRpy(HardwareSerial& p, float roll, float pitch, float yaw)
{
    uint8_t b[25] = { 0xAA, 0x55, 20, 35 };
    memcpy(b + 11, &roll, 4); memcpy(b + 15, &pitch, 4); memcpy(b + 19, &yaw, 4);
    uint16_t c = AogTm171Parser::crc16(b + 2, 21);
    b[23] = (uint8_t)c; b[24] = (uint8_t)(c >> 8);
    p.receive(b, 25);
}

static void run(uint32_t ms)
{
    HardwareSerial* all[] = { &Serial7, &Serial2, &Serial1, &Serial3, &Serial5 };
    for (uint32_t end = shimMillis + ms; shimMillis < end; shimMillis += 5)
    {
        if (shimMillis % 40 == 0)
            for (HardwareSerial* p : all) if (p->device == Tm171) sendRpy(*p, 2, -3, -90);
        if (shimMillis % 100 == 0)
            for (HardwareSerial* p : all)
            {
                if (p->device == Receiver) nmea(*p, "GNGGA,101010.00,4700.0,N,01900.0,E,4,20,0.6,100.0,M,40.0,M,1.0,0000");
                if (p->device == HeadingReceiver)
                {
                    uint8_t f[80], payload[64] = { 1 };
                    p->receive(f, AogGnssAutoBaud::ubxFrame(f, 0x01, 0x3C, payload, 64));
                }
            }

        while (gps1->available()) baud1.feed((uint8_t)gps1->read());
        baud1.poll(millis());
        AogGnssPorts::poll();
        if (AogGnssPorts::gps2Free()) baud2.poll(millis());
        while (AogGnssPorts::gps2Free() && gps2->available())
        {
            uint8_t b = (uint8_t)gps2->read();
            AogTm171Ports::heard(b);
            baud2.feed(b);
        }
        if (AogTm171Ports::poll(steering, true)) takenAt = millis();
        AogTm171Reading r;
        if (tm171.next(r)) last = r;
        if (AogTm171Ports::fellSilent()) silences++;
    }
}

static bool working() { return tm171.alive(millis()) && fabsf(last.headingDeg - 270) < 0.01f && last.rollDeg == 2; }
static bool position(HardwareSerial& p) { return gps1 == &p && !baud1.searching() && baud1.ggaItems() > 0; }

int main()
{
    std::printf("receiver in its socket, TM171 in the heading receiver's\n");
    start(); plug(Serial7, Receiver, 460800); plug(Serial2, Tm171, 115200);
    run(60000);
    CHECK(working() && position(Serial7) && tm171.place() == AogTm171::HeadingPort);
    CHECK(takenAt > 0 && takenAt < 31000);
    std::printf("  taken %u ms after the start\n", (unsigned)(takenAt - 1000));
    int before = Serial2.written;
    run(60000);
    CHECK(working() && Serial2.written == before);          // nothing is written to it any more

    std::printf("the next start: there at once\n");
    start(); plug(Serial7, Receiver, 460800); plug(Serial2, Tm171, 115200);
    run(1000);
    CHECK(working() && takenAt < 1500);

    std::printf("the receiver silent for minutes: the search leaves the TM171 alone\n");
    run(5000); plug(Serial7, Nothing, 0);
    run(240000); CHECK(working());
    plug(Serial7, Receiver, 460800);
    run(90000); CHECK(working() && position(Serial7));

    std::printf("a second F9P in the TM171's place: found, and the TM171 not expected there any more\n");
    start(); plug(Serial7, Receiver, 460800); plug(Serial2, HeadingReceiver, 460800);
    run(60000);
    CHECK(!tm171.used() && gps2 == &Serial2 && baud2.validItems() > 10 && baud2.baud() == 460800);
    CHECK(EEPROM.read(302) == 0xFF);

    std::printf("the two sockets the other way round\n");
    start(); plug(Serial2, Receiver, 460800); plug(Serial7, Tm171, 115200);
    run(180000);
    CHECK(position(Serial2) && gps2 == &Serial7 && working());
    std::printf("  taken %u ms after the start\n", (unsigned)(takenAt - 1000));
    start(); plug(Serial2, Receiver, 460800); plug(Serial7, Tm171, 115200);
    run(2000);
    CHECK(position(Serial2) && working());                  // the next start: at once

    std::printf("receiver at another speed and the TM171 beside it\n");
    EEPROM = ShimEeprom();
    start(); plug(Serial7, Receiver, 115200); plug(Serial2, Tm171, 115200);
    run(90000);
    CHECK(working() && position(Serial7) && baud1.baud() == 115200);

    std::printf("TM171 on the serial IMU port, two F9Ps in the sockets\n");
    EEPROM = ShimEeprom();
    start(); plug(Serial7, Receiver, 460800); plug(Serial2, HeadingReceiver, 460800); plug(Serial5, Tm171, 115200);
    run(3000);
    CHECK(working() && tm171.place() == AogTm171::ImuPort && takenAt < 1500);
    run(30000);
    CHECK(position(Serial7) && baud2.validItems() > 10 && EEPROM.read(302) == 0xFF);

    std::printf("steering: not taken until it stops\n");
    start(); plug(Serial7, Receiver, 460800); plug(Serial5, Tm171, 115200); steering = true;
    run(20000); CHECK(!tm171.used());
    steering = false; run(500); CHECK(working());

    std::printf("plugged in late, pulled out and back\n");
    EEPROM = ShimEeprom();
    start(); plug(Serial7, Receiver, 460800);
    run(100000); CHECK(!tm171.used());
    plug(Serial2, Tm171, 115200); run(60000); CHECK(working());
    plug(Serial2, Nothing, 0); silences = 0;
    run(2000); CHECK(!tm171.alive(millis()) && silences == 1 && position(Serial7) && AogGnssPorts::radioFree());
    plug(Serial2, Tm171, 115200); run(500); CHECK(working());

    std::printf("no TM171 at all: nothing taken\n");
    EEPROM = ShimEeprom();
    start(); plug(Serial7, Receiver, 460800); run(120000);
    CHECK(!tm171.used() && position(Serial7));

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
