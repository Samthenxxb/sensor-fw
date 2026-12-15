#include "bsp/led.hpp"
#include "stm32f4xx.h"

namespace bsp {

void led_init()
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIODEN;
    (void)RCC->AHB1ENR;                                    // short delay after enabling a clock
    GPIOD->MODER = (GPIOD->MODER & ~GPIO_MODER_MODER12) | GPIO_MODER_MODER12_0;   // output
}

void led_toggle()
{
    GPIOD->ODR ^= GPIO_ODR_OD12;
}

} // namespace bsp
