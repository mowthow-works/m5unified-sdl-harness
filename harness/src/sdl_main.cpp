#include "m5_sdl_harness.hpp"

#include <M5GFX.h>
#include <cstdlib>

#if defined(SDL_h_)

void setup(void);
void loop(void);

namespace m5_harness {

unsigned long auto_exit_ms() {
    static const unsigned long cached = []() -> unsigned long {
        const char* val = std::getenv("M5_SDL_AUTO_EXIT_MS");
        if (!val || !*val) return 0;
        char* end = nullptr;
        unsigned long parsed = std::strtoul(val, &end, 10);
        return (end != val && *end == '\0') ? parsed : 0;
    }();
    return cached;
}

void request_quit() {
    SDL_Event ev{};
    ev.type = SDL_QUIT;
    SDL_PushEvent(&ev);
}

}  // namespace m5_harness

__attribute__((weak))
int user_func(bool* running) {
    setup();
    const Uint32 start_ms = SDL_GetTicks();
    const unsigned long exit_after = m5_harness::auto_exit_ms();
    bool quit_sent = false;

    while (*running) {
        loop();
        if (exit_after > 0 && !quit_sent && (SDL_GetTicks() - start_ms) >= exit_after) {
            quit_sent = true;
            m5_harness::request_quit();
        }
    }
    return 0;
}

int main(int, char**) {
    return lgfx::Panel_sdl::main(user_func, 128);
}

#endif  // defined(SDL_h_)
