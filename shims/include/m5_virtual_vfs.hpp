#pragma once

#include <cstdio>
#include <sys/stat.h>

namespace m5_harness {
namespace vfs {

using FopenHookFn = FILE* (*)(const char* path, const char* mode);
using StatHookFn = int (*)(const char* path, struct stat* st);

// Register a prefix hook (e.g. "/xip/") for POSIX fopen / stat interception.
void register_fopen_hook(const char* prefix, FopenHookFn fn);
void register_stat_hook(const char* prefix, StatHookFn fn);

}  // namespace vfs
}  // namespace m5_harness
