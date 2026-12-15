#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include "FreeRTOS.h"
#include "task.h"
#include "comms/ring_buffer.hpp"
#include "drivers/serial_link.hpp"

namespace drivers {

// USART3 transmitter on PB10 (TX), interrupt-driven: the data link for Thread 3's packets.
//
//   task: write() copies bytes into a ring buffer and enables the "transmit register empty"
//         (TXE) interrupt, then returns immediately; the CPU is free while bytes go out.
//   ISR:  each TXE interrupt moves one byte from the ring buffer into the UART's data register;
//         when the buffer is empty it switches the interrupt off.
//
// The ring buffer is lock-free because exactly one side writes it (the task) and one side reads
// it (the ISR). If a task needs more room than is free, wait_for_space() sleeps until the ISR
// has drained enough and wakes it with a FreeRTOS task notification.
class Uart3Tx final : public ISerialLink {
public:
    static constexpr std::size_t kBufferSize = 1024;    // ~6 data packets
    static constexpr std::uint32_t kIrqPriority = 6;    // must be >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY (5)

    void init(std::uint32_t baud);

    // Copies as many bytes as fit and starts sending; returns how many were accepted
    std::size_t write(const std::uint8_t* data, std::size_t len) override;

    // Blocks the calling task until at least n bytes are free (true) or the timeout passes (false)
    bool wait_for_space(std::size_t n, TickType_t timeout);

    std::size_t space() const { return kBufferSize - buf_.size(); }
    std::uint32_t bytes_sent() const { return sent_.load(std::memory_order_relaxed); }

    void handle_interrupt();   // called from USART3_IRQHandler

private:
    comms::RingBuffer<std::uint8_t, kBufferSize> buf_;
    std::atomic<TaskHandle_t> waiter_{nullptr};
    std::atomic<std::size_t> wanted_{0};
    std::atomic<std::uint32_t> sent_{0};
};

} // namespace drivers
