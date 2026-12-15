#pragma once
#include <cstdint>
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx.h"

namespace bsp {

// Counts CPU clock cycles (168 per microsecond at 168 MHz), to measure how long code takes.
//
// Normally this is the Cortex-M4's DWT cycle counter. Renode doesn't model DWT (it always reads 0),
// so if the counter doesn't move, cycles() falls back to the SysTick timer: tick count x reload
// value + how far the current tick has counted down. In Renode, time comes from executed
// instructions, so treat simulated timings as estimates; on real hardware DWT is exact.
namespace detail {
inline bool g_dwt_works = false;
}

inline void cycle_counter_init()
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    const std::uint32_t before = DWT->CYCCNT;
    for (volatile int i = 0; i < 100; i = i + 1) {}
    detail::g_dwt_works = DWT->CYCCNT != before;
}

inline bool cycle_counter_is_dwt() { return detail::g_dwt_works; }

inline std::uint32_t cycles()
{
    if (detail::g_dwt_works) {
        return DWT->CYCCNT;
    }
    // SysTick counts down from LOAD to 0 once per RTOS tick. Read tick count and counter until
    // a tick boundary didn't happen in between, so the two belong together.
    const std::uint32_t reload = SysTick->LOAD + 1U;
    TickType_t t1;
    TickType_t t2;
    std::uint32_t val;
    do {
        t1 = xTaskGetTickCount();
        val = SysTick->VAL;
        t2 = xTaskGetTickCount();
    } while (t1 != t2);
    return static_cast<std::uint32_t>(t1) * reload + (reload - 1U - val);
}

} // namespace bsp
