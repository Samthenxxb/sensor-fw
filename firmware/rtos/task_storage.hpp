#pragma once
#include "FreeRTOS.h"
#include "task.h"

namespace rtos {

// Memory for one statically allocated task, laid out so a stack overflow does the least damage:
//
//   higher addresses   [ tcb   ]  <- task control block sits ABOVE the stack, out of the overflow's path
//                      [ stack ]  <- grows downwards on Cortex-M
//   lower addresses    [ guard ]  <- 128-byte band that absorbs a small overflow
//
// Without the guard, an overflow writes straight into whatever object the linker placed below
// the stack, often another task's TCB, and the system crashes before FreeRTOS's overflow check
// (configCHECK_FOR_STACK_OVERFLOW = 2) gets a chance to report it.
template <uint32_t StackWords>
struct TaskStorage {
    static constexpr uint32_t kStackWords = StackWords;
    static constexpr uint32_t kGuardWords = 32;

    StackType_t guard[kGuardWords];
    StackType_t stack[StackWords];
    StaticTask_t tcb;

    TaskHandle_t create(TaskFunction_t fn, const char* name, UBaseType_t priority, void* arg = nullptr)
    {
        return xTaskCreateStatic(fn, name, StackWords, arg, priority, stack, &tcb);
    }
};

} // namespace rtos
