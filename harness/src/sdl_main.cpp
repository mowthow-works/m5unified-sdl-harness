#include "m5_sdl_harness.hpp"

#include <M5GFX.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(SDL_h_)

void setup(void);
void loop(void);

namespace m5_harness {
namespace {
constexpr size_t kMaxShutdownHooks = 16;
void (*g_shutdown_hooks[kMaxShutdownHooks])() = {};
size_t g_num_shutdown_hooks = 0;
std::mutex g_hooks_mu;
std::mutex g_display_mu;
void (*g_pad_injector)(uint8_t) = nullptr;

struct ScriptStep {
    uint64_t at_ms = 0;
    std::string cmd;
    std::string arg;
};

uint8_t parse_pad_mask(const std::string& spec) {
    if (spec.empty() || spec == "0" || spec == "NONE" || spec == "none") return 0;
    uint8_t mask = 0;
    std::stringstream ss(spec);
    std::string tok;
    while (std::getline(ss, tok, ',')) {
        if (tok == "UP") mask |= (1u << 0);
        else if (tok == "DOWN") mask |= (1u << 1);
        else if (tok == "LEFT") mask |= (1u << 2);
        else if (tok == "RIGHT") mask |= (1u << 3);
        else if (tok == "A") mask |= (1u << 4);
        else if (tok == "B") mask |= (1u << 5);
        else if (tok == "SELECT") mask |= (1u << 6);
        else if (tok == "START") mask |= (1u << 7);
    }
    return mask;
}

std::vector<ScriptStep> parse_script_env() {
    std::vector<ScriptStep> steps;
    const char* raw = std::getenv("M5_SDL_SCRIPT");
    if (!raw || !*raw) return steps;
    std::stringstream ss(raw);
    std::string item;
    while (std::getline(ss, item, ';')) {
        if (item.empty()) continue;
        const size_t c1 = item.find(':');
        if (c1 == std::string::npos) continue;
        const size_t c2 = item.find(':', c1 + 1);
        ScriptStep st;
        st.at_ms = std::strtoull(item.substr(0, c1).c_str(), nullptr, 10);
        if (c2 == std::string::npos) {
            st.cmd = item.substr(c1 + 1);
        } else {
            st.cmd = item.substr(c1 + 1, c2 - c1 - 1);
            st.arg = item.substr(c2 + 1);
        }
        steps.push_back(std::move(st));
    }
    return steps;
}

}  // namespace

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

bool allow_window_resize() {
    const char* val = std::getenv("M5_SDL_ALLOW_RESIZE");
    return val && std::strcmp(val, "1") == 0;
}

int SDLCALL harness_event_filter(void* userdata, SDL_Event* ev) {
    (void)userdata;
    if (ev && ev->type == SDL_WINDOWEVENT && ev->window.event == SDL_WINDOWEVENT_RESIZED) {
        return 0;
    }
    return 1;
}

void request_quit() {
    SDL_Event ev{};
    ev.type = SDL_QUIT;
    SDL_PushEvent(&ev);
}

std::mutex& display_mutex() {
    return g_display_mu;
}

bool save_screenshot_ppm(const char* path) {
    if (!path || !*path) return false;
    std::lock_guard<std::mutex> lk(g_display_mu);
    const int w = M5.Display.width();
    const int h = M5.Display.height();
    if (w <= 0 || h <= 0) return false;

    std::vector<uint8_t> rgb(static_cast<size_t>(w) * static_cast<size_t>(h) * 3u);
    M5.Display.readRectRGB(0, 0, w, h, rgb.data());

    FILE* fp = std::fopen(path, "wb");
    if (!fp) return false;
    std::fprintf(fp, "P6\n%d %d\n255\n", w, h);
    const size_t written = std::fwrite(rgb.data(), 1, rgb.size(), fp);
    std::fclose(fp);
    return written == rgb.size();
}

void register_shutdown_hook(void (*fn)()) {
    if (!fn) return;
    std::lock_guard<std::mutex> lk(g_hooks_mu);
    for (size_t i = 0; i < g_num_shutdown_hooks; ++i) {
        if (g_shutdown_hooks[i] == fn) return;
    }
    if (g_num_shutdown_hooks < kMaxShutdownHooks) {
        g_shutdown_hooks[g_num_shutdown_hooks++] = fn;
    }
}

void register_pad_injector(void (*fn)(uint8_t active_high_mask)) {
    g_pad_injector = fn;
}

static void run_shutdown_hooks() {
    std::lock_guard<std::mutex> lk(g_hooks_mu);
    for (size_t i = g_num_shutdown_hooks; i > 0; --i) {
        if (g_shutdown_hooks[i - 1]) {
            g_shutdown_hooks[i - 1]();
        }
    }
}

}  // namespace m5_harness

__attribute__((weak))
int user_func(bool* running) {
    const unsigned long exit_after = m5_harness::auto_exit_ms();
    const auto steps = m5_harness::parse_script_env();
    std::atomic<bool> monitor_stop{false};
    std::atomic<bool> in_setup{true};

    std::thread monitor_thread([&]() {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<bool> done(steps.size(), false);
        bool quit_sent = false;
        while (!monitor_stop.load(std::memory_order_relaxed) && *running) {
            const auto elapsed = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0)
                    .count());
            for (size_t i = 0; i < steps.size(); ++i) {
                if (!done[i] && elapsed >= steps[i].at_ms) {
                    done[i] = true;
                    const auto& st = steps[i];
                    if (st.cmd == "shot" && !st.arg.empty()) {
                        const bool ok = m5_harness::save_screenshot_ppm(st.arg.c_str());
                        std::printf("[harness] script shot=%s ok=%d\n", st.arg.c_str(), ok ? 1 : 0);
                        std::fflush(stdout);
                    } else if (st.cmd == "pad") {
                        if (m5_harness::g_pad_injector) {
                            m5_harness::g_pad_injector(m5_harness::parse_pad_mask(st.arg));
                        }
                    } else if (st.cmd == "quit") {
                        if (!quit_sent) {
                            quit_sent = true;
                            m5_harness::request_quit();
                        }
                    }
                }
            }
            if (exit_after > 0 && !quit_sent && elapsed >= exit_after) {
                quit_sent = true;
                m5_harness::request_quit();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        // If SDL_QUIT arrived while setup() has not returned (e.g. an app running its own
        // blocking main loop inside setup()), give it a brief grace window to unwind and
        // otherwise exit cleanly after running registered shutdown hooks.
        if (!monitor_stop.load(std::memory_order_relaxed) && !*running &&
            in_setup.load(std::memory_order_relaxed)) {
            for (int i = 0; i < 20; ++i) {
                if (!in_setup.load(std::memory_order_relaxed) ||
                    monitor_stop.load(std::memory_order_relaxed)) {
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            m5_harness::run_shutdown_hooks();
            std::fflush(nullptr);
            std::_Exit(0);
        }
    });

    if (!m5_harness::allow_window_resize()) {
        SDL_SetEventFilter(m5_harness::harness_event_filter, nullptr);
    }

    setup();
    in_setup.store(false, std::memory_order_relaxed);
    while (*running) {
        loop();
    }

    monitor_stop.store(true, std::memory_order_relaxed);
    if (monitor_thread.joinable()) {
        monitor_thread.join();
    }
    m5_harness::run_shutdown_hooks();
    return 0;
}

int main(int, char**) {
    return lgfx::Panel_sdl::main(user_func, 128);
}

#endif  // defined(SDL_h_)
