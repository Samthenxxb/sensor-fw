#pragma once
#include "drivers/serial_link.hpp"
#include "drivers/uart.hpp"

namespace drivers {

// Connects the hardware USART2 driver to the ISerialLink interface.
class Uart2Link final : public ISerialLink {
public:
    std::size_t write(const std::uint8_t* data, std::size_t len) override
    {
        Uart2::write(data, len);
        return len;
    }
};

} // namespace drivers
