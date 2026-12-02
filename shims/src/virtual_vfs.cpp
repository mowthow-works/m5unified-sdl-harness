#include "m5_virtual_vfs.hpp"

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace m5_harness {
namespace vfs {

namespace {

std::mutex& vfs_mu() {
    static std::mutex mu;
    return mu;
}

std::vector<std::pair<std::string, FopenHookFn>>& fopen_hooks() {
    static std::vector<std::pair<std::string, FopenHookFn>> hooks;
    return hooks;
}

std::vector<std::pair<std::string, StatHookFn>>& stat_hooks() {
    static std::vector<std::pair<std::string, StatHookFn>> hooks;
    return hooks;
}

std::string env_or_default(const char* name, const char* fallback) {
    const char* val = std::getenv(name);
    return (val && *val) ? std::string(val) : std::string(fallback);
}

bool match_mount(const char* path, const char* mount, const std::string& target_root, std::string& out) {
    if (!path) return false;
    const size_t mlen = std::strlen(mount);
    if (std::strncmp(path, mount, mlen) != 0) return false;
    if (path[mlen] == '\0') {
        out = target_root;
        return true;
    }
    if (path[mlen] == '/') {
        out = target_root + std::string(path + mlen);
        return true;
    }
    return false;
}

bool translate_mount_path(const char* path, std::string& out) {
    if (!path) return false;
    if (match_mount(path, "/sd", env_or_default("M5_SDL_SD_ROOT", "./sdcard"), out)) return true;
    if (match_mount(path, "/flash", env_or_default("M5_SDL_FLASH_ROOT", "./flash"), out)) return true;
    if (match_mount(path, "/littlefs", env_or_default("M5_SDL_FLASH_ROOT", "./flash"), out)) return true;
    return false;
}

}  // namespace

void register_fopen_hook(const char* prefix, FopenHookFn fn) {
    if (!prefix || !*prefix || !fn) return;
    std::lock_guard<std::mutex> lk(vfs_mu());
    fopen_hooks().emplace_back(prefix, fn);
}

void register_stat_hook(const char* prefix, StatHookFn fn) {
    if (!prefix || !*prefix || !fn) return;
    std::lock_guard<std::mutex> lk(vfs_mu());
    stat_hooks().emplace_back(prefix, fn);
}

static FopenHookFn find_fopen_hook(const char* path) {
    if (!path) return nullptr;
    std::lock_guard<std::mutex> lk(vfs_mu());
    for (const auto& kv : fopen_hooks()) {
        if (std::strncmp(path, kv.first.c_str(), kv.first.size()) == 0) {
            return kv.second;
        }
    }
    return nullptr;
}

static StatHookFn find_stat_hook(const char* path) {
    if (!path) return nullptr;
    std::lock_guard<std::mutex> lk(vfs_mu());
    for (const auto& kv : stat_hooks()) {
        if (std::strncmp(path, kv.first.c_str(), kv.first.size()) == 0) {
            return kv.second;
        }
    }
    return nullptr;
}

}  // namespace vfs
}  // namespace m5_harness

extern "C" {

FILE* __real_fopen(const char* path, const char* mode);
int __real_mkdir(const char* path, mode_t mode);
int __real_stat(const char* path, struct stat* st);

FILE* __wrap_fopen(const char* path, const char* mode) {
    if (auto fn = m5_harness::vfs::find_fopen_hook(path)) {
        return fn(path, mode);
    }
    std::string mapped;
    if (m5_harness::vfs::translate_mount_path(path, mapped)) {
        return __real_fopen(mapped.c_str(), mode);
    }
    return __real_fopen(path, mode);
}

int __wrap_mkdir(const char* path, mode_t mode) {
    std::string mapped;
    if (m5_harness::vfs::translate_mount_path(path, mapped)) {
        return __real_mkdir(mapped.c_str(), mode);
    }
    return __real_mkdir(path, mode);
}

int __wrap_stat(const char* path, struct stat* st) {
    if (auto fn = m5_harness::vfs::find_stat_hook(path)) {
        return fn(path, st);
    }
    std::string mapped;
    if (m5_harness::vfs::translate_mount_path(path, mapped)) {
        return __real_stat(mapped.c_str(), st);
    }
    return __real_stat(path, st);
}

}  // extern "C"
