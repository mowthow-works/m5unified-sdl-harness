#pragma once

#include "FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void* TaskHandle_t;
typedef void (*TaskFunction_t)(void*);

BaseType_t xTaskCreate(TaskFunction_t pxTaskCode,
                       const char* pcName,
                       uint32_t usStackDepth,
                       void* pvParameters,
                       UBaseType_t uxPriority,
                       TaskHandle_t* pxCreatedTask);

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t pxTaskCode,
                                   const char* pcName,
                                   uint32_t usStackDepth,
                                   void* pvParameters,
                                   UBaseType_t uxPriority,
                                   TaskHandle_t* pxCreatedTask,
                                   BaseType_t xCoreID);

void vTaskDelay(TickType_t xTicksToDelay);
void vTaskDelete(TaskHandle_t xTaskToDelete);
TickType_t xTaskGetTickCount(void);

#ifdef __cplusplus
}
#endif
