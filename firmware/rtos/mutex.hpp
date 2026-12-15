#pragma once
#include "FreeRTOS.h"
#include "semphr.h"

namespace rtos {

// Statically allocated FreeRTOS mutex. Has priority inheritance, so a low-priority task
// holding it gets temporarily boosted instead of blocking a high-priority waiter (priority inversion).
class Mutex {
public:
    explicit Mutex(const char* name = nullptr)
    {
        handle_ = xSemaphoreCreateMutexStatic(&storage_);
        configASSERT(handle_ != nullptr);
        if (name != nullptr) {
            vQueueAddToRegistry(handle_, name);
        }
    }

    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    bool lock(TickType_t timeout = portMAX_DELAY) { return xSemaphoreTake(handle_, timeout) == pdTRUE; }
    void unlock() { xSemaphoreGive(handle_); }

    // Which task holds the mutex right now (nullptr if free). Handy when debugging deadlocks.
    TaskHandle_t holder() const { return xSemaphoreGetMutexHolder(handle_); }
    SemaphoreHandle_t native_handle() const { return handle_; }

private:
    SemaphoreHandle_t handle_ = nullptr;
    StaticSemaphore_t storage_ = {};
};

// Locks a mutex for the lifetime of a scope, so it can't be forgotten on an early return:
//   { rtos::LockGuard lock(g_bus_mutex); ...use the bus... }   // unlocked here
class LockGuard {
public:
    explicit LockGuard(Mutex& m) : m_(m) { m_.lock(); }
    ~LockGuard() { m_.unlock(); }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;

private:
    Mutex& m_;
};

} // namespace rtos
