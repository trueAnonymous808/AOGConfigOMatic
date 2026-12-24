// Host tests of common/AogImuSummary.h: the PGN 0xB2 packing (header, length, CRC, the fields in their places).
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include "Arduino.h"
#include "../common/AogImuSummary.h"
#include <cstdio>
#include <vector>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static std::vector<uint8_t> out;
static void onSend(const uint8_t* d, size_t n) { out.assign(d, d + n); }
static int16_t i16(int at) { return (int16_t)(out[at] | (out[at + 1] << 8)); }

// a BNO08x that forgets its reports when it starts again, as the real one does
struct FakeImu
{
    int waiting = 0, enabled = 0;
    bool rotation = false, acceleration = false, reset = false;
    void startsAgain(bool told) { rotation = acceleration = false; waiting = 0; reset = told; }
    void turn() { waiting += rotation + acceleration; }
    bool dataAvailable() { if (waiting == 0) return false; waiting--; return true; }
    bool hasReset() { bool r = reset; reset = false; return r; }
    void enableGameRotationVector(uint16_t) { rotation = true; enabled++; }
    void enableAccelerometer(uint16_t) { acceleration = true; }
};

int main()
{
    {
        std::printf("BNO08x: started again by itself it is told anew what to report\n");
        FakeImu imu;
        AogImuReader reader;
        imu.enableGameRotationVector(20);
        imu.enableAccelerometer(20);
        uint32_t t = 1000;
        for (int i = 0; i < 100; i++) { t += 20; imu.turn(); CHECK(reader.read(imu, 20, t)); }
        CHECK(imu.enabled == 1);                      // left alone while it works
        imu.startsAgain(true);
        t += 20; CHECK(!reader.read(imu, 20, t));
        t += 20; imu.turn(); CHECK(reader.read(imu, 20, t));
        CHECK(imu.enabled == 2);

        // its message lost: a second without a reading, and then once a second only
        imu.startsAgain(false);
        for (int i = 0; i < 49; i++) { t += 20; imu.turn(); reader.read(imu, 20, t); }
        CHECK(imu.enabled == 2);
        for (int i = 0; i < 3; i++) { t += 20; imu.turn(); reader.read(imu, 20, t); }
        CHECK(imu.enabled == 3 && imu.rotation && imu.acceleration);

        // no answer at all: not asked over and over
        for (int i = 0; i < 500; i++) { t += 20; imu.startsAgain(false); reader.read(imu, 20, t); }
        CHECK(imu.enabled >= 11 && imu.enabled <= 14);
    }
    {
        std::printf("no readings: nothing sent\n");
        AogImuSummary s;
        out.clear();
        s.send(onSend);
        CHECK(out.empty());
    }
    {
        std::printf("100 Hz turning 10 deg/s, roll 2..4 degrees: the PGN and its fields\n");
        AogImuSummary s;
        shimMicros = 1000000;
        shimMillis = 1000;
        for (int k = 0; k <= 10; k++)
        {
            s.add(100.0f + k * 0.1f, 2.0f + (k % 3), 1, 0.5f, -0.25f, 9.81f);
            shimMicros += 10000;
        }
        out.clear();
        s.send(onSend);
        CHECK(out.size() == 34);
        CHECK(out[0] == 0x80 && out[1] == 0x81 && out[2] == 0x7F && out[3] == 0xB2 && out[4] == 28);
        uint8_t crc = 0;
        for (size_t i = 2; i < out.size() - 1; i++) crc += out[i];
        CHECK(crc == out.back());
        CHECK(i16(5) > 980 && i16(5) < 1020);   // yaw rate x100
        CHECK(i16(9) == 200 && i16(11) == 400);   // roll min / max x100
        CHECK(i16(17) == 1010);                    // last heading x10
        CHECK(out[21] == 11 && out[22] == 1);      // samples, IMU type
        CHECK(i16(27) == 50 && i16(29) == -25 && i16(31) == 981);   // acceleration x100
        out.clear();
        s.send(onSend);
        CHECK(out.empty());   // started again
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
