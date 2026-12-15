#pragma once
#include <cstddef>
#include <cstdint>
#include "FreeRTOS.h"
#include "task.h"
#include "drivers/i2c_bus.hpp"
#include "rtos/mutex.hpp"

namespace drivers {

// I2C1 controller on PB6 (SCL) / PB7 (SDA), 400 kHz fast mode. Thread-safe: every transaction
// holds a mutex, so several tasks can share the bus.
//
// Two implementations of the same class, chosen at build time:
//
//   i2c_polling.cpp  (default) the CPU waits on the status flags, checking them about every 1 us.
//                    Phase 8 measured: the sampler uses ~17% of the CPU at 500 samples/s, and a
//                    3-transaction sample read takes ~0.34 ms. Verified by every Renode test.
//
//   i2c.cpp          (-DFW_I2C_IRQ=ON) interrupt-driven: the calling task starts a transfer and
//                    sleeps; the I2C event/error interrupts step through it and wake the task.
//                    The CPU is free while bytes are on the wire: sampler CPU drops to ~3%.
//                    Not the default because Renode 1.16.1's I2C model spaces each interrupt-driven
//                    step ~100 us apart, so a sample read takes ~1.5 ms there; the sensor updates
//                    every 0.625 ms, the high-low-high consistency check then keeps failing, and
//                    ~1/3 of samples are lost. On real hardware at 400 kHz a transfer should take
//                    ~0.1 ms, making this the better choice (not verified on a board).
class I2c1 final : public II2cBus {
public:
    void init();

    Status write(std::uint8_t addr, const std::uint8_t* data, std::size_t len) override;
    Status read(std::uint8_t addr, std::uint8_t* data, std::size_t len) override;
    Status write_read(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                      std::uint8_t* rx, std::size_t rx_len) override;

    std::uint32_t error_count() const { return errors_; }

    // Interrupt-driven build only: called from I2C1_EV_IRQHandler / I2C1_ER_IRQHandler
    void handle_event_irq();
    void handle_error_irq();

private:
    // ---- polling build ----
    Status start(std::uint8_t addr, bool reading);
    Status send_bytes(const std::uint8_t* data, std::size_t len);
    Status receive_bytes(std::uint8_t* data, std::size_t len);
    void stop();
    Status fail(Status s);

    // ---- interrupt-driven build: the transfer in progress, shared with the ISR ----
    Status transfer(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                    std::uint8_t* rx, std::size_t rx_len);
    void finish_write_phase();
    void complete(Status s);

    struct Transfer {
        std::uint8_t addr = 0;
        const std::uint8_t* tx = nullptr;
        std::size_t tx_len = 0;
        std::uint8_t* rx = nullptr;
        std::size_t rx_len = 0;
        volatile std::size_t index = 0;        // next byte to send / receive
        volatile bool reading = false;         // in the read phase (after a (repeated) START)
        volatile Status result = Status::Ok;
        TaskHandle_t waiter = nullptr;
    } xfer_;

    rtos::Mutex mutex_{"i2c1_mutex"};
    std::uint32_t errors_ = 0;
};

} // namespace drivers
