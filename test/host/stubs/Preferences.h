#pragma once
#include <cstring>
extern bool simMagCalibrated;
struct Preferences {
    bool begin(const char*, bool) { return true; }
    void end() {}
    void putFloat(const char*, float) {}
    void putBool(const char*, bool) {}
    float getFloat(const char*, float d) { return d; }
    bool getBool(const char* key, bool d) { return strcmp(key, "magCal") == 0 ? simMagCalibrated : d; }
};
