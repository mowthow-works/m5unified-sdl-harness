#include "m5_sdl_harness.hpp"
#include <cstdio>

namespace {
uint32_t g_frame = 0;
uint32_t g_last_fps_ms = 0;
uint32_t g_fps_frames = 0;
float g_fps = 0.0f;
}  // namespace

void setup(void) {
    auto cfg = M5.config();
    M5.begin(cfg);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextSize(1);

    // Startup beep via M5.Speaker (SDL audio backend)
    M5.Speaker.setVolume(96);
    M5.Speaker.tone(880, 100);

    std::printf("minimal_example: display=%dx%d\n", M5.Display.width(), M5.Display.height());
    std::fflush(stdout);
    g_last_fps_ms = SDL_GetTicks();
}

void loop(void) {
    M5.delay(16);
    M5.update();

    ++g_frame;
    ++g_fps_frames;
    const uint32_t now = SDL_GetTicks();
    if (now - g_last_fps_ms >= 1000) {
        g_fps = g_fps_frames * 1000.0f / static_cast<float>(now - g_last_fps_ms);
        g_fps_frames = 0;
        g_last_fps_ms = now;
    }

    // Header banner
    M5.Display.fillRect(0, 0, M5.Display.width(), 56, TFT_NAVY);
    M5.Display.setTextColor(TFT_WHITE, TFT_NAVY);
    M5.Display.setCursor(8, 8);
    M5.Display.printf("m5unified-sdl-harness (%dx%d)", M5.Display.width(), M5.Display.height());
    M5.Display.setCursor(8, 24);
    M5.Display.printf("Frame: %lu  FPS: %.1f", static_cast<unsigned long>(g_frame), g_fps);
    M5.Display.setCursor(8, 40);
    M5.Display.printf("Touch=Draw+Tone  Arrows=BtnA/B/C/PWR");

    // Touch input (mouse drag/click)
    auto td = M5.Touch.getDetail();
    if (td.isPressed()) {
        uint16_t color = static_cast<uint16_t>(((td.x * 7) ^ (td.y * 13) ^ g_frame) | 0x0821);
        M5.Display.fillCircle(td.x, td.y, 10, color);
        if (td.wasPressed()) {
            std::printf("touch down: (%d, %d)\n", td.x, td.y);
            std::fflush(stdout);
            M5.Speaker.tone(660 + (td.x % 400), 60);
        }
    }

    // Keyboard input mapped to M5Unified virtual buttons
    if (M5.BtnA.wasPressed()) {
        std::printf("BtnA (Left) pressed\n");
        std::fflush(stdout);
        M5.Speaker.tone(1046, 80);
    }
    if (M5.BtnB.wasPressed()) {
        std::printf("BtnB (Down) pressed\n");
        std::fflush(stdout);
        M5.Speaker.tone(1175, 80);
    }
    if (M5.BtnC.wasPressed()) {
        std::printf("BtnC (Right) pressed\n");
        std::fflush(stdout);
        M5.Speaker.tone(1319, 80);
    }
    if (M5.BtnPWR.wasPressed()) {
        std::printf("BtnPWR (Up) pressed\n");
        std::fflush(stdout);
        M5.Speaker.tone(1568, 80);
    }
}
