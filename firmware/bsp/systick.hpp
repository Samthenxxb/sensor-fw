#pragma once
#include <cstdint>

namespace bsp {

// 1 ms system tick. In Phase 3 FreeRTOS takes over SysTick and this module goes away.
void systick_init();
std::uint32_t millis();
void delay_ms(std::uint32_t ms);

} // namespace bsp
