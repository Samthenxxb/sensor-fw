// FreeRTOS error hooks. Each one prints a message straight to the UART (no mutex,
// since the system may be broken) and then stops, so you can inspect it in GDB.
// Tip: in GDB run "break vApplicationStackOverflowHook" etc. to stop right here.
#include <cstdio>
#include "FreeRTOS.h"
#include "task.h"
#include "drivers/uart.hpp"
#include "stm32f4xx.h"

namespace {
[[noreturn]] void halt()
{
    __disable_irq();
    while (true) {}
}
} // namespace

extern "C" {

void vApplicationStackOverflowHook(TaskHandle_t /*task*/, char* task_name)
{
    drivers::Uart2::write("\n!!! STACK OVERFLOW in task: ");
    drivers::Uart2::write(task_name);
    drivers::Uart2::write("\n");
    halt();
}

void vApplicationMallocFailedHook()
{
    drivers::Uart2::write("\n!!! MALLOC FAILED (FreeRTOS heap exhausted)\n");
    halt();
}

void vAssertCalled(const char* file, int line)
{
    char msg[160];
    std::snprintf(msg, sizeof msg, "\n!!! ASSERT FAILED at %s:%d\n", file, line);
    drivers::Uart2::write(msg);
    halt();
}

} // extern "C"
