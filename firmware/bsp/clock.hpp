#pragma once

namespace bsp {

// Runs the core at 168 MHz from the 8 MHz external crystal via the PLL.
// Bus clocks: AHB 168 MHz, APB1 42 MHz (USART2 lives here), APB2 84 MHz.
void clock_init_168mhz();

} // namespace bsp
