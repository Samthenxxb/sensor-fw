#pragma once
#include <cstdint>
#include "drivers/i2c_bus.hpp"
#include "drivers/sensor.hpp"

namespace drivers {

// ST LIS2DW12 3-axis accelerometer on I2C.
// Configured for 1600 Hz output data rate, high-performance mode (14-bit), +/-2 g full scale,
// FIFO bypassed (the output registers always hold the newest measurement).
// read() returns the Z axis in g; read_xyz() returns all three.
//
// Each axis is read with single-byte transactions in high-low-high order, retrying if the high
// byte changed in between. That guarantees both bytes come from the same measurement even if the
// sensor updates mid-read. (Why not one 6-byte burst read? Renode 1.16.1's STM32F4 I2C model
// returns only one byte per read transaction from register-based devices. Single-byte reads work
// everywhere, and high-low-high is a standard technique on real hardware too.)
class Lis2dw12 final : public ISensor {
public:
    static constexpr std::uint8_t kDefaultAddress = 0x19;   // SA0 pin high (0x18 if low)
    static constexpr std::uint8_t kWhoAmIValue = 0x44;

    // Register addresses (datasheet section 8)
    static constexpr std::uint8_t kRegWhoAmI = 0x0F;
    static constexpr std::uint8_t kRegCtrl1 = 0x20;
    static constexpr std::uint8_t kRegCtrl2 = 0x21;
    static constexpr std::uint8_t kRegCtrl6 = 0x25;
    static constexpr std::uint8_t kRegOutXL = 0x28;   // X_L, X_H, Y_L, Y_H, Z_L, Z_H follow
    static constexpr std::uint8_t kRegOutZL = 0x2C;
    static constexpr std::uint8_t kRegFifoCtrl = 0x2E;

    // Register values written by init()
    static constexpr std::uint8_t kCtrl1_1600Hz_HighPerf = 0x94;   // ODR=1001 (1600 Hz), MODE=01 (high performance)
    static constexpr std::uint8_t kCtrl2_BduAutoInc = 0x0C;        // BDU=1 (no torn reads), IF_ADD_INC=1
    static constexpr std::uint8_t kCtrl6_2g = 0x00;                // FS=00 (+/-2 g), bandwidth ODR/2
    static constexpr std::uint8_t kFifoBypass = 0x00;

    static constexpr float kSensitivityGPerLsb = 0.244e-3f;        // +/-2 g, 14-bit: 0.244 mg per count
    static constexpr int kMaxReadAttempts = 4;                     // high-low-high retries

    explicit Lis2dw12(II2cBus& bus, std::uint8_t addr = kDefaultAddress) : bus_(bus), addr_(addr) {}

    Status init() override;                 // checks WHO_AM_I, then configures the sensor
    Status read(float& z_g) override;
    Status read_xyz(float& x_g, float& y_g, float& z_g);

    // Converts one axis from its two output bytes (little-endian, 14-bit left-aligned)
    static float raw_to_g(std::uint8_t lo, std::uint8_t hi)
    {
        const auto raw16 = static_cast<std::int16_t>(static_cast<std::uint16_t>(hi << 8) | lo);
        return static_cast<float>(raw16 >> 2) * kSensitivityGPerLsb;   // arithmetic shift keeps the sign
    }

    // Reads one axis (lo_reg = its _L register) consistently; returns raw 2 bytes
    Status read_axis(std::uint8_t lo_reg, float& g);

    std::uint32_t torn_read_retries() const { return retries_; }

private:
    Status write_reg(std::uint8_t reg, std::uint8_t value);
    Status read_reg(std::uint8_t reg, std::uint8_t& value);

    II2cBus& bus_;
    std::uint8_t addr_;
    std::uint32_t retries_ = 0;
};

} // namespace drivers
