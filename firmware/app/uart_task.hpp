#pragma once
#include <atomic>
#include <cstdint>
#include "app/dsp_task.hpp"
#include "app/telemetry.hpp"
#include "comms/packet.hpp"
#include "drivers/uart_tx_irq.hpp"
#include "rtos/task.hpp"

namespace app {

// Fills in the system-wide counters for a Stats packet (the UART task adds its own)
using StatsFiller = void (*)(TelemetryStats&);

// Thread 3: turns each filtered block into a Data packet (with CRC) and sends it on the data link;
// once a second it also sends a Stats packet. If the link can't keep up, packets are dropped and
// counted, and the packet sequence number still advances so the receiver sees the loss.
class UartTask final : public rtos::Task<256> {
public:
    UartTask(FilteredQueue& in, drivers::Uart3Tx& link, StatsFiller fill_stats, UBaseType_t priority)
        : Task("uart", priority), in_(in), link_(link), fill_stats_(fill_stats) {}

    std::uint32_t packets() const { return packets_.load(std::memory_order_relaxed); }
    std::uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }
    // Last sample of the last block sent, in g (for the console stats line and tests)
    float last_raw() const { return last_raw_.load(std::memory_order_relaxed); }
    float last_filtered() const { return last_filtered_.load(std::memory_order_relaxed); }

private:
    void run() override;
    void send(comms::PacketType type, std::size_t payload_len);

    static constexpr std::uint32_t kStatsPeriodMs = 1000;
    static constexpr TickType_t kSpaceTimeout = pdMS_TO_TICKS(100);

    FilteredQueue& in_;
    drivers::Uart3Tx& link_;
    StatsFiller fill_stats_;
    std::uint16_t seq_ = 0;

    // Members rather than locals so they don't need task stack
    FilteredBlock block_{};
    std::uint8_t payload_[comms::kMaxPayload] = {};
    std::uint8_t frame_[comms::kMaxPacket] = {};

    std::atomic<std::uint32_t> packets_{0};
    std::atomic<std::uint32_t> dropped_{0};
    std::atomic<float> last_raw_{0.0f};
    std::atomic<float> last_filtered_{0.0f};
};

} // namespace app
