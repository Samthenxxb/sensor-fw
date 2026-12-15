// Fault handlers: report where and why the CPU faulted, then stop.
//
// fault_handlers_enable() (called at boot) turns on the separate MemManage, BusFault and UsageFault
// exceptions. Without it they all escalate to HardFault and the reason is harder to read; Renode
// also raises UsageFault directly, so enabling them gives the same behaviour in both places.
// All four handlers share one report.
//
// On a fault the Cortex-M4 pushes r0-r3, r12, lr, pc and xpsr onto the stack that was in use
// (PSP inside a task, MSP inside an interrupt). The small assembly entry works out which stack
// that was and passes the frame to hard_fault_report(), which prints it with the fault status
// registers on the console. The stacked pc is the instruction that faulted; the stacked lr is
// (usually) where the faulting function was called from. Both are kept in g_fault for GDB:
//   (gdb) info symbol g_fault.pc      (gdb) list *g_fault.lr      (gdb) fault-info
//
// The fault handlers run at a fixed priority above all interrupts, so the polled console UART is
// safe to use here even if the system is otherwise broken.
#include <cstdint>
#include <cstdio>
#include "drivers/uart.hpp"
#include "stm32f4xx.h"

extern "C" {

struct FaultRecord {
    std::uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;   // as stacked by the CPU
    std::uint32_t cfsr;    // Configurable Fault Status (MemManage | BusFault | UsageFault bits)
    std::uint32_t hfsr;    // HardFault Status (FORCED = a lower-priority fault escalated)
    std::uint32_t mmfar;   // address that caused a MemManage fault (if MMARVALID)
    std::uint32_t bfar;    // address that caused a BusFault (if BFARVALID)
    std::uint32_t exc_return;
};

volatile FaultRecord g_fault;

__attribute__((used, noreturn)) void hard_fault_report(const std::uint32_t* frame, std::uint32_t exc_return)
{
    static const char* const kNames[] = {"?", "?", "?", "HardFault", "MemManage", "BusFault", "UsageFault"};
    const std::uint32_t exception = __get_IPSR() & 0x1FFU;
    g_fault.r0 = frame[0];
    g_fault.r1 = frame[1];
    g_fault.r2 = frame[2];
    g_fault.r3 = frame[3];
    g_fault.r12 = frame[4];
    g_fault.lr = frame[5];
    g_fault.pc = frame[6];
    g_fault.xpsr = frame[7];
    g_fault.cfsr = SCB->CFSR;
    g_fault.hfsr = SCB->HFSR;
    g_fault.mmfar = SCB->MMFAR;
    g_fault.bfar = SCB->BFAR;
    g_fault.exc_return = exc_return;

    char line[96];
    drivers::Uart2::write("\n!!! FAULT: ");
    drivers::Uart2::write(exception < 7 ? kNames[exception] : "?");
    drivers::Uart2::write("\n");
    std::snprintf(line, sizeof line, "!!! pc=%08lx lr=%08lx xpsr=%08lx (%s stack)\n",
                  static_cast<unsigned long>(g_fault.pc), static_cast<unsigned long>(g_fault.lr),
                  static_cast<unsigned long>(g_fault.xpsr), (exc_return & 0x4U) ? "task/PSP" : "interrupt/MSP");
    drivers::Uart2::write(line);
    std::snprintf(line, sizeof line, "!!! cfsr=%08lx hfsr=%08lx mmfar=%08lx bfar=%08lx\n",
                  static_cast<unsigned long>(g_fault.cfsr), static_cast<unsigned long>(g_fault.hfsr),
                  static_cast<unsigned long>(g_fault.mmfar), static_cast<unsigned long>(g_fault.bfar));
    drivers::Uart2::write(line);
    drivers::Uart2::write("!!! decode in GDB: info symbol g_fault.pc / list *g_fault.lr / fault-info\n");

    __disable_irq();
    for (;;) {}
}

// Entry: pick the stack the CPU pushed the frame onto (bit 2 of EXC_RETURN: 1 = PSP, 0 = MSP)
#define FAULT_ENTRY                \
    __asm volatile(                \
        "tst lr, #4            \n" \
        "ite eq                \n" \
        "mrseq r0, msp         \n" \
        "mrsne r0, psp         \n" \
        "mov r1, lr            \n" \
        "b hard_fault_report   \n")

__attribute__((naked)) void HardFault_Handler() { FAULT_ENTRY; }
__attribute__((naked)) void MemManage_Handler() { FAULT_ENTRY; }
__attribute__((naked)) void BusFault_Handler() { FAULT_ENTRY; }
__attribute__((naked)) void UsageFault_Handler() { FAULT_ENTRY; }

void fault_handlers_enable()
{
    SCB->SHCSR |= SCB_SHCSR_USGFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk | SCB_SHCSR_MEMFAULTENA_Msk;
}

} // extern "C"
