#pragma once
#include "FreeRTOS.h"
#include "semphr.h"

namespace rtos {

// Statically allocated binary semaphore: a signal between tasks (or from an ISR to a task).
// Unlike rtos::Mutex it has NO owner and NO priority inheritance, so it must not be used to
// protect a shared resource: see the priority-inversion bug in app/bugs.cpp.
class BinarySemaphore {
public:
    explicit BinarySemaphore(const char* name = nullptr, bool initially_available = false)
    {
        handle_ = xSemaphoreCreateBinaryStatic(&storage_);
        configASSERT(handle_ != nullptr);
        if (initially_available) {
            xSemaphoreGive(handle_);
        }
        if (name != nullptr) {
            vQueueAddToRegistry(handle_, name);
        }
    }

    BinarySemaphore(const BinarySemaphore&) = delete;
    BinarySemaphore& operator=(const BinarySemaphore&) = delete;

    bool take(TickType_t timeout = portMAX_DELAY) { return xSemaphoreTake(handle_, timeout) == pdTRUE; }
    void give() { xSemaphoreGive(handle_); }

private:
    SemaphoreHandle_t handle_ = nullptr;
    StaticSemaphore_t storage_ = {};
};

} // namespace rtos
