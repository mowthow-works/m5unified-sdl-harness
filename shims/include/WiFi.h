#pragma once

#include "Arduino.h"

enum wl_status_t {
    WL_IDLE_STATUS = 0,
    WL_NO_SSID_AVAIL = 1,
    WL_CONNECTED = 3,
    WL_DISCONNECTED = 6,
};

enum wifi_mode_t {
    WIFI_OFF = 0,
    WIFI_STA = 1,
    WIFI_AP = 2,
    WIFI_AP_STA = 3,
};

struct IPAddress {
    uint8_t octets[4] = {127, 0, 0, 1};
    String toString() const { return String("127.0.0.1"); }
};

class WiFiClass {
public:
    bool mode(wifi_mode_t) { return true; }
    bool softAP(const char*, const char* = nullptr) { return false; }
    bool softAPdisconnect(bool = false) { return true; }
    bool disconnect(bool = false) { return true; }
    wl_status_t begin(const char*, const char* = nullptr) { return WL_DISCONNECTED; }
    wl_status_t status() const { return WL_DISCONNECTED; }
    IPAddress localIP() const { return IPAddress{}; }
    IPAddress softAPIP() const { return IPAddress{192, 168, 4, 1}; }
};

extern WiFiClass WiFi;
