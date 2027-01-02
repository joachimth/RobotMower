// Minimal Arduino erstatning til simulering på PC
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
using std::min; using std::max; using std::abs;
#define PI 3.14159265358979f
#define OUTPUT 1
#define INPUT 0
#define HIGH 1
#define LOW 0
#define ADC_11db 3
#define constrain(x, lo, hi) ((x) < (lo) ? (lo) : ((x) > (hi) ? (hi) : (x)))

struct String : std::string {
    String(const char* s = "") : std::string(s) {}
    String(const std::string& s) : std::string(s) {}
    String(int v) : std::string(std::to_string(v)) {}
    String(float v, int d = 2) : String((double)v, d) {}
    int indexOf(const char* text) const { size_t at = find(text); return at == npos ? -1 : (int)at; }
    String substring(size_t from, size_t to) const { return from >= size() ? String() : String(substr(from, to - from)); }
    String(double v, int d = 2) { char b[40]; snprintf(b, sizeof b, "%.*f", d, v); assign(b); }
};
inline String operator+(const String& a, const String& b) { return String(static_cast<const std::string&>(a) + static_cast<const std::string&>(b)); }
inline String operator+(const char* a, const String& b) { return String(a) + b; }
inline String operator+(const String& a, const char* b) { return a + String(b); }

extern unsigned long simMicros;
void simAdvance(unsigned long us);
inline unsigned long micros() { return simMicros; }
inline unsigned long millis() { return simMicros / 1000; }
inline void delay(unsigned long ms) { simAdvance(ms * 1000); }
inline void delayMicroseconds(unsigned long us) { simAdvance(us); }

inline void feedLoopWDT() {}
inline uint32_t esp_random() { static uint32_t value = 1; return value = value * 1664525u + 1013904223u; }

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) (void)(mux)
#define portEXIT_CRITICAL(mux) (void)(mux)

extern int simPwm[40];
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
#define INPUT_PULLUP 2
#define FALLING 2
#define IRAM_ATTR
extern void (*simInterrupt[40])();
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterrupt(int pin, void (*handler)(), int) { simInterrupt[pin] = handler; }
unsigned long pulseIn(int pin, int level, unsigned long timeout);
inline int analogRead(int) { return 0; }
inline void analogReadResolution(int) {}
inline void analogSetAttenuation(int) {}
inline bool ledcAttach(int, int, int) { return true; }
inline bool ledcWrite(int pin, int duty) { simPwm[pin] = duty; return true; }

struct SerialStub {
    template <class... A> void printf(const char*, A...) {}
    template <class T> void print(T) {}
    template <class T> void println(T) {}
    void println() {}
};
extern SerialStub Serial;
