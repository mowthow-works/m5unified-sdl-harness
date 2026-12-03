#pragma once

#include "FS.h"

namespace fs {

class LittleFSFS : public FS {
public:
    LittleFSFS();
    bool begin(bool formatOnFail = false, const char* basePath = "/littlefs",
               uint8_t maxOpenFiles = 10, const char* partitionLabel = nullptr);
    void end();

private:
    bool mounted_ = false;
};

}  // namespace fs

extern fs::LittleFSFS LittleFS;
