#include "m5_sdl_harness.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kSrcW = 272;
constexpr int kSrcH = 240;

template <typename T, size_t Capacity>
class OverwriteQueue {
public:
    bool send_overwrite(T item) {
        std::lock_guard<std::mutex> lk(mu_);
        bool dropped = false;
        if (count_ == Capacity) {
            head_ = (head_ + 1) % Capacity;
            --count_;
            dropped = true;
        }
        buf_[(head_ + count_) % Capacity] = item;
        ++count_;
        cv_.notify_one();
        return dropped;
    }

    bool receive(T& out, std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lk(mu_);
        if (!cv_.wait_for(lk, timeout, [&] { return count_ > 0 || closed_; })) {
            return false;
        }
        if (count_ == 0) {
            return false;
        }
        out = buf_[head_];
        head_ = (head_ + 1) % Capacity;
        --count_;
        return true;
    }

    void close() {
        std::lock_guard<std::mutex> lk(mu_);
        closed_ = true;
        cv_.notify_all();
    }

private:
    std::mutex mu_;
    std::condition_variable cv_;
    T buf_[Capacity]{};
    size_t head_ = 0;
    size_t count_ = 0;
    bool closed_ = false;
};

struct FramePacket {
    const uint16_t* pixels = nullptr;
    uint32_t seq = 0;
};

enum class SpikeMode {
    MainThreadDraw,
    WorkerThreadDraw,
    WorkerConcurrentLocked,
    WorkerConcurrentUnlocked,
};

SpikeMode parse_mode() {
    const char* s = std::getenv("SPIKE_MODE");
    if (!s || std::strcmp(s, "main") == 0) return SpikeMode::MainThreadDraw;
    if (std::strcmp(s, "worker") == 0) return SpikeMode::WorkerThreadDraw;
    if (std::strcmp(s, "worker_locked") == 0) return SpikeMode::WorkerConcurrentLocked;
    if (std::strcmp(s, "worker_unlocked") == 0) return SpikeMode::WorkerConcurrentUnlocked;
    return SpikeMode::MainThreadDraw;
}

const char* mode_name(SpikeMode m) {
    switch (m) {
        case SpikeMode::MainThreadDraw: return "main";
        case SpikeMode::WorkerThreadDraw: return "worker";
        case SpikeMode::WorkerConcurrentLocked: return "worker_locked";
        case SpikeMode::WorkerConcurrentUnlocked: return "worker_unlocked";
    }
    return "unknown";
}

uint32_t parse_target_frames() {
    const char* s = std::getenv("SPIKE_FRAMES");
    if (!s || !*s) return 120;
    unsigned long v = std::strtoul(s, nullptr, 10);
    return v > 0 ? static_cast<uint32_t>(v) : 120;
}

// Double-buffered RGB565 frame storage (matching NesEmu ping-pong model).
std::vector<uint16_t> g_fb[2];
OverwriteQueue<FramePacket, 2> g_vid_queue;
std::mutex g_display_mu;

std::atomic<bool> g_stop{false};
std::atomic<uint32_t> g_produced{0};
std::atomic<uint32_t> g_drawn{0};
std::atomic<uint32_t> g_dropped{0};

SpikeMode g_mode = SpikeMode::MainThreadDraw;
uint32_t g_target_frames = 120;
std::thread g_producer_thread;
std::thread g_worker_thread;
std::chrono::steady_clock::time_point g_t0;
bool g_reported = false;

void draw_frame_to_display(const uint16_t* pixels, bool use_mutex) {
    std::unique_lock<std::mutex> lk(g_display_mu, std::defer_lock);
    if (use_mutex) lk.lock();

    const int x0 = (M5.Display.width() - kSrcW) / 2;
    M5.Display.startWrite();
    for (int y = 0; y < kSrcH; ++y) {
        M5.Display.setWindow(x0, y, x0 + kSrcW - 1, y);
        M5.Display.pushPixelsDMA(pixels + y * kSrcW, kSrcW);
    }
    M5.Display.waitDMA();
    M5.Display.endWrite();
}

void draw_hud_overlay(uint32_t frame_num, bool use_mutex) {
    std::unique_lock<std::mutex> lk(g_display_mu, std::defer_lock);
    if (use_mutex) lk.lock();

    M5.Display.fillRect(0, 0, 24, 240, TFT_DARKGREY);
    M5.Display.fillRect(296, 0, 24, 240, TFT_DARKGREY);
    M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Display.setCursor(4, 4);
    M5.Display.printf("%03lu", static_cast<unsigned long>(frame_num % 1000));
}

void producer_func() {
    int buf_idx = 0;
    for (uint32_t seq = 1; !g_stop.load(std::memory_order_relaxed); ++seq) {
        uint16_t* dst = g_fb[buf_idx].data();
        for (int y = 0; y < kSrcH; ++y) {
            for (int x = 0; x < kSrcW; ++x) {
                const bool checker = (((x + static_cast<int>(seq) * 3) >> 4) ^
                                      ((y + static_cast<int>(seq) * 2) >> 4)) &
                                     1;
                const uint16_t c = checker
                                       ? static_cast<uint16_t>(((x & 0x1F) << 11) | ((y & 0x3F) << 5) | 0x10)
                                       : static_cast<uint16_t>((0x10 << 11) | (((y + seq) & 0x3F) << 5) | (x & 0x1F));
                dst[y * kSrcW + x] = c;
            }
        }
        if (g_vid_queue.send_overwrite(FramePacket{dst, seq})) {
            g_dropped.fetch_add(1, std::memory_order_relaxed);
        }
        g_produced.fetch_add(1, std::memory_order_relaxed);
        buf_idx ^= 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}

void display_worker_func(bool use_mutex) {
    FramePacket pkt;
    while (!g_stop.load(std::memory_order_relaxed)) {
        if (g_vid_queue.receive(pkt, std::chrono::milliseconds(20))) {
            draw_frame_to_display(pkt.pixels, use_mutex);
            g_drawn.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void finish_spike() {
    if (g_reported) return;
    g_reported = true;

    g_stop.store(true, std::memory_order_relaxed);
    g_vid_queue.close();
    if (g_producer_thread.joinable()) g_producer_thread.join();
    if (g_worker_thread.joinable()) g_worker_thread.join();

    const auto dt_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - g_t0)
                           .count();
    const uint32_t drawn = g_drawn.load();
    const double fps = dt_ms > 0 ? (drawn * 1000.0 / static_cast<double>(dt_ms)) : 0.0;
    std::printf("thread_spike: mode=%s drawn=%u produced=%u dropped=%u elapsed_ms=%lld fps=%.1f\n",
                mode_name(g_mode),
                drawn,
                g_produced.load(),
                g_dropped.load(),
                static_cast<long long>(dt_ms),
                fps);
    std::fflush(stdout);
    m5_harness::request_quit();
}

}  // namespace

void setup(void) {
    auto cfg = M5.config();
    M5.begin(cfg);
    M5.Display.fillScreen(TFT_BLACK);

    g_fb[0].assign(kSrcW * kSrcH, 0);
    g_fb[1].assign(kSrcW * kSrcH, 0);
    g_mode = parse_mode();
    g_target_frames = parse_target_frames();
    g_t0 = std::chrono::steady_clock::now();

    g_producer_thread = std::thread(producer_func);
    if (g_mode == SpikeMode::WorkerThreadDraw) {
        g_worker_thread = std::thread(display_worker_func, false);
    } else if (g_mode == SpikeMode::WorkerConcurrentLocked) {
        g_worker_thread = std::thread(display_worker_func, true);
    } else if (g_mode == SpikeMode::WorkerConcurrentUnlocked) {
        g_worker_thread = std::thread(display_worker_func, false);
    }
}

void loop(void) {
    M5.update();

    if (g_mode == SpikeMode::MainThreadDraw) {
        FramePacket pkt;
        if (g_vid_queue.receive(pkt, std::chrono::milliseconds(16))) {
            draw_frame_to_display(pkt.pixels, false);
            draw_hud_overlay(pkt.seq, false);
            g_drawn.fetch_add(1, std::memory_order_relaxed);
        }
    } else if (g_mode == SpikeMode::WorkerConcurrentLocked) {
        M5.delay(16);
        draw_hud_overlay(g_drawn.load(), true);
    } else if (g_mode == SpikeMode::WorkerConcurrentUnlocked) {
        M5.delay(16);
        draw_hud_overlay(g_drawn.load(), false);
    } else {
        M5.delay(8);
    }

    if (g_drawn.load(std::memory_order_relaxed) >= g_target_frames) {
        finish_spike();
    }
}
