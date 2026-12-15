#include "bsp/systick.hpp"
#include "stm32f4xx.h"

namespace {
volatile std::uint32_t g_ms = 0;
}

extern "C" void SysTick_Handler()
{
    g_ms = g_ms + 1;
}

namespace bsp {

void systick_init()
{
    SysTick_Config(SystemCoreClock / 1000U);   // one interrupt per millisecond
}

std::uint32_t millis()
{
    return g_ms;
}

void delay_ms(std::uint32_t ms)
{
    const std::uint32_t start = g_ms;
    while ((g_ms - start) < ms) {
        __WFI();   // sleep until the next interrupt
    }
}

} // namespace bsp
