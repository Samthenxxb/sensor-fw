# Phase 8: integration and tuning, from measurements

The firmware reports its own health every 5 seconds on the console (USART2):

```
health: sampler  prio 5 cpu  14.11% stack  159/ 255 W used (37% free)
health: dsp      prio 4 cpu   0.39% stack   74/ 256 W used (71% free)
health: uart     prio 3 cpu   0.39% stack   80/ 256 W used (68% free)
health: blink    prio 2 cpu   0.00% stack   28/ 127 W used (77% free)
health: stats    prio 1 cpu   0.05% stack  283/ 511 W used (44% free)
health: IDLE     prio 0 cpu  85.03% stack   12/ 128 W used (90% free)
health: Tmr Svc  prio 7 cpu   0.00% stack   28/ 255 W used (89% free)
health: queues raw 1/8 filtered 1/4 | heap min free 4016 B (98%)
health: OK (stacks >= 25% free, queues <= 50% full, heap >= 25% free, no drops)
```

- **CPU %** comes from FreeRTOS run-time statistics, timed by TIM2 at 1 MHz
  (`bsp/runtime_timer.cpp`). Interrupt time counts towards whichever task was interrupted.
- **Stack** is the high-water mark, the most stack the task has ever used, from
  `uxTaskGetSystemState()`.
- **Queues** show their high-water marks (`rtos::Queue::peak()`).
- The **verdict** checks the targets in `app::HealthLimits`. Any miss prints `health: WARN ...`
  naming what is out of range. A Renode test requires `health: OK`.

## Decisions made from the measurements

| Item | Before | Measured | After | Why |
|---|---|---|---|---|
| Raw sample queue | 64 entries | peak 1 | 8 entries | The DSP task outranks everything but the sampler, so it empties the queue at once. 8 entries = 16 ms of slack |
| Filtered block queue | 4 blocks | peak 1 | 4 blocks | Each block is 272 B. 4 keeps the peak at 25% |
| FreeRTOS heap | 32 KB | 80 B ever used | 4 KB | All RTOS objects are static, so only `new`/`malloc` use the heap |
| Sampler stack | 384 W | 161 W used | 256 W | Keeps 37% free |
| DSP / UART stacks | 512 W | 74 / 80 W used | 256 W | Keeps about 70% free |
| **Total RAM** | **54.3 KB** | | **22.4 KB** | |

All targets are still met after resizing. The 10-minute soak test (600 s simulated) still passes.

## CPU: polling vs. interrupt-driven I2C

The sampler was the only task using noticeable CPU. Almost all of that is waiting on I2C status
flags: about 18 bytes go over the bus per sample, 3 single-byte register reads in high-low-high
order.

| I2C driver | Sampler CPU | Time per sample read | Samples lost (Renode 1.16.1) |
|---|---|---|---|
| Polling (default) | 14–17% | ~0.34 ms | 0 |
| Interrupt-driven (`-DFW_I2C_IRQ=ON`) | ~3% | ~1.5 ms | about 1 in 3 |

The interrupt-driven driver (`drivers/i2c.cpp`) frees the CPU as intended. Its interrupt trace
showed two places where Renode 1.16.1's I2C model differs from the real peripheral:

- It keeps raising TXE interrupts with ITBUFEN cleared. That caused 139 interrupts per byte.
- It keeps the interrupt line raised after a transfer. That caused 150 empty interrupts.

Both have hardware-correct fixes in the driver:

- The write phase ends on the first TXE after the last byte.
- The I2C interrupts are disabled in the NVIC between transfers.

What remains is the model's timing. In interrupt mode it spaces each I2C step about 100 µs apart,
so a read takes about 1.5 ms. The sensor updates every 0.625 ms, so the high-low-high consistency
check keeps failing.

**Decision:** polling stays the default, because it meets the 500 Hz budget in the simulator and
every test runs against it. The interrupt-driven driver is kept for real hardware. There, a
400 kHz transfer should take about 0.1 ms. That is not verified without a board.

## Other Renode 1.16.1 findings along the way (Phase 7)

- The STM32F4 I2C model keeps memory on every status-register read. Unpaced polling grew Renode
  by about 70 MB per simulated second. The fix is paced polling (one check per ~1 µs).
- The UART *file* backend also leaks. The capture tools use TCP instead.
