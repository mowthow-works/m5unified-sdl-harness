#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;

#define pdFALSE ((BaseType_t)0)
#define pdTRUE  ((BaseType_t)1)
#define pdPASS  (pdTRUE)
#define pdFAIL  (pdFALSE)

#ifndef configTICK_RATE_HZ
#define configTICK_RATE_HZ 1000
#endif

#define portTICK_PERIOD_MS (1000U / configTICK_RATE_HZ)
#define portMAX_DELAY      ((TickType_t)0xFFFFFFFFUL)
#define pdMS_TO_TICKS(xTimeInMs) ((TickType_t)(((uint64_t)(xTimeInMs) * configTICK_RATE_HZ) / 1000U))

#ifdef __cplusplus
}
#endif
