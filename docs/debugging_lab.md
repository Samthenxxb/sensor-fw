# Debugging lab: six planted bugs, found with GDB

The firmware can be built with exactly one deliberate bug switched on (`-DFW_BUG=<name>`).
Each section below shows the symptom you see on the console, the GDB session that pins it down,
the root cause and the fix. The GDB output is copied from real sessions against Renode 1.16.1.

| Bug | Class | Symptom | GDB tool that finds it |
|---|---|---|---|
| `stack_overflow` | memory | `!!! STACK OVERFLOW in task: stats` | hook breakpoint, `rtos-tasks`, `$sp` vs `pxStack` |
| `leak` | memory | heap free falls 360 B every 5 s, then `!!! MALLOC FAILED` | `heap-info`, `heap-track`, `heap-blocks` |
| `deadlock` | sync | data link stops, raw queue 8/8, thousands of drops | `rtos-tasks`, `rtos-queues` |
| `priority_inversion` | sync | DSP waits ~20 ms for a 2 ms lock, drops | hardware watchpoint, `rtos-tasks` |
| `race` | sync | `activity count ... (N updates lost)`, ~16 more each second | conditional breakpoint |
| `hardfault` | crash | `!!! FAULT: UsageFault` | `fault-info` |

`priority_inversion_fixed` is the same scenario with the fix applied, for comparison.

## Setup

```bash
tools/bug.sh deadlock          # builds build/bug-deadlock, starts Renode with a GDB server on :3333
# second terminal:
gdb-multiarch build/bug-deadlock/firmware.elf -x tools/gdb/renode.gdb
(gdb) continue                 # Ctrl-C at any time to stop and look around
```

`tools/gdb/renode.gdb` connects, starts the simulation, loads the FreeRTOS helpers from
`tools/gdb/freertos.py` and sets breakpoints on every safety net: `vApplicationStackOverflowHook`,
`vApplicationMallocFailedHook`, `vAssertCalled` and `hard_fault_report`. If any of them fires, GDB
stops right there with the system intact.

Plain GDB only sees threads of execution as one CPU. The helpers read FreeRTOS's own data
structures (task control blocks, ready/delayed/suspended lists, the queue registry, heap_4's
block list) so the debugger can answer RTOS questions:

| Command | Answers |
|---|---|
| `rtos-tasks` | every task's state, priority (`4<-1` = inherited 4, base 1), stack high-water mark, and what it's blocked on, including which task holds a mutex |
| `rtos-queues` | every named queue/mutex/semaphore: fill level, holder, waiting tasks |
| `heap-info` | heap free now, lowest ever, allocations vs. frees |
| `heap-blocks` | every block still allocated, with its first bytes |
| `heap-track on` / `heap-report` | counts `pvPortMalloc`/`vPortFree` calls by calling function while the target runs |
| `fault-info` | the faulting pc and lr as file:line, and CFSR/HFSR decoded into words |
| `rtos-current`, `rtos-ticks` | running task, tick count |

---

## 1. Deadlock

**Symptom.** One packet goes out, then the data link stops. The console shows the raw queue full
and drops climbing:

```
health: WARN queue:raw=8/8 drops=2460
```

Nothing crashed and no hook fired: the scheduler is still happily running the idle task.

**GDB.** Stop it (Ctrl-C, or a breakpoint a few seconds in) and ask who is waiting for what:

```
(gdb) rtos-tasks
task       state              prio    stack used     waiting for
sampler    Delayed            5       159/256 W
dsp        Blocked (forever)  4       76/255 W       mutex "cfg_mutex" (held by uart)
uart       Blocked (forever)  4<-3    90/255 W       mutex "cal_mutex" (held by dsp)
blink      Delayed            2       28/128 W
stats      Running            1       297/512 W
IDLE       Ready              0       12/128 W
Tmr Svc    Blocked (forever)  7       28/255 W       data on queue "TmrQ"

(gdb) rtos-queues
name             type             items    holder     waiting
raw_samples      queue            8/8
cal_mutex        mutex            0/1      dsp        uart
cfg_mutex        mutex            0/1      uart       dsp
```

The cycle is right there: dsp holds `cal_mutex` and wants `cfg_mutex`; uart holds `cfg_mutex`
and wants `cal_mutex`. Both wait forever (`portMAX_DELAY`). The sampler keeps running, fills the
raw queue nobody empties, and every new sample is dropped. uart even shows `4<-3`: it inherited
dsp's priority because dsp is waiting for a mutex uart holds, which can't help here.

**Root cause.** `bugs.cpp` takes the two mutexes in opposite orders:
dsp does `cal` → `cfg`, uart does `cfg` → `cal`.

**Fix.** One global lock order (always `cal_mutex` before `cfg_mutex`), or one mutex for both.
Defensive extra: take locks with a timeout and `configASSERT` on failure, so a deadlock becomes
a loud assert instead of silence.

---

## 2. Priority inversion

**Symptom.** A 2 ms critical section shouldn't make anyone wait 20 ms:

```
bug: dsp waited up to 19.9 ms for log_lock (a block arrives every 64 ms; the raw queue holds 16 ms)
health: WARN ... drops=...
```

**GDB.** The moment to look at is when dsp starts waiting. A hardware watchpoint on the lock's
waiting-task count catches it, and one more tick lets the scheduler switch:

```
(gdb) watch -l ((struct QueueDefinition*)bugs::g_log_lock.handle_)->xTasksWaitingToReceive.uxNumberOfItems
(gdb) continue
(gdb) delete
(gdb) tbreak xTaskIncrementTick
(gdb) continue
(gdb) rtos-tasks
task       state              prio    stack used     waiting for
dsp        Blocked (forever)  4       76/255 W       semaphore "log_lock"
hog        Running            3       28/256 W
flashlog   Ready              1       40/255 W
...
(gdb) rtos-queues
log_lock         binary sem       0/1                 dsp
```

The highest-priority waiting task (dsp, 4) is stuck behind the lowest (flashlog, 1), which holds
the lock but can't run because an unrelated medium task (hog, 3) is burning 30 ms of CPU. Note
the empty holder column: a binary semaphore has no owner, so FreeRTOS has no one to boost.

**Fix.** Use a mutex (`-DFW_BUG=priority_inversion_fixed`). Stopping where the boosted holder
releases it (`tbreak xTaskPriorityDisinherit`):

```
task       state              prio    stack used     waiting for
dsp        Blocked (forever)  4       76/255 W       mutex "log_lock" (held by flashlog)
hog        Blocked (forever)  3       28/256 W       a task notification
flashlog   Running            4<-1    40/255 W
```

flashlog runs at dsp's priority (`4<-1`), hog can't preempt it, the lock comes back in ~2 ms:
`dsp waited up to 2.2 ms`, `health: OK`.

Rule: semaphores for signalling, mutexes for mutual exclusion.

---

## 3. Race condition (lost updates)

**Symptom.**

```
[   1003] bug: activity count 501, expected 517 (16 updates lost)
[   2003] bug: activity count 1001, expected 1034 (33 updates lost)
[   3003] bug: activity count 1501, expected 1550 (49 updates lost)
```

**GDB.** Two tasks write `g_activity_count`: the sampler (priority 5) does `++` per sample, the
uart task (priority 3) does read → work → write per packet. Stop uart just before its write:

```
(gdb) break bugs.cpp:204 if xTickCount >= 2000
(gdb) continue
204	    g_activity_count = count + 1;                   // write
(gdb) print count
$1 = 1000
(gdb) print g_activity_count
$2 = 1001
```

uart read 1000; while it was working the sampler preempted it and moved the counter to 1001.
uart is about to write 1001, which erases the sampler's update. Roughly one update is lost per data
packet, about 16 per second, and the total only grows.

To see every writer instead, a watchpoint with commands works too (slower in simulation):
`watch g_activity_count` then `commands` / `printf "%s\n", pxCurrentTCB->pcTaskName` / `continue` / `end`.

**Root cause.** A non-atomic read-modify-write on shared data. `volatile` doesn't help: it stops the
compiler caching the value but does nothing about another task running in between.

**Fix.** `std::atomic<uint32_t>` with `fetch_add` (Cortex-M4 has LDREX/STREX), or a critical
section (`taskENTER_CRITICAL`) around the read-modify-write, or keep the data owned by one task.

---

## 4. Memory leak

**Symptom.** The health report's heap line falls steadily:

```
[   5001] health: queues raw 1/8 filtered 1/4 | heap min free 3720 B (90%)
[  10001] health: queues raw 1/8 filtered 1/4 | heap min free 3360 B (82%)
[  15001] health: queues raw 1/8 filtered 1/4 | heap min free 3000 B (73%)
...                                     (below 25% free at ~45 s: health: WARN heap=...)
!!! MALLOC FAILED (FreeRTOS heap exhausted)                       (at ~56 s)
```

**GDB.**

```
(gdb) heap-info
heap size 4096 B | free now 3864 B | lowest ever 3864 B
allocations 4 | frees 1 | still allocated 3
(gdb) heap-track on
(gdb) continue                 # ~5 s, then Ctrl-C
(gdb) heap-report
pvPortMalloc calls: 5 | vPortFree calls: 0
      5 x   64 B  from bugs::on_uart_packet
(gdb) heap-blocks
  0x200037c8     64 B  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
  ...
  0x200039c0     64 B  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
8 allocated blocks, 576 B including 8-byte headers
```

After start-up the steady-state system should never allocate. Five allocations, zero frees, all
64 B, all from `bugs::on_uart_packet`, one per Stats packet (1 per second). The block walk shows
them piling up.

**Root cause.** `g_last_stats_copy = new uint8_t[64];` overwrites the previous pointer without
`delete[]`.

**Fix.** Allocate once, or use a static buffer (`static std::array<uint8_t, 64>`), or
`std::unique_ptr<uint8_t[]>` so the reassignment frees the old block. For embedded systems the
preferred answer is the first two: no heap after initialisation. The malloc-failed hook and
the heap health check are what turned this into a loud failure instead of a mystery a week later.

---

## 5. Stack overflow

**Symptom.**

```
!!! STACK OVERFLOW in task: stats
```

**GDB.** The hook breakpoint fires during a context switch:

```
Breakpoint 1, vApplicationStackOverflowHook (task_name=... "stats") at hooks.cpp:21
(gdb) bt
#0  vApplicationStackOverflowHook (task_name=... "stats")
#1  vTaskSwitchContext () at tasks.c:5259
#2  PendSV_Handler () at port.c:508
(gdb) rtos-tasks
stats      Delayed            1       512/512 W
```

The stats task used its whole stack (`512/512`, or `511/511` when FreeRTOS's 8-byte alignment of
the stack top costs one word, which depends on where the compiler placed the array). Overflow method 2 checks the 0xA5 fill pattern at the end of
the stack when the task is switched out, so the culprit function has already returned by then.
To catch it in the act, stop in the suspect and compare the stack pointer to the stack's bottom:

```
(gdb) break format_big_report
(gdb) continue
(gdb) next
(gdb) printf "sp=%p bottom=%p overrun %ld bytes\n", $sp, pxCurrentTCB->pxStack, \
        (long)((char*)pxCurrentTCB->pxStack - (char*)$sp)
sp=0x20000638 bottom=0x200006d4 overrun 156 bytes
```

The stack pointer is 156 bytes below the stack: the function's 2 KB local array ran into the
guard band below it (`rtos::Task` puts a guard band there and the TCB above the stack, so an
overflow damages neither the TCB nor another task).

**Root cause.** `char report[2048]` on a 2 KB task stack.

**Fix.** Make the buffer `static` or smaller; size stacks from the measured high-water mark
(`rtos-tasks`, or the health report) plus margin. `-fstack-usage` gives per-function frame sizes
at compile time.

---

## 6. HardFault (UsageFault)

**Symptom.**

```
!!! FAULT: UsageFault
pc=080020f4 lr=080020f7 xpsr=...
cfsr=00020000 hfsr=00000000 ...
```

**GDB.** The `hard_fault_report` breakpoint stops with the exception frame in hand:

```
Breakpoint 4, hard_fault_report (frame=0x20000dd8 <g_stats+1932>, exc_return=0xffffffed) at fault.cpp:36
(gdb) fault-info
faulting pc  0x080020f4  bugs::on_stats_second(unsigned long) + 16  [bugs.cpp:233]
return (lr)  0x080020f7  bugs::on_stats_second(unsigned long) + 18  [bugs.cpp:234]
CFSR 0x00020000  HFSR 0x00000000
  - INVSTATE: invalid execution state (branch to an address with bit 0 clear?)
```

`exc_return=0xffffffed` means the fault happened in a task (thread mode, process stack); the
frame address is inside the stats task's stack. INVSTATE on Cortex-M almost always means a
branch to an address with bit 0 clear: every code address must be odd (Thumb bit). The pc/lr
point at the indirect call `g_handlers[seconds & 1]()` in `on_stats_second`. (On real silicon the
stacked pc is the even target address; Renode reports the call site. Either way lr leads you there.)

```
(gdb) print bugs::g_handlers
$1 = {0x80020d5 <bugs::handler_ok()>, 0x80020d4 <bugs::handler_ok()>}
```

The second entry has lost its Thumb bit.

**Root cause.** A stray write corrupted a function pointer (simulated in `bugs.cpp`).

**Fix.** Find the writer: `watch -l g_handlers[1]` stops on the exact instruction that corrupts
it. Generally: keep function-pointer tables `const` (in flash), validate pointers before
calling, and consider the MPU to make such tables read-only.

Why the separate fault handlers matter: by default every fault escalates to HardFault (with
HFSR.FORCED) and, without handlers, lands in `Default_Handler`, an infinite loop with no
information. `fault_handlers_enable()` turns on the MemManage/BusFault/UsageFault vectors and
`bsp/fault.cpp` records the stacked registers before halting, so the console and GDB both say what
happened and where.

---

## Takeaways

- Most RTOS bugs don't crash: they stall. A health monitor (queue fill, drops, stack and heap
  margins) turns a stall into a visible symptom; the RTOS-aware view in GDB explains it.
- Every safety net (stack overflow hook, malloc-failed hook, `configASSERT`, fault handlers)
  should stop in the debugger *and* print something without one.
- Hardware watchpoints are cheap even in simulation; use them to catch the moment state changes.
