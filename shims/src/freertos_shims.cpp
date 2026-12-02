#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace {

struct ShimTask {
    std::thread th;
    bool detached = false;
};

struct ShimQueue {
    std::mutex mu;
    std::condition_variable cv_not_empty;
    std::condition_variable cv_not_full;
    std::vector<uint8_t> storage;
    UBaseType_t capacity = 0;
    UBaseType_t item_size = 0;
    UBaseType_t head = 0;
    UBaseType_t count = 0;
};

std::chrono::milliseconds ticks_to_ms(TickType_t ticks) {
    if (ticks == portMAX_DELAY) {
        return std::chrono::milliseconds(0);
    }
    const uint64_t ms = (static_cast<uint64_t>(ticks) * 1000ULL) / configTICK_RATE_HZ;
    return std::chrono::milliseconds(ms);
}

}  // namespace

extern "C" {

BaseType_t xTaskCreate(TaskFunction_t pxTaskCode,
                       const char* pcName,
                       uint32_t usStackDepth,
                       void* pvParameters,
                       UBaseType_t uxPriority,
                       TaskHandle_t* pxCreatedTask) {
    return xTaskCreatePinnedToCore(pxTaskCode, pcName, usStackDepth, pvParameters, uxPriority, pxCreatedTask, 0);
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t pxTaskCode,
                                   const char* pcName,
                                   uint32_t usStackDepth,
                                   void* pvParameters,
                                   UBaseType_t uxPriority,
                                   TaskHandle_t* pxCreatedTask,
                                   BaseType_t xCoreID) {
    (void)pcName;
    (void)usStackDepth;
    (void)uxPriority;
    (void)xCoreID;
    if (!pxTaskCode) return pdFAIL;

    auto* task = new ShimTask();
    task->th = std::thread([pxTaskCode, pvParameters]() {
        pxTaskCode(pvParameters);
    });
    // Detach so infinite-loop worker tasks (e.g., displayTask) do not trigger std::terminate
    // or deadlock process shutdown when SDL exits.
    task->th.detach();
    task->detached = true;

    if (pxCreatedTask) {
        *pxCreatedTask = task;
    }
    return pdPASS;
}

void vTaskDelay(TickType_t xTicksToDelay) {
    if (xTicksToDelay == 0) {
        std::this_thread::yield();
        return;
    }
    std::this_thread::sleep_for(ticks_to_ms(xTicksToDelay));
}

void vTaskDelete(TaskHandle_t xTaskToDelete) {
    if (xTaskToDelete != nullptr) {
        auto* task = static_cast<ShimTask*>(xTaskToDelete);
        delete task;
    }
}

extern "C" uint32_t millis(void);
TickType_t xTaskGetTickCount(void) {
    return static_cast<TickType_t>((static_cast<uint64_t>(millis()) * configTICK_RATE_HZ) / 1000ULL);
}

QueueHandle_t xQueueCreate(UBaseType_t uxQueueLength, UBaseType_t uxItemSize) {
    if (uxQueueLength == 0 || uxItemSize == 0) return nullptr;
    auto* q = new ShimQueue();
    q->capacity = uxQueueLength;
    q->item_size = uxItemSize;
    q->storage.resize(static_cast<size_t>(uxQueueLength) * static_cast<size_t>(uxItemSize));
    return q;
}

BaseType_t xQueueSend(QueueHandle_t xQueue, const void* pvItemToQueue, TickType_t xTicksToWait) {
    if (!xQueue || !pvItemToQueue) return pdFAIL;
    auto* q = static_cast<ShimQueue*>(xQueue);
    std::unique_lock<std::mutex> lk(q->mu);

    if (q->count == q->capacity) {
        if (xTicksToWait == 0) return pdFAIL;
        if (xTicksToWait == portMAX_DELAY) {
            q->cv_not_full.wait(lk, [&] { return q->count < q->capacity; });
        } else {
            if (!q->cv_not_full.wait_for(lk, ticks_to_ms(xTicksToWait),
                                          [&] { return q->count < q->capacity; })) {
                return pdFAIL;
            }
        }
    }

    const UBaseType_t tail = (q->head + q->count) % q->capacity;
    std::memcpy(&q->storage[static_cast<size_t>(tail) * q->item_size], pvItemToQueue, q->item_size);
    ++q->count;
    q->cv_not_empty.notify_one();
    return pdPASS;
}

BaseType_t xQueueReceive(QueueHandle_t xQueue, void* pvBuffer, TickType_t xTicksToWait) {
    if (!xQueue) return pdFAIL;
    auto* q = static_cast<ShimQueue*>(xQueue);
    std::unique_lock<std::mutex> lk(q->mu);

    if (q->count == 0) {
        if (xTicksToWait == 0) return pdFAIL;
        if (xTicksToWait == portMAX_DELAY) {
            q->cv_not_empty.wait(lk, [&] { return q->count > 0; });
        } else {
            if (!q->cv_not_empty.wait_for(lk, ticks_to_ms(xTicksToWait),
                                           [&] { return q->count > 0; })) {
                return pdFAIL;
            }
        }
    }

    if (pvBuffer) {
        std::memcpy(pvBuffer, &q->storage[static_cast<size_t>(q->head) * q->item_size], q->item_size);
    }
    q->head = (q->head + 1) % q->capacity;
    --q->count;
    q->cv_not_full.notify_one();
    return pdPASS;
}

BaseType_t xQueuePeek(QueueHandle_t xQueue, void* pvBuffer, TickType_t xTicksToWait) {
    if (!xQueue || !pvBuffer) return pdFAIL;
    auto* q = static_cast<ShimQueue*>(xQueue);
    std::unique_lock<std::mutex> lk(q->mu);

    if (q->count == 0) {
        if (xTicksToWait == 0) return pdFAIL;
        if (xTicksToWait == portMAX_DELAY) {
            q->cv_not_empty.wait(lk, [&] { return q->count > 0; });
        } else {
            if (!q->cv_not_empty.wait_for(lk, ticks_to_ms(xTicksToWait),
                                           [&] { return q->count > 0; })) {
                return pdFAIL;
            }
        }
    }

    std::memcpy(pvBuffer, &q->storage[static_cast<size_t>(q->head) * q->item_size], q->item_size);
    return pdPASS;
}

UBaseType_t uxQueueMessagesWaiting(const QueueHandle_t xQueue) {
    if (!xQueue) return 0;
    auto* q = static_cast<ShimQueue*>(xQueue);
    std::lock_guard<std::mutex> lk(q->mu);
    return q->count;
}

void vQueueDelete(QueueHandle_t xQueue) {
    if (!xQueue) return;
    auto* q = static_cast<ShimQueue*>(xQueue);
    delete q;
}

struct ShimSemaphore {
    bool is_mutex = false;
    std::mutex mu;
    std::condition_variable cv;
    bool available = false;
};

SemaphoreHandle_t xSemaphoreCreateBinary(void) {
    auto* s = new ShimSemaphore();
    s->is_mutex = false;
    s->available = false;
    return s;
}

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    auto* s = new ShimSemaphore();
    s->is_mutex = true;
    s->available = true;
    return s;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t xSemaphore, TickType_t xTicksToWait) {
    if (!xSemaphore) return pdFAIL;
    auto* s = static_cast<ShimSemaphore*>(xSemaphore);
    std::unique_lock<std::mutex> lk(s->mu);
    if (!s->available) {
        if (xTicksToWait == 0) return pdFAIL;
        if (xTicksToWait == portMAX_DELAY) {
            s->cv.wait(lk, [&] { return s->available; });
        } else {
            if (!s->cv.wait_for(lk, ticks_to_ms(xTicksToWait), [&] { return s->available; })) {
                return pdFAIL;
            }
        }
    }
    s->available = false;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t xSemaphore) {
    if (!xSemaphore) return pdFAIL;
    auto* s = static_cast<ShimSemaphore*>(xSemaphore);
    {
        std::lock_guard<std::mutex> lk(s->mu);
        s->available = true;
    }
    s->cv.notify_one();
    return pdTRUE;
}

void vSemaphoreDelete(SemaphoreHandle_t xSemaphore) {
    if (!xSemaphore) return;
    delete static_cast<ShimSemaphore*>(xSemaphore);
}

}  // extern "C"
