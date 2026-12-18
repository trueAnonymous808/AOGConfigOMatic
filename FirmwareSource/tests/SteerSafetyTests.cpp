// Host tests of common/AogSteerSafety.h: the time-based watchdog, the WAS reading checks, the steering window and
// speed cut, and the Keya motor's current, enable and link checks.
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include "../common/AogSteerSafety.h"
#include <cstdio>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)
#define NEAR(a, b) (((a) - (b)) < 0.001f && ((b) - (a)) < 0.001f)

int main()
{
    {
        std::printf("watchdog: steering stops 750 ms after the last PGN 254 that asked for it, whatever the loop time\n");
        CHECK(!aogSteerTimedOut(1000, 1000));
        CHECK(!aogSteerTimedOut(1000, 1750));
        CHECK(aogSteerTimedOut(1000, 1751));
        CHECK(aogSteerTimedOut(1000, 5000));
        // millis() running over (49 days): still the time between them
        CHECK(!aogSteerTimedOut(0xFFFFFF00u, 0x00000100u));
        CHECK(aogSteerTimedOut(0xFFFFFF00u, 0x00000300u));
    }
    {
        std::printf("WAS: a failed ADS1115 read or a single input at the rails is a fault\n");
        CHECK(aogWasReadBad(false, 6805, true));       // the converter did not answer
        CHECK(aogWasReadBad(false, 100, false));
        CHECK(aogWasReadBad(true, -1, true));          // 0xFFFF >> 1: the old "no answer" value
        CHECK(aogWasReadBad(true, 0, true));           // 0 V: a broken wire
        CHECK(aogWasReadBad(true, AogWasRawMin - 1, true));
        CHECK(!aogWasReadBad(true, AogWasRawMin, true));
        CHECK(!aogWasReadBad(true, 6805, true));       // straight ahead, 2.5 V
        CHECK(!aogWasReadBad(true, 13333, true));      // 5 V
        CHECK(aogWasReadBad(true, AogWasRawMax + 1, true));
        CHECK(!aogWasReadBad(true, -1, false));        // differential: negative readings are normal
        CHECK(!aogWasReadBad(true, -6000, false));
    }
    {
        std::printf("WAS: a sensor up to its 5 V supply (raw ~13610) is no fault, ~5.25 V and up is\n");
        CHECK(AogWasRawMax >= 14000);
        CHECK(!aogWasReadBad(true, 13610, true));
        CHECK(!aogWasReadBad(true, 13900, true));
    }
    {
        std::printf("WAS: 3 bad reads in a row cut, one glitch does not\n");
        AogWasFilter f;
        CHECK(!f.update(true));            // one glitch
        CHECK(!f.update(false));           // good again: counter reset
        CHECK(!f.update(true));
        CHECK(!f.update(true));
        CHECK(f.update(true));             // third in a row: cut
        CHECK(f.update(true));             // stays cut while bad
        CHECK(!f.update(false));
        for (int i = 0; i < 300; i++) f.update(true);   // no counter overflow
        CHECK(f.update(true));
    }
    {
        std::printf("Settings: a Kp-only change is stored after steering went off, at most once a minute\n");
        AogDeferredSave s;
        CHECK(!s.due(false, 0));                     // nothing changed
        s.markDirty();
        CHECK(!s.due(true, 1000));                   // steering: not now
        CHECK(s.due(false, 1000));                   // never stored yet: at once
        s.saved(1000);
        CHECK(!s.due(false, 2000));
        s.markDirty();
        CHECK(!s.due(false, 1000 + AogSettingsSaveGapMs - 1));   // too soon after the last write
        CHECK(!s.due(true, 1000 + AogSettingsSaveGapMs));        // steering again
        CHECK(s.due(false, 1000 + AogSettingsSaveGapMs));
        s.saved(0xFFFFFF00u);
        s.markDirty();
        CHECK(!s.due(false, 0x00000100u));           // 512 ms across the millis() overflow
        CHECK(s.due(false, 0xFFFFFF00u + AogSettingsSaveGapMs));
        s.saved(5000);                               // a full write (other settings) clears it
        CHECK(!s.due(false, 5000 + AogSettingsSaveGapMs));
    }
    {
        std::printf("window and speed: +-50 degrees and 25 km/h as AIO v4\n");
        CHECK(!aogSteerOutOfRange(0, 10));
        CHECK(!aogSteerOutOfRange(50.0f, 10));
        CHECK(!aogSteerOutOfRange(-50.0f, 10));
        CHECK(aogSteerOutOfRange(50.1f, 10));
        CHECK(aogSteerOutOfRange(-50.1f, 10));
        CHECK(!aogSteerOutOfRange(0, 25.0f));
        CHECK(aogSteerOutOfRange(0, 25.1f));
        CHECK(aogSteerOutOfRange(0.0f / 0.0f, 10));    // NaN (CPD 0): no angle at all
    }
    {
        std::printf("Keya current: the whole signed 32-bit value, its size x2.5, at most 255\n");
        uint8_t b[8] = { 0x60, 0x00, 0x21, 0x01, 3, 0, 0, 0 };
        CHECK(NEAR(aogKeyaCurrent(b), 7.5f));
        uint8_t n[8] = { 0x60, 0x00, 0x21, 0x01, 0xFD, 0xFF, 0xFF, 0xFF };   // -3: the other direction
        CHECK(NEAR(aogKeyaCurrent(n), 7.5f));
        uint8_t m[8] = { 0x60, 0x00, 0x21, 0x01, 52, 0, 0, 0 };              // 130: wrapped negative in an int8_t
        CHECK(NEAR(aogKeyaCurrent(m), 130.0f));
        uint8_t big[8] = { 0x60, 0x00, 0x21, 0x01, 200, 0, 0, 0 };
        CHECK(NEAR(aogKeyaCurrent(big), 255.0f));
        uint8_t hi[8] = { 0x60, 0x00, 0x21, 0x01, 0x00, 0x01, 0, 0 };        // 256: the high byte counts too
        CHECK(NEAR(aogKeyaCurrent(hi), 255.0f));
        uint8_t mn[8] = { 0x60, 0x00, 0x21, 0x01, 0x00, 0x00, 0x00, 0x80 };  // INT32_MIN
        CHECK(NEAR(aogKeyaCurrent(mn), 255.0f));
        uint8_t z[8] = { 0x60, 0x00, 0x21, 0x01, 0, 0, 0, 0 };
        CHECK(NEAR(aogKeyaCurrent(z), 0.0f));
    }
    {
        std::printf("Keya enable: once per engage, not when the drive passes through 0\n");
        AogKeyaEnable e;
        CHECK(!e.onDrive(false, 0));       // steering off: no enable
        CHECK(e.onDrive(true, 100));       // engaging: enable
        CHECK(!e.onDrive(true, 125));      // engaged (drive 50, 0, -40 ...): no more enables
        CHECK(!e.onDrive(true, 150));
        CHECK(!e.onDrive(false, 175));     // steering off (disable goes out)
        CHECK(e.onDrive(true, 200));       // engaged again: enable again
    }
    {
        std::printf("Keya: the motor switched itself off - only after it reported enabled, and for 1 s\n");
        AogKeyaEnable e;
        CHECK(!e.onHeartbeat(true, 1000));      // not engaged: disabled is expected
        e.onDrive(true, 1000);
        CHECK(!e.onHeartbeat(true, 1100));      // state from before the enable
        CHECK(!e.onHeartbeat(true, 5000));      // never reported enabled: never cuts (bit may mean the other thing)
        CHECK(e.neverReportedEnabled(1000 + AogKeyaEnableLogMs + 1));
        CHECK(!e.onHeartbeat(false, 5100));     // enabled
        CHECK(!e.neverReportedEnabled(6000));
        CHECK(!e.onHeartbeat(true, 6000));      // disabled from now
        CHECK(!e.onHeartbeat(true, 6500));
        CHECK(!e.onHeartbeat(false, 6600));     // a single disabled spell under 1 s: no cut
        CHECK(!e.onHeartbeat(true, 7000));
        CHECK(!e.onHeartbeat(true, 7000 + AogKeyaShutdownMs - 1));
        CHECK(e.onHeartbeat(true, 7000 + AogKeyaShutdownMs));   // disabled for 1 s: shut itself off
        e.onDrive(false, 9000);                 // steering off: disabled is expected
        CHECK(!e.onHeartbeat(true, 9000));
        CHECK(!e.onHeartbeat(true, 11000));
        e.onDrive(true, 12000);
        e.onHeartbeat(false, 12100);
        e.forget();                             // the motor was lost: the next engage enables again
        CHECK(!e.onHeartbeat(true, 13000));
        CHECK(!e.onHeartbeat(true, 15000));
        CHECK(e.onDrive(true, 15000));
    }
    {
        std::printf("Keya link: lost after 500 ms without any frame from the motor\n");
        CHECK(!aogKeyaLinkLost(false, 0, 10000));
        CHECK(!aogKeyaLinkLost(true, 1000, 1500));
        CHECK(aogKeyaLinkLost(true, 1000, 1501));
        CHECK(!aogKeyaLinkLost(true, 0xFFFFFF00u, 0x00000010u));   // 272 ms across the overflow
    }

    if (failures) { std::printf("%d FAILED\n", failures); return 1; }
    std::printf("all passed\n");
    return 0;
}
