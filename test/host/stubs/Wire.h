// Simuleret MPU-9250: svarer på registerlæsninger ud fra robottens bevægelse
#pragma once
#include "Arduino.h"
struct WireStub {
    uint8_t addr = 0, reg = 0, buf[16] = {}; int count = 0, pos = 0, written = 0;
    void begin(int, int) {}
    void setClock(int) {}
    void beginTransmission(uint8_t a) { addr = a; written = 0; }
    void write(uint8_t v) { if (written++ == 0) reg = v; }
    uint8_t endTransmission(bool = true);
    void requestFrom(uint8_t a, uint8_t n);
    int available() { return count - pos; }
    uint8_t read() { return buf[pos++]; }
};
extern WireStub Wire;
