// Filer i hukommelsen, så de overlever en simuleret genstart
#pragma once
#include <map>
#include <string>
#include <vector>
#include "Arduino.h"
typedef std::vector<uint8_t> SimFile;
struct File {
    SimFile* file = nullptr;
    operator bool() const { return file != nullptr; }
    size_t read(uint8_t* data, size_t size) { size = std::min(size, file->size()); memcpy(data, file->data(), size); return size; }
    size_t write(const uint8_t* data, size_t size) { file->assign(data, data + size); return size; }
    void close() {}
};
struct LittleFSStub {
    std::map<std::string, SimFile> files;
    File open(const char* name, const char* mode) {
        if (mode[0] == 'r' && !files.count(name)) return {};
        return {&files[name]};
    }
};
inline LittleFSStub LittleFS;
