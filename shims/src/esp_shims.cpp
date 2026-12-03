#include "Arduino.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "rom/ets_sys.h"
#include "m5_sdl_harness.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

EspClass ESP;
HardwareSerial Serial;

namespace {

const auto g_boot_time = std::chrono::steady_clock::now();

uint64_t elapsed_us() {
    const auto now = std::chrono::steady_clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now - g_boot_time).count());
}

std::mutex g_timers_mu;
std::vector<esp_timer*> g_all_timers;
bool g_timers_hook_registered = false;

}  // namespace

struct esp_timer {
    esp_timer_cb_t callback = nullptr;
    void* arg = nullptr;
    std::mutex mu;
    std::condition_variable cv;
    bool running = false;
    bool periodic = false;
    bool destroy = false;
    uint64_t interval_us = 0;
    std::thread worker;
};

static void stop_all_esp_timers() {
    std::vector<esp_timer*> copy;
    {
        std::lock_guard<std::mutex> lk(g_timers_mu);
        copy = g_all_timers;
    }
    for (esp_timer* t : copy) {
        if (!t) continue;
        {
            std::lock_guard<std::mutex> tlk(t->mu);
            t->running = false;
            t->destroy = true;
        }
        t->cv.notify_all();
        if (t->worker.joinable()) {
            t->worker.join();
        }
    }
}

extern "C" {

void* heap_caps_malloc(size_t size, uint32_t caps) {
    (void)caps;
    return std::malloc(size > 0 ? size : 1);
}

void* heap_caps_calloc(size_t n, size_t size, uint32_t caps) {
    (void)caps;
    return std::calloc(n > 0 ? n : 1, size > 0 ? size : 1);
}

void* heap_caps_realloc(void* ptr, size_t size, uint32_t caps) {
    (void)caps;
    return std::realloc(ptr, size > 0 ? size : 1);
}

void heap_caps_free(void* ptr) {
    std::free(ptr);
}

size_t heap_caps_get_free_size(uint32_t caps) {
    if (caps & MALLOC_CAP_SPIRAM) {
        return 6u * 1024u * 1024u;
    }
    return 256u * 1024u;
}

void* ps_malloc(size_t size) {
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void* ps_calloc(size_t n, size_t size) {
    return heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void* ps_realloc(void* ptr, size_t size) {
    return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

int64_t esp_timer_get_time(void) {
    return static_cast<int64_t>(elapsed_us());
}

static void timer_thread_loop(esp_timer* t) {
    std::unique_lock<std::mutex> lk(t->mu);
    while (!t->destroy) {
        if (!t->running) {
            t->cv.wait(lk, [&] { return t->running || t->destroy; });
            continue;
        }
        const uint64_t interval = t->interval_us;
        const bool periodic = t->periodic;
        auto next_wake = std::chrono::steady_clock::now() + std::chrono::microseconds(interval);
        while (t->running && !t->destroy) {
            if (t->cv.wait_until(lk, next_wake, [&] { return !t->running || t->destroy; })) {
                break;
            }
            if (!periodic) {
                t->running = false;
            }
            esp_timer_cb_t cb = t->callback;
            void* arg = t->arg;
            lk.unlock();
            if (cb) cb(arg);
            lk.lock();
            if (!periodic) break;
            next_wake += std::chrono::microseconds(interval);
            const auto now = std::chrono::steady_clock::now();
            if (next_wake + std::chrono::microseconds(interval) < now) {
                next_wake = now + std::chrono::microseconds(interval);
            }
        }
    }
}

esp_err_t esp_timer_create(const esp_timer_create_args_t* create_args, esp_timer_handle_t* out_handle) {
    if (!create_args || !create_args->callback || !out_handle) {
        return ESP_ERR_INVALID_ARG;
    }
    auto* t = new esp_timer();
    t->callback = create_args->callback;
    t->arg = create_args->arg;
    {
        std::lock_guard<std::mutex> lk(g_timers_mu);
        if (!g_timers_hook_registered) {
            m5_harness::register_shutdown_hook(stop_all_esp_timers);
            g_timers_hook_registered = true;
        }
        g_all_timers.push_back(t);
    }
    t->worker = std::thread(timer_thread_loop, t);
    *out_handle = t;
    return ESP_OK;
}

esp_err_t esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period_us) {
    if (!timer || period_us == 0) return ESP_ERR_INVALID_ARG;
    {
        std::lock_guard<std::mutex> lk(timer->mu);
        timer->interval_us = period_us;
        timer->periodic = true;
        timer->running = true;
    }
    timer->cv.notify_all();
    return ESP_OK;
}

esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t timeout_us) {
    if (!timer) return ESP_ERR_INVALID_ARG;
    {
        std::lock_guard<std::mutex> lk(timer->mu);
        timer->interval_us = timeout_us > 0 ? timeout_us : 1;
        timer->periodic = false;
        timer->running = true;
    }
    timer->cv.notify_all();
    return ESP_OK;
}

esp_err_t esp_timer_stop(esp_timer_handle_t timer) {
    if (!timer) return ESP_ERR_INVALID_ARG;
    {
        std::lock_guard<std::mutex> lk(timer->mu);
        timer->running = false;
    }
    timer->cv.notify_all();
    return ESP_OK;
}

esp_err_t esp_timer_delete(esp_timer_handle_t timer) {
    if (!timer) return ESP_ERR_INVALID_ARG;
    {
        std::lock_guard<std::mutex> lk(timer->mu);
        timer->running = false;
        timer->destroy = true;
    }
    timer->cv.notify_all();
    if (timer->worker.joinable()) {
        timer->worker.join();
    }
    {
        std::lock_guard<std::mutex> lk(g_timers_mu);
        for (auto it = g_all_timers.begin(); it != g_all_timers.end(); ++it) {
            if (*it == timer) {
                g_all_timers.erase(it);
                break;
            }
        }
    }
    delete timer;
    return ESP_OK;
}

void ets_delay_us(uint32_t us) {
    if (us >= 2000) {
        std::this_thread::sleep_for(std::chrono::microseconds(us - 1000));
    }
    const uint64_t target = elapsed_us() + us;
    while (elapsed_us() < target) {
        std::this_thread::yield();
    }
}

uint32_t millis(void) {
    return static_cast<uint32_t>(elapsed_us() / 1000ULL);
}

uint32_t micros(void) {
    return static_cast<uint32_t>(elapsed_us());
}

void delay(uint32_t ms) {
    if (ms > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

void delayMicroseconds(uint32_t us) {
    ets_delay_us(us);
}

int log_printf(const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int n = std::vprintf(format, args);
    va_end(args);
    std::fflush(stdout);
    return n;
}

void disableCore0WDT(void) {}
void disableCore1WDT(void) {}

void esp_restart(void) {
    std::printf("[shim] esp_restart() requested -> closing harness cleanly\n");
    std::fflush(stdout);
    m5_harness::request_quit();
}

}  // extern "C"
