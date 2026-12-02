#pragma once

#include "Arduino.h"
#include <map>
#include <string>

class Preferences {
public:
    Preferences() = default;
    ~Preferences();

    bool begin(const char* name, bool readOnly = false, const char* partition_label = nullptr);
    void end();
    bool clear();
    bool remove(const char* key);
    bool isKey(const char* key) const;

    bool putBool(const char* key, bool value);
    bool getBool(const char* key, bool defaultValue = false) const;

    size_t putChar(const char* key, int8_t value);
    int8_t getChar(const char* key, int8_t defaultValue = 0) const;

    size_t putUChar(const char* key, uint8_t value);
    uint8_t getUChar(const char* key, uint8_t defaultValue = 0) const;

    size_t putInt(const char* key, int32_t value);
    int32_t getInt(const char* key, int32_t defaultValue = 0) const;

    size_t putUInt(const char* key, uint32_t value);
    uint32_t getUInt(const char* key, uint32_t defaultValue = 0) const;

    size_t putString(const char* key, const char* value);
    size_t putString(const char* key, const String& value);
    String getString(const char* key, const String& defaultValue = String()) const;

private:
    void load();
    bool save() const;
    std::string make_key(const char* key) const;

    bool opened_ = false;
    bool read_only_ = false;
    std::string ns_;
    std::string file_path_;
    std::map<std::string, std::string> entries_;
};
