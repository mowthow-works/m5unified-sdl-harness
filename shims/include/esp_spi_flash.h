#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t spi_flash_mmap_handle_t;
#define SPI_FLASH_MMAP_DATA 0

static inline void spi_flash_munmap(spi_flash_mmap_handle_t handle) {
    (void)handle;
}

#ifdef __cplusplus
}
#endif
