#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include "FreeRTOS.h"
#include "queue.h"

namespace rtos {

// Fixed-size, statically allocated FreeRTOS queue of T (copied by value).
//
//   rtos::Queue<Sample, 64> q{"raw_samples"};
//   q.send(sample);                        // from a task, don't wait if full
//   q.send_from_isr(sample, &woken);       // from an interrupt
//   Sample s; q.receive(s);                // block until an item arrives
//
// Can be created as a global (it works before the scheduler starts).
template <typename T, std::size_t Capacity>
class Queue {
    static_assert(std::is_trivially_copyable_v<T>, "FreeRTOS copies items with memcpy");
    static_assert(Capacity > 0, "Queue needs room for at least one item");

public:
    explicit Queue(const char* name = nullptr)
    {
        handle_ = xQueueCreateStatic(Capacity, sizeof(T), storage_, &control_);
        configASSERT(handle_ != nullptr);
        if (name != nullptr) {
            vQueueAddToRegistry(handle_, name);   // name shows up in RTOS-aware debuggers
        }
    }

    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    bool send(const T& item, TickType_t timeout = 0)
    {
        if (xQueueSend(handle_, &item, timeout) != pdPASS) {
            ++overflows_;
            return false;
        }
        note_fill(uxQueueMessagesWaiting(handle_));
        return true;
    }

    bool send_from_isr(const T& item, BaseType_t* higher_priority_task_woken)
    {
        if (xQueueSendFromISR(handle_, &item, higher_priority_task_woken) != pdPASS) {
            ++overflows_;
            return false;
        }
        note_fill(uxQueueMessagesWaitingFromISR(handle_));
        return true;
    }

    bool receive(T& item, TickType_t timeout = portMAX_DELAY)
    {
        return xQueueReceive(handle_, &item, timeout) == pdPASS;
    }

    std::size_t size() const { return uxQueueMessagesWaiting(handle_); }
    std::size_t space() const { return uxQueueSpacesAvailable(handle_); }
    static constexpr std::size_t capacity() { return Capacity; }

    // Most items ever waiting at once (the queue's high-water mark), and sends refused because it was full.
    // Used to size queues from measurements rather than guesses.
    std::size_t peak() const { return peak_; }
    std::uint32_t overflows() const { return overflows_; }
    QueueHandle_t native_handle() const { return handle_; }

private:
    void note_fill(UBaseType_t fill)
    {
        if (fill > peak_) { peak_ = fill; }   // single writer per queue, so no lock needed
    }

    volatile std::size_t peak_ = 0;
    volatile std::uint32_t overflows_ = 0;
    QueueHandle_t handle_ = nullptr;
    StaticQueue_t control_ = {};
    std::uint8_t storage_[Capacity * sizeof(T)] = {};
};

} // namespace rtos
