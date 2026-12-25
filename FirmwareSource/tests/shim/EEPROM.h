// Host stand-in for the Teensy's EEPROM (host tests only): blank is 0xFF.
#pragma once
#include <stdint.h>
#include <string.h>

struct ShimEeprom
{
    uint8_t d[4096];
    ShimEeprom() { memset(d, 0xFF, sizeof(d)); }
    uint8_t read(int a) { return d[a]; }
    void write(int a, uint8_t v) { d[a] = v; }
    void update(int a, uint8_t v) { d[a] = v; }
};
static ShimEeprom EEPROM;
