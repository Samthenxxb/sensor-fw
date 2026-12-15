#pragma once
#include <cstddef>
#include <cstdint>
#include "drivers/status.hpp"

namespace drivers {

// Abstract I2C controller. The real STM32 driver (Phase 5) and the PC test fake both implement it,
// so sensor drivers can be unit-tested on the PC with no hardware.
// Addresses are 7-bit (not shifted).
class II2cBus {
public:
    virtual Status write(std::uint8_t addr, const std::uint8_t* data, std::size_t len) = 0;
    virtual Status read(std::uint8_t addr, std::uint8_t* data, std::size_t len) = 0;

    // Write then read without releasing the bus (repeated start), e.g. "select register 0x00, read 2 bytes"
    virtual Status write_read(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                              std::uint8_t* rx, std::size_t rx_len) = 0;

protected:
    ~II2cBus() = default;   // not deleted through this interface
};

} // namespace drivers
