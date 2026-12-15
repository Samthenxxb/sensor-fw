#include "drivers/uart.hpp"
#include "stm32f4xx.h"

namespace drivers {

namespace {
constexpr std::uint32_t kApb1ClockHz = 42'000'000U;   // set by bsp::clock_init_168mhz()
constexpr std::uint32_t kAf7Usart = 7U;
}

void Uart2::init(std::uint32_t baud)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    (void)RCC->APB1ENR;

    // PA2 and PA3 in alternate-function mode, AF7 = USART2
    GPIOA->MODER = (GPIOA->MODER & ~(GPIO_MODER_MODER2 | GPIO_MODER_MODER3))
                 | GPIO_MODER_MODER2_1 | GPIO_MODER_MODER3_1;
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~(GPIO_AFRL_AFSEL2 | GPIO_AFRL_AFSEL3))
                  | (kAf7Usart << GPIO_AFRL_AFSEL2_Pos) | (kAf7Usart << GPIO_AFRL_AFSEL3_Pos);

    USART2->BRR = (kApb1ClockHz + baud / 2U) / baud;     // rounded divider (oversampling by 16)
    USART2->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

void Uart2::write(char c)
{
    while ((USART2->SR & USART_SR_TXE) == 0) {}
    USART2->DR = static_cast<std::uint8_t>(c);
}

void Uart2::write(const char* s)
{
    while (*s != '\0') {
        if (*s == '\n') {
            write('\r');   // terminals expect CR+LF
        }
        write(*s++);
    }
}

void Uart2::write(const std::uint8_t* data, std::size_t len)
{
    for (std::size_t i = 0; i < len; ++i) {
        write(static_cast<char>(data[i]));
    }
}

} // namespace drivers
