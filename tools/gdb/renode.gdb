# Terminal debugging helper for Renode.
# Usage (Renode must already be running renode/run.resc, not yet started):
#   gdb-multiarch build/target/firmware.elf -x tools/gdb/renode.gdb
# Then type "continue" (or "c"). Press Ctrl-C at any time to stop the target and look around.

set pagination off
set confirm off
set print pretty on

target remote :3333
monitor start

# FreeRTOS-aware commands: rtos-tasks, rtos-queues, heap-info, heap-blocks, heap-track,
# heap-report, fault-info (see tools/gdb/freertos.py)
source tools/gdb/freertos.py

# Stop immediately if any safety hook or fault handler runs
break vApplicationStackOverflowHook
break vApplicationMallocFailedHook
break vAssertCalled
break hard_fault_report

# ---- Small helpers that need no Python ----

define rtos-current
  printf "Running task: %s (priority %lu)\n", pxCurrentTCB->pcTaskName, pxCurrentTCB->uxPriority
end
document rtos-current
Show which FreeRTOS task is currently running.
end

define rtos-ticks
  printf "Tick count: %lu ms\n", xTickCount
end
document rtos-ticks
Show the FreeRTOS tick counter (1 tick = 1 ms).
end
