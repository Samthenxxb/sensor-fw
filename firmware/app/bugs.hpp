#pragma once
#include <cstdint>

// Deliberate bugs for the Phase 9 debugging lab (docs/debugging_lab.md), chosen at build time:
//
//   cmake --preset target -B build/bug -DFW_BUG=<name> && cmake --build build/bug
//
//   stack_overflow            a local buffer bigger than the stats task's stack
//   leak                      the UART task keeps a copy of each Stats packet and never frees it
//   deadlock                  the DSP and UART tasks take two mutexes in opposite orders
//   priority_inversion        a shared lock built from a binary semaphore (no priority inheritance)
//   priority_inversion_fixed  the same, with a mutex: the fix
//   race                      two tasks update a shared counter with an unprotected read-modify-write
//   hardfault                 a call through a corrupted function pointer
//   none (default)            all hooks compile to nothing
//
// The production tasks call these hooks at fixed points; all the buggy code lives in bugs.cpp.
namespace bugs {

#if defined(FW_BUG_ANY)
void start();                                  // before the scheduler: create extra demo tasks
void on_sample();                              // sampler, after each sample
void on_dsp_block();                           // DSP task, after each block is sent on
void on_uart_packet(bool is_stats);            // UART task, after each packet
void on_stats_second(std::uint32_t seconds);   // stats task, once a second (prints demo counters)
#else
inline void start() {}
inline void on_sample() {}
inline void on_dsp_block() {}
inline void on_uart_packet(bool) {}
inline void on_stats_second(std::uint32_t) {}
#endif

} // namespace bugs
