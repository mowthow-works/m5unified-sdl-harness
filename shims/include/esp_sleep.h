#pragma once

#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

static inline esp_err_t esp_sleep_enable_timer_wakeup(uint64_t time_in_us) {
    (void)time_in_us;
    return ESP_OK;
}

static inline void esp_deep_sleep_start(void) {
    // No-op stub on native host.
}

#ifdef __cplusplus
}
#endif
