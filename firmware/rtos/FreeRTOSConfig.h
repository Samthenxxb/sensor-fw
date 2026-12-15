#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* FreeRTOS configuration for STM32F407 @ 168 MHz.
 * Full reference: https://www.freertos.org/a00110.html */

#if defined(__GNUC__) && !defined(__ASSEMBLER__)
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern uint32_t SystemCoreClock;
void vAssertCalled(const char* file, int line);
void bsp_runtime_timer_init(void);
uint32_t bsp_runtime_timer_now(void);
#ifdef __cplusplus
}
#endif
#endif

/* ---------- Scheduler ---------- */
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      (SystemCoreClock)
#define configTICK_RATE_HZ                      1000      /* 1 tick = 1 ms */
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                128       /* in words (4 bytes each) */
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TIME_SLICING                  1

/* ---------- Synchronisation primitives ---------- */
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   1
#define configQUEUE_REGISTRY_SIZE               8         /* lets debuggers show queue names */

/* ---------- Memory ---------- */
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configTOTAL_HEAP_SIZE                   (4 * 1024)    /* heap_4 pool: all objects are static, so only
                                                                 new/malloc use it (Phase 8 measured 80 B) */
#define configAPPLICATION_ALLOCATED_HEAP        0
#define configKERNEL_PROVIDED_STATIC_MEMORY     1         /* kernel supplies idle/timer task memory */

/* ---------- Debugging aids (kept on from day one) ---------- */
#define configCHECK_FOR_STACK_OVERFLOW          2         /* pattern check on every context switch */
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_TRACE_FACILITY                1         /* uxTaskGetSystemState(), task numbers */
#define configUSE_STATS_FORMATTING_FUNCTIONS    1         /* vTaskList() */
#define configRECORD_STACK_HIGH_ADDRESS         1         /* stack bounds visible in debugger */
#define configGENERATE_RUN_TIME_STATS           1         /* per-task CPU time, see bsp/runtime_timer.cpp */
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() bsp_runtime_timer_init()
#define portGET_RUN_TIME_COUNTER_VALUE()         bsp_runtime_timer_now()
#define configASSERT(x)  do { if ((x) == 0) { vAssertCalled(__FILE__, __LINE__); } } while (0)

/* ---------- Software timers ---------- */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                8
#define configTIMER_TASK_STACK_DEPTH            256

/* ---------- Cortex-M interrupt priorities ----------
 * STM32F4 implements 4 priority bits (0 = highest, 15 = lowest).
 * ISRs that call FreeRTOS "FromISR" APIs must have priority 5..15 (numerically >= 5). */
#define configPRIO_BITS                              4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY      15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5
#define configKERNEL_INTERRUPT_PRIORITY       (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY  (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

/* ---------- Optional API functions ---------- */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xSemaphoreGetMutexHolder        1

/* ---------- Map FreeRTOS port handlers to the CMSIS vector table names ---------- */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
