#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RMT_TX_MODE 1
#define RMT_MEM_256 4

typedef struct rmt_obj_s {
    int pin;
} rmt_obj_t;

typedef struct {
    union {
        struct {
            uint32_t duration0 : 15;
            uint32_t level0 : 1;
            uint32_t duration1 : 15;
            uint32_t level1 : 1;
        };
        uint32_t val;
    };
} rmt_data_t;

static inline rmt_obj_t* rmtInit(int pin, int mode, int mem) {
    (void)mode; (void)mem;
    static rmt_obj_t dummy;
    dummy.pin = pin;
    return &dummy;
}

static inline float rmtSetTick(rmt_obj_t* rmt, float tick_ns) {
    (void)rmt;
    return tick_ns;
}

static inline bool rmtWrite(rmt_obj_t* rmt, rmt_data_t* data, uint32_t size) {
    (void)rmt; (void)data; (void)size;
    return true;
}

#ifdef __cplusplus
}
#endif
