#pragma once
#include <cstring>
#include <map>
#include <string>
#include "Arduino.h"
extern bool simMagCalibrated;
inline std::map<std::string, std::string> simFlash; // Overlever en simuleret genstart
struct Preferences {
    bool begin(const char*, bool) { return true; }
    void end() {}
    void putFloat(const char*, float) {}
    void putBool(const char*, bool) {}
    void putInt(const char*, int) {}
    int getInt(const char*, int d) { return d; }
    float getFloat(const char*, float d) { return d; }
    bool getBool(const char* key, bool d) { return strcmp(key, "magCal") == 0 ? simMagCalibrated : d; }
    size_t putBytes(const char* key, const void* data, size_t size) { simFlash[key].assign((const char*)data, size); return size; }
    size_t getBytesLength(const char* key) { return simFlash.count(key) ? simFlash[key].size() : 0; }
    size_t getBytes(const char* key, void* data, size_t size) { memcpy(data, simFlash[key].data(), size); return size; }
    void putUInt(const char* key, uint32_t value) { putBytes(key, &value, sizeof(value)); }
    uint32_t getUInt(const char* key, uint32_t value) { if (getBytesLength(key)) getBytes(key, &value, sizeof(value)); return value; }
    void remove(const char* key) { simFlash.erase(key); }
    size_t putString(const char* key, const String& value) { return putBytes(key, value.data(), value.size()); }
    String getString(const char* key, const char* value) { return simFlash.count(key) ? String(simFlash[key]) : String(value); }
    void clear() { simFlash.clear(); }
};
