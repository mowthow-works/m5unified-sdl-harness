#pragma once

#include <M5Unified.h>
#include <cstdint>
#include <mutex>

namespace m5_harness {

// Milliseconds after startup before requesting a clean SDL_QUIT, or 0 if disabled.
// Controlled by the M5_SDL_AUTO_EXIT_MS environment variable.
unsigned long auto_exit_ms();

// Request the SDL main loop to close cleanly.
void request_quit();

// Global mutex for serializing M5.Display access across multiple FreeRTOS tasks.
std::mutex& display_mutex();

// Capture the current M5.Display framebuffer as a binary PPM (P6) image.
bool save_screenshot_ppm(const char* path);

// Register a cleanup callback invoked before the harness exits (e.g., to stop tasks/timers).
void register_shutdown_hook(void (*fn)());

// Optional pad injection hook (used by M5_SDL_SCRIPT "pad:..." actions without coupling harness -> shims).
void register_pad_injector(void (*fn)(uint8_t active_high_mask));

}  // namespace m5_harness
