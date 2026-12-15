// Polling implementation of drivers::I2c1: the default build (see i2c.hpp).
// -DFW_I2C_IRQ=ON builds the interrupt-driven i2c.cpp instead.
#include "drivers/i2c.hpp"
#include "stm32f4xx.h"

namespace drivers {

namespace {

constexpr std::uint32_t kApb1MHz = 42;           // APB1 clock set by bsp::clock_init_168mhz()
constexpr std::uint32_t kAf4I2c = 4;

// Status flags are checked at a paced rate rather than as fast as the CPU can loop. One byte takes
// ~22 us at 400 kHz, so a check every ~1 us costs almost nothing in latency but cuts the number of
// bus reads by ~20x. (Renode 1.16.1 also needs this: its STM32F4 I2C model keeps memory on every
// status read, and full-speed polling made the simulator grow by ~70 MB per simulated second.)
constexpr std::uint32_t kPollSpacing = 20;          // spin iterations between flag checks (~1 us)
constexpr std::uint32_t kTimeoutPolls = 2'500;      // ~2-3 ms before declaring a timeout
constexpr std::uint32_t kStopClearPolls = 100;      // STOP clears within a few us on real hardware

// Check cond() every ~1 us until it holds; give up after max_polls checks
template <typename Cond>
bool wait_until(Cond cond, std::uint32_t max_polls = kTimeoutPolls)
{
    for (std::uint32_t i = 0; i < max_polls; ++i) {
        if (cond()) { return true; }
        for (volatile std::uint32_t k = 0; k < kPollSpacing; k = k + 1) {}
    }
    return false;
}

} // namespace

void I2c1::init()
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    (void)RCC->APB1ENR;

    // PB6 = SCL, PB7 = SDA: alternate function 4, open-drain, pull-up, high speed
    GPIOB->MODER = (GPIOB->MODER & ~(GPIO_MODER_MODER6 | GPIO_MODER_MODER7))
                 | GPIO_MODER_MODER6_1 | GPIO_MODER_MODER7_1;
    GPIOB->OTYPER |= GPIO_OTYPER_OT6 | GPIO_OTYPER_OT7;
    GPIOB->PUPDR = (GPIOB->PUPDR & ~(GPIO_PUPDR_PUPD6 | GPIO_PUPDR_PUPD7))
                 | GPIO_PUPDR_PUPD6_0 | GPIO_PUPDR_PUPD7_0;
    GPIOB->OSPEEDR |= GPIO_OSPEEDR_OSPEED6 | GPIO_OSPEEDR_OSPEED7;
    GPIOB->AFR[0] = (GPIOB->AFR[0] & ~(GPIO_AFRL_AFSEL6 | GPIO_AFRL_AFSEL7))
                  | (kAf4I2c << GPIO_AFRL_AFSEL6_Pos) | (kAf4I2c << GPIO_AFRL_AFSEL7_Pos);

    // Reset the peripheral, then configure 400 kHz fast mode
    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0;
    I2C1->CR2 = kApb1MHz;                                    // peripheral clock in MHz
    I2C1->CCR = I2C_CCR_FS | (kApb1MHz * 1'000'000U / (3U * 400'000U));   // Tlow/Thigh = 2 (DUTY=0)
    I2C1->TRISE = (kApb1MHz * 300U) / 1000U + 1U;            // max 300 ns rise time in fast mode
    I2C1->CR1 = I2C_CR1_PE;
}

Status I2c1::fail(Status s)
{
    ++errors_;
    I2C1->SR1 &= ~I2C_SR1_AF;   // clear "acknowledge failure"
    stop();
    return s;
}

void I2c1::stop()
{
    I2C1->CR1 |= I2C_CR1_STOP;
    wait_until([] { return (I2C1->CR1 & I2C_CR1_STOP) == 0; }, kStopClearPolls);
}

// START + address. Returns Nack if no device answers at that address.
Status I2c1::start(std::uint8_t addr, bool reading)
{
    I2C1->CR1 |= I2C_CR1_START;
    if (!wait_until([] { return (I2C1->SR1 & I2C_SR1_SB) != 0; })) {
        return Status::Timeout;
    }
    I2C1->DR = static_cast<std::uint8_t>((addr << 1) | (reading ? 1U : 0U));
    if (!wait_until([] { return (I2C1->SR1 & (I2C_SR1_ADDR | I2C_SR1_AF)) != 0; })) {
        return Status::Timeout;
    }
    if (I2C1->SR1 & I2C_SR1_AF) {
        return Status::Nack;
    }
    return Status::Ok;   // ADDR is still set: the caller clears it (timing matters for reads)
}

Status I2c1::send_bytes(const std::uint8_t* data, std::size_t len)
{
    (void)I2C1->SR1;   // reading SR1 then SR2 clears ADDR
    (void)I2C1->SR2;
    for (std::size_t i = 0; i < len; ++i) {
        if (!wait_until([] { return (I2C1->SR1 & (I2C_SR1_TXE | I2C_SR1_AF)) != 0; })) {
            return Status::Timeout;
        }
        if (I2C1->SR1 & I2C_SR1_AF) {
            return Status::Nack;
        }
        I2C1->DR = data[i];
    }
    if (len > 0 && !wait_until([] { return (I2C1->SR1 & I2C_SR1_BTF) != 0; })) {
        return Status::Timeout;   // wait until the last byte has really gone out
    }
    return Status::Ok;
}

// Receive len bytes using the master-receiver sequences from the STM32F4 reference manual
// (RM0090, section 27.3.3). The last bytes need special handling so the controller sends NACK
// and STOP at exactly the right moment; BTF ("byte transfer finished") means one byte is in DR and
// the next is waiting in the shift register, which gives the firmware time to set them up.
Status I2c1::receive_bytes(std::uint8_t* data, std::size_t len)
{
    auto wait_rxne = [] { return wait_until([] { return (I2C1->SR1 & I2C_SR1_RXNE) != 0; }); };
    auto wait_btf = [] { return wait_until([] { return (I2C1->SR1 & I2C_SR1_BTF) != 0; }); };
    auto clear_addr = [] { (void)I2C1->SR1; (void)I2C1->SR2; };
    auto read_dr = [] { return static_cast<std::uint8_t>(I2C1->DR); };

    if (len == 1) {
        I2C1->CR1 &= ~I2C_CR1_ACK;          // NACK the only byte
        clear_addr();
        I2C1->CR1 |= I2C_CR1_STOP;
        if (!wait_rxne()) { return Status::Timeout; }
        data[0] = read_dr();
    } else if (len == 2) {
        I2C1->CR1 |= I2C_CR1_POS | I2C_CR1_ACK;   // POS: the NACK applies to the *next* byte
        clear_addr();
        I2C1->CR1 &= ~I2C_CR1_ACK;
        if (!wait_btf()) { I2C1->CR1 &= ~I2C_CR1_POS; return Status::Timeout; }
        I2C1->CR1 |= I2C_CR1_STOP;
        data[0] = read_dr();
        data[1] = read_dr();
        I2C1->CR1 &= ~I2C_CR1_POS;
    } else {
        I2C1->CR1 |= I2C_CR1_ACK;
        clear_addr();
        std::size_t i = 0;
        for (; i < len - 3; ++i) {           // all but the last three bytes: plain ACKed reads
            if (!wait_rxne()) { return Status::Timeout; }
            data[i] = read_dr();
        }
        // Three bytes left: byte N-2 in DR, N-1 arriving in the shift register
        if (!wait_btf()) { return Status::Timeout; }
        I2C1->CR1 &= ~I2C_CR1_ACK;          // NACK the final byte
        data[i++] = read_dr();               // N-2
        if (!wait_btf()) { return Status::Timeout; }
        I2C1->CR1 |= I2C_CR1_STOP;
        data[i++] = read_dr();               // N-1
        if (!wait_rxne()) { return Status::Timeout; }
        data[i] = read_dr();                 // N
    }
    // Real hardware clears STOP by itself once the stop condition is on the bus. Newer Renode
    // versions of the STM32 I2C model don't after a single-byte read: they wait for STOP to be
    // written a second time. If STOP were left set, the next transaction's START write would carry
    // it too and be ignored. So if STOP is still set after a short wait, write it again.
    // On real hardware and on Renode 1.16.1 STOP is already clear, so this branch never runs.
    if (!wait_until([] { return (I2C1->CR1 & I2C_CR1_STOP) == 0; }, kStopClearPolls)) {
        I2C1->CR1 |= I2C_CR1_STOP;
        wait_until([] { return (I2C1->CR1 & I2C_CR1_STOP) == 0; }, kStopClearPolls);
    }
    return Status::Ok;
}

Status I2c1::write(std::uint8_t addr, const std::uint8_t* data, std::size_t len)
{
    rtos::LockGuard lock(mutex_);
    if (auto s = start(addr, false); s != Status::Ok) { return fail(s); }
    if (auto s = send_bytes(data, len); s != Status::Ok) { return fail(s); }
    stop();
    return Status::Ok;
}

Status I2c1::read(std::uint8_t addr, std::uint8_t* data, std::size_t len)
{
    if (len == 0) { return Status::Ok; }
    rtos::LockGuard lock(mutex_);
    if (auto s = start(addr, true); s != Status::Ok) { return fail(s); }
    if (auto s = receive_bytes(data, len); s != Status::Ok) { return fail(s); }
    return Status::Ok;
}

Status I2c1::write_read(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                        std::uint8_t* rx, std::size_t rx_len)
{
    rtos::LockGuard lock(mutex_);
    if (auto s = start(addr, false); s != Status::Ok) { return fail(s); }
    if (auto s = send_bytes(tx, tx_len); s != Status::Ok) { return fail(s); }
    if (rx_len == 0) { stop(); return Status::Ok; }
    // Repeated START (no STOP in between) so no other controller can grab the bus
    if (auto s = start(addr, true); s != Status::Ok) { return fail(s); }
    if (auto s = receive_bytes(rx, rx_len); s != Status::Ok) { return fail(s); }
    return Status::Ok;
}

} // namespace drivers

// Interrupt-build members: not used in the polling build
void drivers::I2c1::handle_event_irq() {}
void drivers::I2c1::handle_error_irq() {}
drivers::Status drivers::I2c1::transfer(std::uint8_t, const std::uint8_t*, std::size_t, std::uint8_t*, std::size_t)
{
    return Status::Error;
}
void drivers::I2c1::finish_write_phase() {}
void drivers::I2c1::complete(Status) {}
