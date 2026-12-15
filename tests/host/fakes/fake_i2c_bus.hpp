#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>
#include "drivers/i2c_bus.hpp"

namespace fakes {

// Simulates register-based I2C devices, the way most sensors behave:
//   write [reg]          -> sets the device's register pointer
//   write [reg, data...] -> writes data starting at reg
//   read  N bytes        -> returns N bytes starting at the register pointer (auto-increment)
// Tests preload registers with set_register() and inspect writes with reg().
class FakeI2cBus final : public drivers::II2cBus {
public:
    void add_device(std::uint8_t addr) { devices_[addr]; }
    void set_register(std::uint8_t addr, std::uint8_t reg, std::uint8_t value) { devices_[addr].regs[reg] = value; }
    std::uint8_t reg(std::uint8_t addr, std::uint8_t reg) { return devices_[addr].regs[reg]; }

    // Called after every register byte is read: lets a test change registers mid-transaction,
    // e.g. to simulate a sensor producing a new measurement between two reads
    std::function<void(std::uint8_t addr, std::uint8_t reg)> on_register_read;

    // Make the next N transactions fail with the given status (to test error handling)
    void fail_next(int n, drivers::Status s = drivers::Status::Nack) { fail_count_ = n; fail_status_ = s; }

    drivers::Status write(std::uint8_t addr, const std::uint8_t* data, std::size_t len) override
    {
        ++transactions;
        if (auto s = check(addr); s != drivers::Status::Ok) { return s; }
        auto& dev = devices_.at(addr);
        if (len == 0) { return drivers::Status::Ok; }
        dev.pointer = data[0];
        for (std::size_t i = 1; i < len; ++i) {
            dev.regs[dev.pointer++] = data[i];
        }
        return drivers::Status::Ok;
    }

    drivers::Status read(std::uint8_t addr, std::uint8_t* data, std::size_t len) override
    {
        ++transactions;
        if (auto s = check(addr); s != drivers::Status::Ok) { return s; }
        auto& dev = devices_.at(addr);
        for (std::size_t i = 0; i < len; ++i) {
            const std::uint8_t reg = dev.pointer++;
            data[i] = dev.regs[reg];
            if (on_register_read) { on_register_read(addr, reg); }
        }
        return drivers::Status::Ok;
    }

    drivers::Status write_read(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                               std::uint8_t* rx, std::size_t rx_len) override
    {
        if (auto s = write(addr, tx, tx_len); s != drivers::Status::Ok) { return s; }
        --transactions;   // counts as one transaction
        return read(addr, rx, rx_len);
    }

    int transactions = 0;

private:
    struct Device {
        std::array<std::uint8_t, 256> regs{};
        std::uint8_t pointer = 0;   // wraps at 256 like most 8-bit register maps
    };

    drivers::Status check(std::uint8_t addr)
    {
        if (fail_count_ > 0) { --fail_count_; return fail_status_; }
        return devices_.count(addr) ? drivers::Status::Ok : drivers::Status::Nack;   // no device -> NACK
    }

    std::map<std::uint8_t, Device> devices_;
    int fail_count_ = 0;
    drivers::Status fail_status_ = drivers::Status::Nack;
};

} // namespace fakes
