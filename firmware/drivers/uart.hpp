#pragma once
#include <cstddef>
#include <cstdint>

namespace drivers {

// USART2 on PA2 (TX) / PA3 (RX), 8N1: the text console (logs, stats, safety-hook messages).
// Polling on purpose: it must keep working even from a crashed system's fault hooks.
// The high-volume data link is the interrupt-driven USART3 (drivers/uart_tx_irq.hpp).
class Uart2 {
public:
    static void init(std::uint32_t baud);
    static void write(char c);
    static void write(const char* s);
    static void write(const std::uint8_t* data, std::size_t len);
};

} // namespace drivers
