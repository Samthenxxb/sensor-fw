#pragma once
#include <atomic>
#include <cstddef>

namespace comms {

// Lock-free single-producer / single-consumer ring buffer.
// One side (e.g. a task) only calls push(); the other (e.g. the UART interrupt) only calls pop().
// Used for the interrupt-driven UART transmit path in Phase 7. No RTOS or hardware dependency,
// so it is unit-tested on the PC.
//
// Capacity must be a power of two; the buffer holds up to Capacity items.
template <typename T, std::size_t Capacity>
class RingBuffer {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");

public:
    bool push(const T& item)
    {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        if (head - tail == Capacity) {
            return false;   // full
        }
        buf_[head & kMask] = item;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& item)
    {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t head = head_.load(std::memory_order_acquire);
        if (head == tail) {
            return false;   // empty
        }
        item = buf_[tail & kMask];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    std::size_t size() const
    {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }
    bool empty() const { return size() == 0; }
    bool full() const { return size() == Capacity; }
    static constexpr std::size_t capacity() { return Capacity; }

private:
    static constexpr std::size_t kMask = Capacity - 1;
    // Indices count up forever and wrap naturally; "& kMask" picks the slot
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
    T buf_[Capacity] = {};
};

} // namespace comms
