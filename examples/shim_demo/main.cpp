#include "m5_sdl_harness.hpp"
#include "m5_virtual_i2c.hpp"

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <esp32-hal-rmt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <soc/soc_memory_layout.h>
#include <WiFi.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using Faces = m5_harness::i2c::FacesGamepad3;

struct TestSummary {
    bool psram_ok = false;
    bool i2c_ok = false;
    bool timer_ok = false;
    bool rtos_ok = false;
    bool sd_ok = false;
    bool lfs_ok = false;
    bool prefs_ok = false;
    bool stubs_ok = false;

    bool all_ok() const {
        return psram_ok && i2c_ok && timer_ok && rtos_ok && sd_ok && lfs_ok && prefs_ok && stubs_ok;
    }
};

TestSummary g_summary;
bool g_self_test_mode = false;
bool g_shot_saved = false;

std::atomic<int> g_timer_ticks{0};
void timer_cb(void* arg) {
    (void)arg;
    g_timer_ticks.fetch_add(1, std::memory_order_relaxed);
}

struct QueueMsg {
    uint32_t value;
};
QueueHandle_t g_test_queue = nullptr;
std::atomic<uint32_t> g_rtos_sum{0};
std::atomic<bool> g_rtos_done{false};

void rtos_worker(void* arg) {
    (void)arg;
    uint32_t sum = 0;
    for (int i = 0; i < 4; ++i) {
        QueueMsg msg{};
        if (xQueueReceive(g_test_queue, &msg, pdMS_TO_TICKS(500)) == pdTRUE) {
            sum += msg.value;
        }
    }
    g_rtos_sum.store(sum, std::memory_order_release);
    g_rtos_done.store(true, std::memory_order_release);
    vTaskDelay(pdMS_TO_TICKS(5));
}

void run_all_shim_checks() {
    // 1. heap_caps (MALLOC_CAP_SPIRAM -> host heap)
    constexpr size_t kPsramBytes = 2u * 1024u * 1024u;
    void* psram_buf = heap_caps_malloc(kPsramBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    g_summary.psram_ok = (psram_buf != nullptr) && esp_ptr_external_ram(psram_buf) &&
                         (ESP.getPsramSize() >= kPsramBytes);
    if (psram_buf) {
        std::memset(psram_buf, 0xA5, 4096);
        heap_caps_free(psram_buf);
    }

    // 2. Virtual I2C + Faces Gamepad3 (0x08)
    auto& pad = m5_harness::i2c::default_faces_gamepad();
    pad.set_keyboard_enabled(false);
    uint8_t model = 0;
    const bool id_ok = M5.In_I2C.readRegister(0x08, Faces::kRegModelId, &model, 1, 100000) &&
                       (model == Faces::kModelIdGamepad3);
    pad.set_injected_mask(Faces::BTN_A | Faces::BTN_START);
    uint8_t raw = 0xFF;
    const bool key_ok = M5.In_I2C.readRegister(0x08, Faces::kRegKey, &raw, 1, 100000) &&
                        (static_cast<uint8_t>(~raw) == (Faces::BTN_A | Faces::BTN_START));
    pad.set_injected_mask(0);
    pad.set_keyboard_enabled(true);
    g_summary.i2c_ok = id_ok && key_ok;

    // 3. esp_timer
    esp_timer_handle_t tm = nullptr;
    const esp_timer_create_args_t targs{timer_cb, nullptr, ESP_TIMER_TASK, "demo_tm", false};
    if (esp_timer_create(&targs, &tm) == ESP_OK && esp_timer_start_periodic(tm, 5000) == ESP_OK) {
        delay(50);
        esp_timer_stop(tm);
        esp_timer_delete(tm);
    }
    g_summary.timer_ok = (g_timer_ticks.load() >= 3);

    // 4. FreeRTOS Queue & Task
    g_test_queue = xQueueCreate(4, sizeof(QueueMsg));
    TaskHandle_t th = nullptr;
    if (g_test_queue &&
        xTaskCreatePinnedToCore(rtos_worker, "rtos_worker", 4096, nullptr, 3, &th, 0) == pdPASS) {
        for (uint32_t i = 1; i <= 4; ++i) {
            QueueMsg m{i * 10};
            xQueueSend(g_test_queue, &m, pdMS_TO_TICKS(200));
        }
        const uint32_t t0 = millis();
        while (!g_rtos_done.load(std::memory_order_acquire) && (millis() - t0 < 1000)) {
            delay(5);
        }
        g_summary.rtos_ok = g_rtos_done.load() && (g_rtos_sum.load() == 100);
        vTaskDelete(th);
        vQueueDelete(g_test_queue);
        g_test_queue = nullptr;
    }

    // 5. SD virtual filesystem
    if (SD.begin(4, SPI, 20000000, "/sd")) {
        SD.mkdir("/roms");
        File wf = SD.open("/roms/demo.nes", FILE_WRITE);
        static constexpr uint8_t payload[8] = {'N', 'E', 'S', 0x1a, 'D', 'E', 'M', 'O'};
        if (wf) {
            wf.write(payload, sizeof(payload));
            wf.close();
        }
        File rf = SD.open("/roms/demo.nes", FILE_READ);
        uint8_t rbuf[8]{};
        bool read_ok = false;
        if (rf) {
            read_ok = (rf.size() == sizeof(payload)) &&
                      (rf.read(rbuf, sizeof(payload)) == sizeof(payload)) &&
                      (std::memcmp(rbuf, payload, sizeof(payload)) == 0);
            rf.close();
        }
        bool dir_ok = false;
        File dir = SD.open("/roms");
        if (dir && dir.isDirectory()) {
            File ent = dir.openNextFile();
            while (ent) {
                if (std::strstr(ent.name(), "demo.nes") != nullptr) dir_ok = true;
                ent.close();
                ent = dir.openNextFile();
            }
            dir.close();
        }
        g_summary.sd_ok = read_ok && dir_ok;
    }

    // 6. LittleFS virtual filesystem
    if (LittleFS.begin(true, "/states", 5, "states")) {
        File lf = LittleFS.open("/slot0.sav", FILE_WRITE);
        if (lf) {
            const uint8_t d[4] = {1, 2, 3, 4};
            lf.write(d, 4);
            lf.close();
        }
        File lrf = LittleFS.open("/slot0.sav", FILE_READ);
        uint8_t lbuf[4]{};
        if (lrf) {
            g_summary.lfs_ok = (lrf.read(lbuf, 4) == 4) && (lbuf[0] == 1 && lbuf[3] == 4);
            lrf.close();
        }
    }

    // 7. Preferences persistence
    {
        Preferences p;
        if (p.begin("shim_demo", false)) {
            p.putBool("ok", true);
            p.putInt("vol", 77);
            p.putString("tag", "CoreS3SE");
            p.end();
        }
        Preferences p2;
        if (p2.begin("shim_demo", true)) {
            g_summary.prefs_ok = p2.getBool("ok", false) && (p2.getInt("vol", 0) == 77) &&
                                 (p2.getString("tag", "") == "CoreS3SE");
            p2.end();
        }
    }

    // 8. RMT / OTA / Sleep / WiFi stubs compile & link cleanly
    rmt_obj_t* rmt = rmtInit(5, RMT_TX_MODE, RMT_MEM_256);
    rmtSetTick(rmt, 100.0f);
    g_summary.stubs_ok = (rmt != nullptr) && (esp_ota_get_running_partition() == nullptr) &&
                         (esp_sleep_enable_timer_wakeup(1000) == ESP_OK) && (WiFi.status() == WL_DISCONNECTED);

    std::printf(
        "shim_demo: psram=%d i2c=%d timer=%d(%d) rtos=%d sd=%d lfs=%d prefs=%d stubs=%d\n",
        g_summary.psram_ok, g_summary.i2c_ok, g_summary.timer_ok, g_timer_ticks.load(),
        g_summary.rtos_ok, g_summary.sd_ok, g_summary.lfs_ok, g_summary.prefs_ok, g_summary.stubs_ok);
    std::fflush(stdout);
}

void draw_badge(int x, int y, const char* label, bool ok) {
    const uint16_t bg = ok ? TFT_DARKGREEN : TFT_MAROON;
    M5.Display.fillRoundRect(x, y, 144, 22, 4, bg);
    M5.Display.setTextColor(TFT_WHITE, bg);
    M5.Display.setCursor(x + 6, y + 7);
    M5.Display.printf("%-11s %s", label, ok ? "PASS" : "FAIL");
}

void draw_pad_btn(int x, int y, int w, int h, const char* name, bool down) {
    const uint16_t bg = down ? TFT_ORANGE : TFT_DARKGREY;
    const uint16_t fg = down ? TFT_BLACK : TFT_WHITE;
    M5.Display.fillRoundRect(x, y, w, h, 4, bg);
    M5.Display.setTextColor(fg, bg);
    M5.Display.setCursor(x + 4, y + (h - 8) / 2);
    M5.Display.print(name);
}

}  // namespace

void setup(void) {
    auto cfg = M5.config();
    M5.begin(cfg);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Speaker.setVolume(96);
    M5.Speaker.tone(1046, 80);

    const char* self_test_env = std::getenv("M5_SDL_DEMO_SELF_TEST");
    g_self_test_mode = (self_test_env && std::strcmp(self_test_env, "1") == 0);

    run_all_shim_checks();

    M5.Display.fillRect(0, 0, 320, 26, TFT_NAVY);
    M5.Display.setTextColor(TFT_WHITE, TFT_NAVY);
    M5.Display.setCursor(8, 9);
    M5.Display.print("Phase 2 Shim & Virtual I2C Demo");

    draw_badge(10, 34, "PSRAM/Heap", g_summary.psram_ok);
    draw_badge(166, 34, "I2C/Faces", g_summary.i2c_ok);
    draw_badge(10, 60, "esp_timer", g_summary.timer_ok);
    draw_badge(166, 60, "FreeRTOS", g_summary.rtos_ok);
    draw_badge(10, 86, "SD Card", g_summary.sd_ok);
    draw_badge(166, 86, "LittleFS", g_summary.lfs_ok);
    draw_badge(10, 112, "Prefs", g_summary.prefs_ok);
    draw_badge(166, 112, "Stubs", g_summary.stubs_ok);

    M5.Display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    M5.Display.setCursor(10, 144);
    M5.Display.print("Faces Gamepad3 (I2C 0x08): WASD/Arrows, Z=A, X=B, Tab=SEL, Enter=STA");

    if (g_self_test_mode && !g_summary.all_ok()) {
        std::fprintf(stderr, "shim_demo: SELF TEST FAILED\n");
        std::exit(1);
    }
}

void loop(void) {
    M5.delay(16);
    M5.update();

    uint8_t raw = 0xFF;
    M5.In_I2C.readRegister(0x08, Faces::kRegKey, &raw, 1, 100000);
    const uint8_t mask = static_cast<uint8_t>(~raw);

    draw_pad_btn(42, 164, 28, 20, "UP", (mask & Faces::BTN_UP) != 0);
    draw_pad_btn(42, 208, 28, 20, "DN", (mask & Faces::BTN_DOWN) != 0);
    draw_pad_btn(10, 186, 28, 20, "LT", (mask & Faces::BTN_LEFT) != 0);
    draw_pad_btn(74, 186, 28, 20, "RT", (mask & Faces::BTN_RIGHT) != 0);

    draw_pad_btn(116, 198, 42, 22, "SEL", (mask & Faces::BTN_SELECT) != 0);
    draw_pad_btn(164, 198, 42, 22, "STA", (mask & Faces::BTN_START) != 0);

    draw_pad_btn(224, 182, 36, 30, "B", (mask & Faces::BTN_B) != 0);
    draw_pad_btn(268, 174, 36, 30, "A", (mask & Faces::BTN_A) != 0);

    if (!g_shot_saved) {
        const char* shot_path = std::getenv("M5_SDL_SCREENSHOT_OUT");
        if (shot_path && *shot_path) {
            if (!m5_harness::save_screenshot_ppm(shot_path)) {
                std::fprintf(stderr, "shim_demo: failed to save screenshot to %s\n", shot_path);
                std::exit(2);
            }
            std::printf("shim_demo: saved screenshot to %s\n", shot_path);
            std::fflush(stdout);
        }
        g_shot_saved = true;
        if (g_self_test_mode) {
            m5_harness::request_quit();
        }
    }
}
