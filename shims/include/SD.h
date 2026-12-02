#pragma once

#include "FS.h"
#include "SPI.h"

namespace fs {

class SDFS : public FS {
public:
    SDFS();
    bool begin(uint8_t ssPin = 0, SPIClass& spi = SPI, uint32_t frequency = 4000000,
               const char* mountpoint = "/sd", uint8_t max_files = 5, bool format_if_empty = false);
    void end();

private:
    bool mounted_ = false;
};

}  // namespace fs

extern fs::SDFS SD;
