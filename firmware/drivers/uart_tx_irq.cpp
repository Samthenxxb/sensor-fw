#include "drivers/uart_tx_irq.hpp"
#include "stm32f4xx.h"

namespace drivers {

namespace {
constexpr std::uint32_t kApb1ClockHz = 42'000'000U;   // set by bsp::clock_init_168mhz()
constexpr std::uint32_t kAf7Usart = 7U;
Uart3Tx* g_instance = nullptr;                        // for the interrupt handler
} // namespace

void Uart3Tx::init(std::uint32_t baud)
{
    g_instance = this;
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART3EN;
    (void)RCC->APB1ENR;

    // PB10 (TX) and PB11 (RX): alternate function 7 = USART3
    GPIOB->MODER = (GPIOB->MODER & ~(GPIO_MODER_MODER10 | GPIO_MODER_MODER11))
                 | GPIO_MODER_MODER10_1 | GPIO_MODER_MODER11_1;
    GPIOB->AFR[1] = (GPIOB->AFR[1] & ~(GPIO_AFRH_AFSEL10 | GPIO_AFRH_AFSEL11))
                  | (kAf7Usart << GPIO_AFRH_AFSEL10_Pos) | (kAf7Usart << GPIO_AFRH_AFSEL11_Pos);

    USART3->BRR = (kApb1ClockHz + baud / 2U) / baud;
    USART3->CR1 = USART_CR1_UE | USART_CR1_TE;     // TXE interrupt is enabled only while there's data

    NVIC_SetPriority(USART3_IRQn, kIrqPriority);
    NVIC_EnableIRQ(USART3_IRQn);
}

std::size_t Uart3Tx::write(const std::uint8_t* data, std::size_t len)
{
    std::size_t n = 0;
    while (n < len && buf_.push(data[n])) {
        ++n;
    }
    if (n > 0) {
        // Start (or keep) the interrupt-driven transmission. If the ISR happens to switch the
        // interrupt off between our read and write of CR1, we just switch it back on: harmless.
        USART3->CR1 |= USART_CR1_TXEIE;
    }
    return n;
}

bool Uart3Tx::wait_for_space(std::size_t n, TickType_t timeout)
{
    if (n > kBufferSize) {
        return false;
    }
    const TickType_t start = xTaskGetTickCount();
    while (space() < n) {
        wanted_.store(n, std::memory_order_relaxed);
        waiter_.store(xTaskGetCurrentTaskHandle(), std::memory_order_release);
        if (space() >= n) {               // the ISR may have freed space just now
            waiter_.store(nullptr, std::memory_order_relaxed);
            break;
        }
        const TickType_t waited = xTaskGetTickCount() - start;
        if (waited >= timeout || ulTaskNotifyTake(pdTRUE, timeout - waited) == 0) {
            waiter_.store(nullptr, std::memory_order_relaxed);
            return space() >= n;
        }
    }
    return true;
}

void Uart3Tx::handle_interrupt()
{
    if ((USART3->SR & USART_SR_TXE) != 0 && (USART3->CR1 & USART_CR1_TXEIE) != 0) {
        std::uint8_t byte = 0;
        if (buf_.pop(byte)) {
            USART3->DR = byte;
            sent_.fetch_add(1, std::memory_order_relaxed);
        } else {
            USART3->CR1 &= ~USART_CR1_TXEIE;   // nothing left: stop interrupting
        }
    }

    // Wake a task waiting for buffer space, once enough is free
    BaseType_t woken = pdFALSE;
    TaskHandle_t waiter = waiter_.load(std::memory_order_acquire);
    if (waiter != nullptr && space() >= wanted_.load(std::memory_order_relaxed) &&
        waiter_.compare_exchange_strong(waiter, nullptr)) {
        vTaskNotifyGiveFromISR(waiter, &woken);
    }
    portYIELD_FROM_ISR(woken);   // switch straight to that task if it outranks the one we interrupted
}

} // namespace drivers

extern "C" void USART3_IRQHandler()
{
    if (drivers::g_instance != nullptr) {
        drivers::g_instance->handle_interrupt();
    }
}
