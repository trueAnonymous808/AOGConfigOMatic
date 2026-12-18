// Host stand-in for the parts of the Teensy core the shared headers use (host tests only).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define FASTRUN

static uint32_t shimMillis = 0, shimMicros = 0;
inline uint32_t millis() { return shimMillis; }
inline uint32_t micros() { return shimMicros; }
inline void delay(uint32_t ms) { shimMillis += ms; shimMicros += ms * 1000; }
inline void __disable_irq() {}
inline void __enable_irq() {}

class IPAddress
{
public:
    IPAddress() { b_[0] = b_[1] = b_[2] = b_[3] = 0; }
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) { b_[0] = a; b_[1] = b; b_[2] = c; b_[3] = d; }
    bool operator==(const IPAddress& o) const { return memcmp(b_, o.b_, 4) == 0; }
    uint8_t operator[](int i) const { return b_[i]; }

private:
    uint8_t b_[4];
};
