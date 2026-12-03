#pragma once

#include "Arduino.h"
#include <functional>

enum HTTPMethod { HTTP_ANY, HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_DELETE };

class WebServer {
public:
    explicit WebServer(int port = 80) { (void)port; }
    void on(const char*, std::function<void()>) {}
    void on(const char*, HTTPMethod, std::function<void()>) {}
    void onNotFound(std::function<void()>) {}
    void begin() {}
    void stop() {}
    void handleClient() {}
    void send(int, const char* = nullptr, const char* = nullptr) {}
    void send(int, const char*, const String&) {}
};
