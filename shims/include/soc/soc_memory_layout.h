#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// On the native host, heap_caps_malloc(MALLOC_CAP_SPIRAM) allocates from host RAM.
// Returning true for non-null pointers lets firmware PSRAM diagnostics treat host buffers uniformly.
static inline bool esp_ptr_external_ram(const void* ptr) {
    return ptr != NULL;
}

#ifdef __cplusplus
}
#endif
