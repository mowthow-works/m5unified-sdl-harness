#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"

#ifdef __cplusplus
#include <algorithm>
#include <string>
#include <type_traits>
#endif

#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#ifndef DRAM_ATTR
#define DRAM_ATTR
#endif
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR
#endif

#ifndef pgm_read_byte
#define pgm_read_byte(addr) (*(const uint8_t*)(addr))
#endif
#ifndef pgm_read_word
#define pgm_read_word(addr) (*(const uint16_t*)(addr))
#endif
#ifndef pgm_read_dword
#define pgm_read_dword(addr) (*(const uint32_t*)(addr))
#endif

#ifndef LOW
#define LOW 0
#endif
#ifndef HIGH
#define HIGH 1
#endif
#ifndef INPUT
#define INPUT 0x01
#endif
#ifndef OUTPUT
#define OUTPUT 0x02
#endif
#ifndef INPUT_PULLUP
#define INPUT_PULLUP 0x05
#endif

#ifdef __cplusplus
extern "C" {
#endif

uint32_t millis(void);
uint32_t micros(void);
void delay(uint32_t ms);
void delayMicroseconds(uint32_t us);
int log_printf(const char* format, ...) __attribute__((format(printf, 1, 2)));
void disableCore0WDT(void);
void disableCore1WDT(void);
static inline void yield(void) {}
static inline void pinMode(uint8_t, uint8_t) {}
static inline void digitalWrite(uint8_t, uint8_t) {}
static inline int digitalRead(uint8_t) { return HIGH; }

#ifdef __cplusplus
}

template <typename T, typename U>
constexpr auto min(const T& a, const U& b) -> typename std::common_type<T, U>::type {
    using R = typename std::common_type<T, U>::type;
    return static_cast<R>(a) < static_cast<R>(b) ? static_cast<R>(a) : static_cast<R>(b);
}

template <typename T, typename U>
constexpr auto max(const T& a, const U& b) -> typename std::common_type<T, U>::type {
    using R = typename std::common_type<T, U>::type;
    return static_cast<R>(a) > static_cast<R>(b) ? static_cast<R>(a) : static_cast<R>(b);
}

template <typename T, typename L, typename H>
constexpr auto constrain(const T& x, const L& lo, const H& hi) -> typename std::common_type<T, L, H>::type {
    using R = typename std::common_type<T, L, H>::type;
    const R rx = static_cast<R>(x);
    const R rlo = static_cast<R>(lo);
    const R rhi = static_cast<R>(hi);
    return rx < rlo ? rlo : (rx > rhi ? rhi : rx);
}

class String {
public:
    String() = default;
    String(const char* s) : data_(s ? s : "") {}
    String(const std::string& s) : data_(s) {}
    String(int v) : data_(std::to_string(v)) {}
    String(unsigned int v) : data_(std::to_string(v)) {}
    String(long v) : data_(std::to_string(v)) {}
    String(unsigned long v) : data_(std::to_string(v)) {}

    const char* c_str() const { return data_.c_str(); }
    size_t length() const { return data_.size(); }
    bool isEmpty() const { return data_.empty(); }
    void clear() { data_.clear(); }
    bool equals(const String& other) const { return data_ == other.data_; }
    bool operator==(const String& other) const { return data_ == other.data_; }
    bool operator!=(const String& other) const { return data_ != other.data_; }
    bool operator==(const char* s) const { return data_ == (s ? s : ""); }
    String& operator+=(const String& rhs) { data_ += rhs.data_; return *this; }
    String& operator+=(const char* rhs) { if (rhs) data_ += rhs; return *this; }
    String operator+(const String& rhs) const { return String(data_ + rhs.data_); }
    String operator+(const char* rhs) const { return String(data_ + (rhs ? rhs : "")); }
    int indexOf(char ch, unsigned int from = 0) const {
        size_t pos = data_.find(ch, from);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }
    String substring(unsigned int begin_idx) const {
        return begin_idx >= data_.size() ? String() : String(data_.substr(begin_idx));
    }
    String substring(unsigned int begin_idx, unsigned int end_idx) const {
        if (begin_idx >= data_.size() || end_idx <= begin_idx) return String();
        return String(data_.substr(begin_idx, end_idx - begin_idx));
    }
    void trim() {
        size_t first = data_.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) { data_.clear(); return; }
        size_t last = data_.find_last_not_of(" \t\r\n");
        data_ = data_.substr(first, last - first + 1);
    }
    int toInt() const { return std::atoi(data_.c_str()); }

private:
    std::string data_;
};

struct EspClass {
    uint32_t getPsramSize() const { return 8u * 1024u * 1024u; }
    uint32_t getFreePsram() const { return 6u * 1024u * 1024u; }
    uint32_t getHeapSize() const { return 512u * 1024u; }
    uint32_t getFreeHeap() const { return 256u * 1024u; }
    void restart() const { esp_restart(); }
};
extern EspClass ESP;

struct HardwareSerial {
    void begin(unsigned long) {}
    template <typename... Args>
    int printf(const char* fmt, Args... args) {
        return std::printf(fmt, args...);
    }
    void println(const char* s = "") { std::printf("%s\n", s ? s : ""); }
    void print(const char* s) { if (s) std::printf("%s", s); }
    int available() { return 0; }
    int read() { return -1; }
};
extern HardwareSerial Serial;
#endif
