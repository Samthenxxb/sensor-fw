#include "app/uart_task.hpp"
#include "app/bugs.hpp"

namespace app {

void UartTask::run()
{
    TickType_t next_stats = xTaskGetTickCount() + pdMS_TO_TICKS(kStatsPeriodMs);
    for (;;) {
        // Wait for a block, but no longer than until the next stats packet is due
        const TickType_t now = xTaskGetTickCount();
        const TickType_t wait = (static_cast<std::int32_t>(next_stats - now) > 0) ? next_stats - now : 0;
        if (in_.receive(block_, wait)) {
            last_raw_.store(block_.raw[kBlockSize - 1], std::memory_order_relaxed);
            last_filtered_.store(block_.filtered[kBlockSize - 1], std::memory_order_relaxed);
            send(comms::PacketType::Data, encode_data_payload(block_, payload_, sizeof payload_));
        }
        if (static_cast<std::int32_t>(xTaskGetTickCount() - next_stats) >= 0) {
            TelemetryStats stats{};
            fill_stats_(stats);
            stats.tx_packets = packets_.load(std::memory_order_relaxed);
            stats.tx_dropped = dropped_.load(std::memory_order_relaxed);
            send(comms::PacketType::Stats, encode_stats_payload(stats, payload_, sizeof payload_));
            next_stats += pdMS_TO_TICKS(kStatsPeriodMs);
        }
    }
}

void UartTask::send(comms::PacketType type, std::size_t payload_len)
{
    const std::size_t n = comms::encode_packet(type, seq_, payload_, payload_len, frame_, sizeof frame_);
    const std::uint16_t seq = seq_++;   // advances even if the packet is dropped, so the loss shows
    if (n == 0) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
#ifdef FW_DEMO_CORRUPT_PACKETS
    // Deliberate fault for testing the receiver: damage one byte of every 50th packet *after*
    // its CRC was computed, as electrical noise on the wire would.
    if (seq % 50 == 49) {
        frame_[n / 2] ^= 0x40;
    }
#else
    (void)seq;
#endif
    if (!link_.wait_for_space(n, kSpaceTimeout)) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    link_.write(frame_, n);
    packets_.fetch_add(1, std::memory_order_relaxed);
    bugs::on_uart_packet(type == comms::PacketType::Stats);
}

} // namespace app
