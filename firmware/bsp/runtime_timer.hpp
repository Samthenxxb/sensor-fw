#pragma once
#include <cstdint>

// 1 MHz free-running 32-bit counter on TIM2: the time base for FreeRTOS run-time statistics
// (how much CPU time each task uses). Called by FreeRTOS through portCONFIGURE_TIMER_FOR_RUN_TIME_STATS
// and portGET_RUN_TIME_COUNTER_VALUE in FreeRTOSConfig.h. Wraps after ~71 minutes; the health task
// only uses differences over 1-second intervals, which unsigned arithmetic handles across the wrap.
extern "C" {
void bsp_runtime_timer_init(void);
std::uint32_t bsp_runtime_timer_now(void);
}
