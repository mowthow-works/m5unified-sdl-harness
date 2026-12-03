#include "m5_virtual_i2c.hpp"
#include "m5_sdl_harness.hpp"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <mutex>
#include <vector>

namespace m5_harness {
namespace i2c {

namespace {
std::mutex g_bus_mu;
std::array<VirtualDevice*, 128> g_devices{};
bool g_defaults_initialized = false;

void script_pad_injector(uint8_t active_high_mask) {
    default_faces_gamepad().set_injected_mask(active_high_mask);
}

void ensure_defaults_locked() {
    if (g_defaults_initialized) return;
    g_defaults_initialized = true;
    g_devices[FacesGamepad3::kDefaultAddr] = &default_faces_gamepad();
    m5_harness::register_pad_injector(script_pad_injector);
}

__attribute__((constructor))
void register_default_i2c_and_injector() {
    std::lock_guard<std::mutex> lk(g_bus_mu);
    ensure_defaults_locked();
}
}  // namespace

void register_device(uint8_t addr, VirtualDevice* dev) {
    if (addr >= g_devices.size()) return;
    std::lock_guard<std::mutex> lk(g_bus_mu);
    ensure_defaults_locked();
    g_devices[addr] = dev;
}

void unregister_device(uint8_t addr) {
    if (addr >= g_devices.size()) return;
    std::lock_guard<std::mutex> lk(g_bus_mu);
    ensure_defaults_locked();
    g_devices[addr] = nullptr;
}

VirtualDevice* find_device(uint8_t addr) {
    if (addr >= g_devices.size()) return nullptr;
    std::lock_guard<std::mutex> lk(g_bus_mu);
    ensure_defaults_locked();
    return g_devices[addr];
}

void FacesGamepad3::set_injected_mask(uint8_t active_high_mask) {
    injected_mask_ = active_high_mask;
}

uint8_t FacesGamepad3::injected_mask() const {
    return injected_mask_;
}

void FacesGamepad3::set_keyboard_enabled(bool enabled) {
    keyboard_enabled_ = enabled;
}

void FacesGamepad3::set_gamepad_enabled(bool enabled) {
    gamepad_enabled_ = enabled;
}

namespace {

std::mutex& gc_mutex() {
    static std::mutex mu;
    return mu;
}

std::vector<SDL_GameController*>& gc_list() {
    static std::vector<SDL_GameController*> list;
    return list;
}

void open_controller_locked(int joystick_index) {
    if (!SDL_IsGameController(joystick_index)) return;
    SDL_GameController* gc = SDL_GameControllerOpen(joystick_index);
    if (!gc) return;
    SDL_Joystick* js = SDL_GameControllerGetJoystick(gc);
    const SDL_JoystickID id = js ? SDL_JoystickInstanceID(js) : -1;
    auto& list = gc_list();
    for (SDL_GameController* existing : list) {
        SDL_Joystick* ejs = SDL_GameControllerGetJoystick(existing);
        if (ejs && SDL_JoystickInstanceID(ejs) == id) {
            SDL_GameControllerClose(gc);
            return;
        }
    }
    list.push_back(gc);
    const char* name = SDL_GameControllerName(gc);
    std::printf("[i2c] GameController connected: %s (id=%d)\n", name ? name : "unknown", static_cast<int>(id));
    std::fflush(stdout);
}

void close_controller_by_id_locked(SDL_JoystickID id) {
    auto& list = gc_list();
    auto it = std::remove_if(list.begin(), list.end(), [&](SDL_GameController* gc) {
        SDL_Joystick* js = SDL_GameControllerGetJoystick(gc);
        if (js && SDL_JoystickInstanceID(js) == id) {
            const char* name = SDL_GameControllerName(gc);
            std::printf("[i2c] GameController disconnected: %s (id=%d)\n", name ? name : "unknown", static_cast<int>(id));
            std::fflush(stdout);
            SDL_GameControllerClose(gc);
            return true;
        }
        return false;
    });
    list.erase(it, list.end());
}

void shutdown_game_controllers() {
    std::lock_guard<std::mutex> lk(gc_mutex());
    auto& list = gc_list();
    for (SDL_GameController* gc : list) {
        SDL_GameControllerClose(gc);
    }
    list.clear();
}

int SDLCALL gc_event_watch(void* userdata, SDL_Event* ev) {
    (void)userdata;
    if (!ev) return 0;
    if (ev->type == SDL_CONTROLLERDEVICEADDED) {
        std::lock_guard<std::mutex> lk(gc_mutex());
        open_controller_locked(ev->cdevice.which);
    } else if (ev->type == SDL_CONTROLLERDEVICEREMOVED) {
        std::lock_guard<std::mutex> lk(gc_mutex());
        close_controller_by_id_locked(ev->cdevice.which);
    }
    return 0;
}

void ensure_game_controllers_initialized() {
    static std::once_flag once;
    std::call_once(once, []() {
        if ((SDL_WasInit(SDL_INIT_GAMECONTROLLER) & SDL_INIT_GAMECONTROLLER) == 0) {
            if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
                std::printf("[i2c] SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) failed: %s\n", SDL_GetError());
                std::fflush(stdout);
                return;
            }
        }
        SDL_GameControllerEventState(SDL_ENABLE);
        {
            std::lock_guard<std::mutex> lk(gc_mutex());
            const int n = SDL_NumJoysticks();
            for (int i = 0; i < n; ++i) {
                open_controller_locked(i);
            }
        }
        SDL_AddEventWatch(gc_event_watch, nullptr);
        m5_harness::register_shutdown_hook(shutdown_game_controllers);
    });
}

}  // namespace

uint8_t FacesGamepad3::read_sdl_gamepad_mask() const {
    if (!gamepad_enabled_) return 0;
    ensure_game_controllers_initialized();
    std::lock_guard<std::mutex> lk(gc_mutex());
    static constexpr Sint16 kAxisThreshold = 12000;
    uint8_t mask = 0;
    for (SDL_GameController* gc : gc_list()) {
        if (!gc || !SDL_GameControllerGetAttached(gc)) continue;
        const Sint16 lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        const Sint16 ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ly < -kAxisThreshold) {
            mask |= BTN_UP;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ly > kAxisThreshold) {
            mask |= BTN_DOWN;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || lx < -kAxisThreshold) {
            mask |= BTN_LEFT;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx > kAxisThreshold) {
            mask |= BTN_RIGHT;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A)) {
            mask |= BTN_A;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B) ||
            SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X)) {
            mask |= BTN_B;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK)) {
            mask |= BTN_SELECT;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START)) {
            mask |= BTN_START;
        }
    }
    return mask;
}

uint8_t FacesGamepad3::read_sdl_keyboard_mask() const {
    if (!keyboard_enabled_) return 0;
    int numkeys = 0;
    const Uint8* state = SDL_GetKeyboardState(&numkeys);
    if (!state || numkeys <= 0) return 0;

    uint8_t mask = 0;
    auto pressed = [&](SDL_Scancode sc) {
        return static_cast<int>(sc) < numkeys && state[sc] != 0;
    };
    if (pressed(SDL_SCANCODE_UP) || pressed(SDL_SCANCODE_W)) mask |= BTN_UP;
    if (pressed(SDL_SCANCODE_DOWN) || pressed(SDL_SCANCODE_S)) mask |= BTN_DOWN;
    if (pressed(SDL_SCANCODE_LEFT) || pressed(SDL_SCANCODE_A)) mask |= BTN_LEFT;
    if (pressed(SDL_SCANCODE_RIGHT) || pressed(SDL_SCANCODE_D)) mask |= BTN_RIGHT;
    if (pressed(SDL_SCANCODE_Z) || pressed(SDL_SCANCODE_J)) mask |= BTN_A;
    if (pressed(SDL_SCANCODE_X) || pressed(SDL_SCANCODE_K)) mask |= BTN_B;
    if (pressed(SDL_SCANCODE_RSHIFT) || pressed(SDL_SCANCODE_TAB)) mask |= BTN_SELECT;
    if (pressed(SDL_SCANCODE_RETURN) || pressed(SDL_SCANCODE_SPACE)) mask |= BTN_START;
    return mask;
}

bool FacesGamepad3::read_register(uint8_t reg, uint8_t* out, size_t len) {
    if (!out || len == 0) return false;
    if (reg == kRegModelId) {
        out[0] = kModelIdGamepad3;
        for (size_t i = 1; i < len; ++i) out[i] = 0;
        last_reg_ = reg;
        return true;
    }
    if (reg == kRegKey) {
        const uint8_t active_high = static_cast<uint8_t>(
            injected_mask_ | read_sdl_keyboard_mask() | read_sdl_gamepad_mask());
        // Active-low polarity matching M5Faces hardware.
        out[0] = static_cast<uint8_t>(~active_high);
        for (size_t i = 1; i < len; ++i) out[i] = 0xFF;
        last_reg_ = reg;
        return true;
    }
    return false;
}

FacesGamepad3& default_faces_gamepad() {
    static FacesGamepad3 instance;
    return instance;
}

}  // namespace i2c
}  // namespace m5_harness

extern "C" {

bool __real__ZNK2m59I2C_Class12readRegisterEhhPhmj(
    const void* self, uint8_t address, uint8_t reg, uint8_t* result, size_t length, uint32_t freq);
uint8_t __real__ZNK2m59I2C_Class13readRegister8Ehhj(
    const void* self, uint8_t address, uint8_t reg, uint32_t freq);
bool __real__ZNK2m59I2C_Class13writeRegisterEhhPKhmj(
    const void* self, uint8_t address, uint8_t reg, const uint8_t* data, size_t length, uint32_t freq);
bool __real__ZNK2m59I2C_Class14writeRegister8Ehhhj(
    const void* self, uint8_t address, uint8_t reg, uint8_t data, uint32_t freq);
bool __real__ZNK2m59I2C_Class6scanIDEhj(
    const void* self, uint8_t address, uint32_t freq);

bool __wrap__ZNK2m59I2C_Class12readRegisterEhhPhmj(
    const void* self, uint8_t address, uint8_t reg, uint8_t* result, size_t length, uint32_t freq) {
    if (auto* dev = m5_harness::i2c::find_device(address)) {
        return dev->read_register(reg, result, length);
    }
    return __real__ZNK2m59I2C_Class12readRegisterEhhPhmj(self, address, reg, result, length, freq);
}

uint8_t __wrap__ZNK2m59I2C_Class13readRegister8Ehhj(
    const void* self, uint8_t address, uint8_t reg, uint32_t freq) {
    if (auto* dev = m5_harness::i2c::find_device(address)) {
        uint8_t val = 0;
        return dev->read_register(reg, &val, 1) ? val : 0;
    }
    return __real__ZNK2m59I2C_Class13readRegister8Ehhj(self, address, reg, freq);
}

bool __wrap__ZNK2m59I2C_Class13writeRegisterEhhPKhmj(
    const void* self, uint8_t address, uint8_t reg, const uint8_t* data, size_t length, uint32_t freq) {
    if (auto* dev = m5_harness::i2c::find_device(address)) {
        return dev->write_register(reg, data, length);
    }
    return __real__ZNK2m59I2C_Class13writeRegisterEhhPKhmj(self, address, reg, data, length, freq);
}

bool __wrap__ZNK2m59I2C_Class14writeRegister8Ehhhj(
    const void* self, uint8_t address, uint8_t reg, uint8_t data, uint32_t freq) {
    if (auto* dev = m5_harness::i2c::find_device(address)) {
        return dev->write_register(reg, &data, 1);
    }
    return __real__ZNK2m59I2C_Class14writeRegister8Ehhhj(self, address, reg, data, freq);
}

bool __wrap__ZNK2m59I2C_Class6scanIDEhj(
    const void* self, uint8_t address, uint32_t freq) {
    if (m5_harness::i2c::find_device(address) != nullptr) {
        return true;
    }
    return __real__ZNK2m59I2C_Class6scanIDEhj(self, address, freq);
}

}  // extern "C"
