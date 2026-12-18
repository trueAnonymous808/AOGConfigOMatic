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

int main()
{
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
