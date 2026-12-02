#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_VFS_FLAG_CONTEXT_PTR 1

typedef struct {
    int flags;
    ssize_t (*write_p)(void* ctx, int fd, const void* data, size_t size);
    int (*open_p)(void* ctx, const char* path, int flags, int mode);
    int (*fstat_p)(void* ctx, int fd, struct stat* st);
    int (*close_p)(void* ctx, int fd);
    ssize_t (*read_p)(void* ctx, int fd, void* dst, size_t size);
    off_t (*lseek_p)(void* ctx, int fd, off_t offset, int whence);
    int (*stat_p)(void* ctx, const char* path, struct stat* st);
} esp_vfs_t;

static inline esp_err_t esp_vfs_register(const char* base_path, const esp_vfs_t* vfs, void* ctx) {
    (void)base_path; (void)vfs; (void)ctx;
    return ESP_OK;
}

static inline esp_err_t esp_vfs_unregister(const char* base_path) {
    (void)base_path;
    return ESP_OK;
}

#ifdef __cplusplus
}
#endif
