#pragma once

#include "esp_partition.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline const esp_partition_t* esp_ota_get_running_partition(void) {
    return nullptr;
}

static inline esp_err_t esp_ota_set_boot_partition(const esp_partition_t* partition) {
    (void)partition;
    return ESP_ERR_NOT_SUPPORTED;
}

#ifdef __cplusplus
}
#endif
