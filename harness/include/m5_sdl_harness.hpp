#pragma once

#include <M5Unified.h>

namespace m5_harness {

// Milliseconds after startup before requesting a clean SDL_QUIT, or 0 if disabled.
// Controlled by the M5_SDL_AUTO_EXIT_MS environment variable.
unsigned long auto_exit_ms();

// Request the SDL main loop to close cleanly.
void request_quit();

}  // namespace m5_harness
