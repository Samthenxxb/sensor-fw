#include "bsp/runtime_timer.hpp"
#include "stm32f4xx.h"

extern "C" void bsp_runtime_timer_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    (void)RCC->APB1ENR;
    TIM2->CR1 = 0;
    TIM2->PSC = 84U - 1U;          // 84 MHz timer clock / 84 = 1 MHz (1 count per microsecond)
    TIM2->ARR = 0xFFFFFFFFU;       // count the full 32-bit range
    TIM2->CNT = 0;
    TIM2->EGR = TIM_EGR_UG;        // load the prescaler now
    TIM2->CR1 = TIM_CR1_CEN;
}

extern "C" std::uint32_t bsp_runtime_timer_now(void)
{
    return TIM2->CNT;
}
