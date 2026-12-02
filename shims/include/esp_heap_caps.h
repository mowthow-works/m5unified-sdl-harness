#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MALLOC_CAP_EXEC         (1U << 0)
#define MALLOC_CAP_32BIT        (1U << 1)
#define MALLOC_CAP_8BIT         (1U << 2)
#define MALLOC_CAP_DMA          (1U << 3)
#define MALLOC_CAP_PID2         (1U << 4)
#define MALLOC_CAP_PID3         (1U << 5)
#define MALLOC_CAP_PID4         (1U << 6)
#define MALLOC_CAP_PID5         (1U << 7)
#define MALLOC_CAP_PID6         (1U << 8)
#define MALLOC_CAP_PID7         (1U << 9)
#define MALLOC_CAP_SPIRAM       (1U << 10)
#define MALLOC_CAP_INTERNAL     (1U << 11)
#define MALLOC_CAP_DEFAULT      (1U << 12)
#define MALLOC_CAP_IRAM_8BIT    (1U << 13)
#define MALLOC_CAP_RETENTION    (1U << 14)

void* heap_caps_malloc(size_t size, uint32_t caps);
void* heap_caps_calloc(size_t n, size_t size, uint32_t caps);
void* heap_caps_realloc(void* ptr, size_t size, uint32_t caps);
void  heap_caps_free(void* ptr);
size_t heap_caps_get_free_size(uint32_t caps);

void* ps_malloc(size_t size);
void* ps_calloc(size_t n, size_t size);
void* ps_realloc(void* ptr, size_t size);

#ifdef __cplusplus
}
#endif
