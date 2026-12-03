#pragma once

#include <cstddef>
#include <cstdint>

namespace m5_harness {
namespace i2c {

// Virtual I2C slave device interface keyed by 7-bit I2C address.
class VirtualDevice {
public:
    virtual ~VirtualDevice() = default;
    virtual bool read_register(uint8_t reg, uint8_t* out, size_t len) = 0;
    virtual bool write_register(uint8_t reg, const uint8_t* data, size_t len) {
        (void)reg; (void)data; (void)len;
        return false;
    }
};

// Register or unregister a virtual I2C device for the given 7-bit address.
void register_device(uint8_t addr, VirtualDevice* dev);
void unregister_device(uint8_t addr);
VirtualDevice* find_device(uint8_t addr);

// Faces Gamepad3 virtual device (I2C address 0x08).
// Bit order (active-low on REG_KEY=0x00):
//   bit 0: UP, bit 1: DOWN, bit 2: LEFT, bit 3: RIGHT,
//   bit 4: A,  bit 5: B,    bit 6: SELECT, bit 7: START
class FacesGamepad3 : public VirtualDevice {
public:
    static constexpr uint8_t kDefaultAddr = 0x08;
    static constexpr uint8_t kRegKey = 0x00;
    static constexpr uint8_t kRegModelId = 0xD0;
    static constexpr uint8_t kModelIdGamepad3 = 0x03;

    enum ButtonMask : uint8_t {
        BTN_UP     = 1u << 0,
        BTN_DOWN   = 1u << 1,
        BTN_LEFT   = 1u << 2,
        BTN_RIGHT  = 1u << 3,
        BTN_A      = 1u << 4,
        BTN_B      = 1u << 5,
        BTN_SELECT = 1u << 6,
        BTN_START  = 1u << 7,
    };

    // Programmatic button injection for automated tests (active-high mask).
    void set_injected_mask(uint8_t active_high_mask);
    uint8_t injected_mask() const;

    // Enable/disable polling SDL keyboard / GameController state in addition to injected mask.
    void set_keyboard_enabled(bool enabled);
    void set_gamepad_enabled(bool enabled);

    bool read_register(uint8_t reg, uint8_t* out, size_t len) override;

private:
    uint8_t read_sdl_keyboard_mask() const;
    uint8_t read_sdl_gamepad_mask() const;
    uint8_t injected_mask_ = 0;
    bool keyboard_enabled_ = true;
    bool gamepad_enabled_ = true;
    uint8_t last_reg_ = 0xFF;
};

// Default Faces Gamepad3 instance pre-registered at address 0x08.
FacesGamepad3& default_faces_gamepad();

}  // namespace i2c
}  // namespace m5_harness
