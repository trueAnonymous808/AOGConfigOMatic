// Steering safety shared by the autosteer sketches (added, not in the original AgOpenGPS Boards firmware):
// - a time-based watchdog: the steering stops when no PGN 254 that asks for steering came for 750 ms. The loop
//   counter it replaces gave 100 loops = 2.5 s (25 ms loop) or 4 s (CANBUS, 40 ms loop) on the last setpoint.
// - WAS reading checks: an ADS1115 that does not answer, or a single input at the rails (a broken wire), is a fault;
//   +-50 degrees and 25 km/h cut the steering (as AIO v4 did already, now in every sketch). 3 bad reads in a row cut.
// - a Kp-only change is stored once steering is off, at most once a minute.
// - Keya motor: its current decoded whole and signed, the enable command once per engage (not
//   with every speed command, which overrode the motor's own shutdown), and its link lost after 500 ms of silence.
// Plain functions without the Teensy core: host tests in tests/SteerSafetyTests.cpp.

#pragma once
#include <stdint.h>

// ---- watchdog ----
static const uint32_t AogSteerTimeoutMs = 750;

// lastValidMs: millis() of the last PGN 254 that asked for steering (and was allowed to)
inline bool aogSteerTimedOut(uint32_t lastValidMs, uint32_t nowMs)
{
    return (uint32_t)(nowMs - lastValidMs) > AogSteerTimeoutMs;   // unsigned: right across the millis() overflow
}

// ---- WAS ----
static const float AogWasMaxDeg = 50.0f;     // AIO v4's inputWAS window
static const float AogMaxSteerKmh = 25.0f;

// ADS1115 single input at +-6.144 V, after the >> 1 the sketches do: 0 V = 0, 5 V = 13333. A sensor on the 5 V
// supply does not sit at the rails; a broken wire, a short or a dead converter does (a failed read gave -1).
static const int16_t AogWasRawMin = 20;      // ~7 mV
static const int16_t AogWasRawMax = 14000;   // ~5.25 V: more than the supply (some sensors reach ~13610)

// readOk: the I2C read gave both bytes. Differential readings can be anything (negative too): only the read counts.
inline bool aogWasReadBad(bool readOk, int16_t raw, bool singleInput)
{
    if (!readOk) return true;
    return singleInput && (raw < AogWasRawMin || raw > AogWasRawMax);
}

// the angle outside the sensor's window (or no number at all), or too fast to steer
inline bool aogSteerOutOfRange(float angleDeg, float speedKmh)
{
    if (!(angleDeg >= -AogWasMaxDeg && angleDeg <= AogWasMaxDeg)) return true;   // NaN fails both
    return speedKmh > AogMaxSteerKmh;
}

// A bad WAS read cuts the steering only after AogWasBadReadsToCut of them in a row (~75 ms at 40 Hz): one I2C glitch
// or one spike does not kick out, a dead converter or a broken wire still does at once. Until then the sketch keeps
// the last good angle.
static const uint8_t AogWasBadReadsToCut = 3;

struct AogWasFilter
{
    uint8_t badRun = 0;

    // readBad: aogWasReadBad of this read. Returns whether to cut the steering.
    bool update(bool readBad)
    {
        if (!readBad) { badRun = 0; return false; }
        if (badRun < 255) badRun++;
        return badRun >= AogWasBadReadsToCut;
    }
};

// ---- settings store ----
// A Kp-only change (the auto tuner sends one per pass) is not written to EEPROM at once - flash writes stop the
// interrupts while steering. It is written once steering is off, at most once per AogSettingsSaveGapMs. Any other
// change is still written at once (and counts as a write).
static const uint32_t AogSettingsSaveGapMs = 60000;

struct AogDeferredSave
{
    bool dirty = false;
    bool everSaved = false;
    uint32_t savedMs = 0;

    void markDirty() { dirty = true; }
    void saved(uint32_t nowMs) { dirty = false; everSaved = true; savedMs = nowMs; }

    bool due(bool steering, uint32_t nowMs) const
    {
        if (!dirty || steering) return false;
        return !everSaved || (uint32_t)(nowMs - savedMs) >= AogSettingsSaveGapMs;
    }
};

// ---- Keya motor ----
static const uint32_t AogKeyaLostMs = 500;

// The answer to the current query (0x2100 sub 1): a signed 32-bit value in data bytes 4..7, little endian. Returned
// as its size x2.5 (AgOpenGPS shows the sensor value as "amps" this way), at most 255 - the take-over kick-out compares
// it with the limit, whichever way the motor turns. (Only byte 4 into an int8_t wrapped negative from 52 up.)
inline float aogKeyaCurrent(const uint8_t* buf)
{
    int32_t i = (int32_t)((uint32_t)buf[4] | ((uint32_t)buf[5] << 8) | ((uint32_t)buf[6] << 16) | ((uint32_t)buf[7] << 24));
    int64_t size = i < 0 ? -(int64_t)i : (int64_t)i;
    if (size >= 102) return 255.0f;   // 102 x 2.5 = 255
    return (float)size * 2.5f;
}

// When the enable command goes out: once when steering is engaged, not again while it stays engaged - also not when
// the drive merely passes through 0 (the sketch then sends speed 0 to the still enabled motor; the disable goes out
// only when steering is off). A motor that switched itself off (stall, over current: the driver holding the wheel)
// stays off until steering is engaged again.
//
// The motor's own shutdown is read from the heartbeat's byte 7 bit 0 ("disabled"). That bit's meaning is not proven
// on hardware, so the check is fail-safe both ways: it only counts after the motor reported enabled (bit 0 clear)
// since the enable, and the bit must stay set for AogKeyaShutdownMs. With the bit's meaning the other way round the
// motor never "reports enabled" while running, so the check never cuts the steering (it only logs, see
// neverReportedEnabled) - steering stays usable as before.
static const uint32_t AogKeyaShutdownMs = 1000;
static const uint32_t AogKeyaEnableLogMs = 2000;

struct AogKeyaEnable
{
    bool sent = false;            // the enable went out for this engage
    uint32_t sentMs = 0;
    bool seenEnabled = false;     // a heartbeat with bit 0 clear came after the enable
    bool disabledRun = false;     // bit 0 set since disabledSinceMs (after seenEnabled)
    uint32_t disabledSinceMs = 0;

    // engaged: steering is on this cycle (whatever the drive value). Returns whether to send the enable now.
    bool onDrive(bool engaged, uint32_t nowMs)
    {
        if (!engaged) { forget(); return false; }
        if (sent) return false;
        sent = true;
        sentMs = nowMs;
        seenEnabled = false;
        disabledRun = false;
        return true;
    }

    // every heartbeat while detected. Returns true once the motor switched itself off: it reported enabled after the
    // enable and then disabled for AogKeyaShutdownMs without a break.
    bool onHeartbeat(bool reportsDisabled, uint32_t nowMs)
    {
        if (!sent) return false;
        if (!reportsDisabled) { seenEnabled = true; disabledRun = false; return false; }
        if (!seenEnabled) return false;
        if (!disabledRun) { disabledRun = true; disabledSinceMs = nowMs; return false; }
        return (uint32_t)(nowMs - disabledSinceMs) >= AogKeyaShutdownMs;
    }

    // for a log line: engaged for a while and the motor never reported enabled (the bit may mean the other thing)
    bool neverReportedEnabled(uint32_t nowMs) const
    {
        return sent && !seenEnabled && (uint32_t)(nowMs - sentMs) > AogKeyaEnableLogMs;
    }

    void forget() { sent = false; seenEnabled = false; disabledRun = false; }
};

// lastFrameMs: millis() of the last frame from the motor (heartbeat or an answer)
inline bool aogKeyaLinkLost(bool detected, uint32_t lastFrameMs, uint32_t nowMs)
{
    return detected && (uint32_t)(nowMs - lastFrameMs) > AogKeyaLostMs;
}
