// Interrupt-driven implementation of drivers::I2c1, built with -DFW_I2C_IRQ=ON (see i2c.hpp).
//
// The calling task sets up a transfer, enables the I2C interrupts, generates START and sleeps on
// a task notification. Each step of the transfer raises an event interrupt:
//
//   SB    START is on the bus            -> send the address (+ read/write bit)
//   ADDR  the device acknowledged it     -> set up ACK/NACK for the data, clear ADDR
//   TXE   ready for the next byte        -> send it; once the last byte has moved to the shift
//                                           register, request a repeated START (read phase) or
//                                           STOP, which the hardware generates after that byte
//   RXNE  a byte arrived                 -> store it; before the last one, NACK + STOP
//
// The error interrupt catches a missing acknowledge (AF: no device, or it refused) and bus
// faults. Either way the ISR finishes the transfer and wakes the task with vTaskNotifyGiveFromISR.
//
// Two details keep interrupt counts minimal (and work around Renode 1.16.1's I2C model, which keeps
// raising TXE even with ITBUFEN cleared, and keeps its interrupt line raised after a transfer):
//   - the write phase ends on the first TXE after the last byte, not on BTF, so there is no
//     window in which TXE could repeat;
//   - when a transfer completes, the I2C interrupts are disabled in the NVIC too, and re-armed
//     (pending state cleared) at the start of the next transfer.
#include "drivers/i2c.hpp"
#include "stm32f4xx.h"

namespace drivers {

namespace {

constexpr std::uint32_t kApb1MHz = 42;           // APB1 clock set by bsp::clock_init_168mhz()
constexpr std::uint32_t kAf4I2c = 4;
constexpr std::uint32_t kIrqPriority = 6;        // must be >= configMAX_SYSCALL priority (5): uses FreeRTOS APIs
constexpr TickType_t kTransferTimeout = pdMS_TO_TICKS(3);   // a transfer takes ~0.1 ms at 400 kHz
constexpr std::uint32_t kIrqEnables = I2C_CR2_ITEVTEN | I2C_CR2_ITERREN | I2C_CR2_ITBUFEN;

I2c1* g_instance = nullptr;

// Short paced wait for a flag (used only between transfers, never while a byte is on the wire)
template <typename Cond>
bool wait_briefly(Cond cond)
{
    for (std::uint32_t i = 0; i < 200; ++i) {
        if (cond()) { return true; }
        for (volatile std::uint32_t k = 0; k < 20; k = k + 1) {}
    }
    return false;
}

} // namespace

void I2c1::init()
{
    g_instance = this;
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

    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0;
    I2C1->CR2 = kApb1MHz;                                    // interrupts stay off until a transfer
    I2C1->CCR = I2C_CCR_FS | (kApb1MHz * 1'000'000U / (3U * 400'000U));
    I2C1->TRISE = (kApb1MHz * 300U) / 1000U + 1U;
    I2C1->CR1 = I2C_CR1_PE;

    NVIC_SetPriority(I2C1_EV_IRQn, kIrqPriority);
    NVIC_SetPriority(I2C1_ER_IRQn, kIrqPriority);   // enabled per transfer, in transfer()
}

Status I2c1::write(std::uint8_t addr, const std::uint8_t* data, std::size_t len)
{
    return transfer(addr, data, len, nullptr, 0);
}

Status I2c1::read(std::uint8_t addr, std::uint8_t* data, std::size_t len)
{
    return len == 0 ? Status::Ok : transfer(addr, nullptr, 0, data, len);
}

Status I2c1::write_read(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                        std::uint8_t* rx, std::size_t rx_len)
{
    return transfer(addr, tx, tx_len, rx, rx_len);
}

Status I2c1::transfer(std::uint8_t addr, const std::uint8_t* tx, std::size_t tx_len,
                      std::uint8_t* rx, std::size_t rx_len)
{
    rtos::LockGuard lock(mutex_);

    // The previous transfer's STOP must be finished before a new START
    wait_briefly([] { return (I2C1->CR1 & I2C_CR1_STOP) == 0; });

    xfer_.addr = addr;
    xfer_.tx = tx;
    xfer_.tx_len = tx_len;
    xfer_.rx = rx;
    xfer_.rx_len = rx_len;
    xfer_.index = 0;
    xfer_.reading = (tx_len == 0 && rx_len > 0);   // a pure read starts in the read phase
    xfer_.result = Status::Timeout;
    xfer_.waiter = xTaskGetCurrentTaskHandle();
    (void)ulTaskNotifyTake(pdTRUE, 0);              // clear any stale notification

    NVIC_ClearPendingIRQ(I2C1_EV_IRQn);
    NVIC_ClearPendingIRQ(I2C1_ER_IRQn);
    NVIC_EnableIRQ(I2C1_EV_IRQn);
    NVIC_EnableIRQ(I2C1_ER_IRQn);
    I2C1->CR2 |= I2C_CR2_ITEVTEN | I2C_CR2_ITERREN;
    I2C1->CR1 |= I2C_CR1_START;

    if (ulTaskNotifyTake(pdTRUE, kTransferTimeout) == 0) {
        // No answer at all: switch the interrupts off and release the bus
        NVIC_DisableIRQ(I2C1_EV_IRQn);
        NVIC_DisableIRQ(I2C1_ER_IRQn);
        I2C1->CR2 &= ~kIrqEnables;
        I2C1->CR1 |= I2C_CR1_STOP;
        ++errors_;
        return Status::Timeout;
    }
    if (xfer_.result != Status::Ok) {
        ++errors_;
    }
    return xfer_.result;
}

// Interrupt context ----------------------------------------------------------------------------

void I2c1::complete(Status s)
{
    I2C1->CR2 &= ~kIrqEnables;
    NVIC_DisableIRQ(I2C1_EV_IRQn);     // re-armed by the next transfer()
    NVIC_DisableIRQ(I2C1_ER_IRQn);
    xfer_.result = s;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(xfer_.waiter, &woken);
    portYIELD_FROM_ISR(woken);   // run the waiting task straight away if it outranks the current one
}

void I2c1::finish_write_phase()
{
    if (xfer_.rx_len > 0) {
        xfer_.reading = true;               // set first, so a still-pending BTF isn't handled twice
        xfer_.index = 0;
        I2C1->CR2 &= ~I2C_CR2_ITBUFEN;
        I2C1->CR1 |= I2C_CR1_START;         // repeated START: keep the bus for the read
    } else {
        I2C1->CR1 |= I2C_CR1_STOP;
        complete(Status::Ok);
    }
}

void I2c1::handle_event_irq()
{
    const std::uint32_t sr1 = I2C1->SR1;

    if (sr1 & I2C_SR1_SB) {                 // START done: send address + direction
        I2C1->DR = static_cast<std::uint8_t>((xfer_.addr << 1) | (xfer_.reading ? 1U : 0U));
        return;
    }

    if (sr1 & I2C_SR1_ADDR) {               // device acknowledged its address
        if (xfer_.reading) {
            if (xfer_.rx_len == 1) {
                I2C1->CR1 &= ~I2C_CR1_ACK;  // single byte: NACK must be set before ADDR is cleared
                (void)I2C1->SR2;            // clears ADDR (after the SR1 read above)
                I2C1->CR1 |= I2C_CR1_STOP;
            } else {
                I2C1->CR1 |= I2C_CR1_ACK;
                (void)I2C1->SR2;
            }
            I2C1->CR2 |= I2C_CR2_ITBUFEN;   // interrupt on each received byte (RXNE)
        } else {
            (void)I2C1->SR2;
            if (xfer_.tx_len == 0) {
                finish_write_phase();       // address-only write (e.g. a probe)
            } else {
                I2C1->CR2 |= I2C_CR2_ITBUFEN;   // interrupt when the data register is free (TXE)
            }
        }
        return;
    }

    if (!xfer_.reading) {
        if (sr1 & I2C_SR1_TXE) {
            if (xfer_.index < xfer_.tx_len) {
                I2C1->DR = xfer_.tx[xfer_.index];
                xfer_.index = xfer_.index + 1;
            } else {
                finish_write_phase();       // last byte is in the shift register: START/STOP follows it
            }
        }
        return;
    }

    if (sr1 & I2C_SR1_RXNE) {
        const std::size_t i = xfer_.index;
        xfer_.rx[i] = static_cast<std::uint8_t>(I2C1->DR);
        xfer_.index = i + 1;
        if (xfer_.rx_len - (i + 1) == 1) {   // the next byte is the last: NACK it and STOP after
            I2C1->CR1 &= ~I2C_CR1_ACK;
            I2C1->CR1 |= I2C_CR1_STOP;
        }
        if (i + 1 == xfer_.rx_len) {
            complete(Status::Ok);
        }
    }
}

void I2c1::handle_error_irq()
{
    const std::uint32_t sr1 = I2C1->SR1;
    I2C1->SR1 = ~(I2C_SR1_AF | I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_OVR) & 0xFFFFU;   // clear error flags
    I2C1->CR1 |= I2C_CR1_STOP;
    complete((sr1 & I2C_SR1_AF) ? Status::Nack : Status::Error);
}

// Polling-build helpers: not used here
Status I2c1::start(std::uint8_t, bool) { return Status::Error; }
Status I2c1::send_bytes(const std::uint8_t*, std::size_t) { return Status::Error; }
Status I2c1::receive_bytes(std::uint8_t*, std::size_t) { return Status::Error; }
void I2c1::stop() {}
Status I2c1::fail(Status s) { return s; }

} // namespace drivers

extern "C" void I2C1_EV_IRQHandler()
{
    if (drivers::g_instance != nullptr) {
        drivers::g_instance->handle_event_irq();
    }
}

extern "C" void I2C1_ER_IRQHandler()
{
    if (drivers::g_instance != nullptr) {
        drivers::g_instance->handle_error_irq();
    }
}
