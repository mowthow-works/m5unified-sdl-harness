#pragma once

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <string>

#ifndef FILE_READ
#define FILE_READ "r"
#endif
#ifndef FILE_WRITE
#define FILE_WRITE "w"
#endif
#ifndef FILE_APPEND
#define FILE_APPEND "a"
#endif

enum SeekMode {
    SeekSet = 0,
    SeekCur = 1,
    SeekEnd = 2,
};

namespace fs {

class FileImpl;

class File {
public:
    File() = default;
    explicit File(std::shared_ptr<FileImpl> impl);

    operator bool() const;
    size_t read(uint8_t* buf, size_t size);
    int read();
    size_t write(const uint8_t* buf, size_t size);
    size_t write(uint8_t b);
    int available();
    bool seek(uint32_t pos, SeekMode mode = SeekSet);
    size_t position() const;
    size_t size() const;
    const char* name() const;
    const char* path() const;
    bool isDirectory() const;
    File openNextFile(const char* mode = FILE_READ);
    void rewindDirectory();
    void flush();
    void close();

private:
    std::shared_ptr<FileImpl> impl_;
};

class FS {
public:
    explicit FS(std::string root_dir);

    void setRoot(const std::string& root_dir);
    const std::string& root() const { return root_dir_; }

    bool exists(const char* path) const;
    bool mkdir(const char* path) const;
    bool rmdir(const char* path) const;
    bool remove(const char* path) const;
    bool rename(const char* pathFrom, const char* pathTo) const;
    File open(const char* path, const char* mode = FILE_READ, bool create = false) const;

    uint64_t totalBytes() const;
    uint64_t usedBytes() const;

private:
    std::string root_dir_;
};

}  // namespace fs

using fs::File;
using fs::FS;
