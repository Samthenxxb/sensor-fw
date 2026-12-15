# Working with Renode: what the simulator does differently, and how the project handles it

Renode 1.16.1 runs the unmodified firmware ELF on a model of the STM32F4 Discovery board. Along
the way the project ran into a dozen places where the model differs from the real chip or the
tooling misbehaves. Each one was found from a symptom, confirmed with a trace or a minimal test,
and then worked around in the least invasive place: the firmware only changes where the change is
also correct on real hardware.

| # | Symptom | Cause in the simulator | Workaround | Where |
|---|---|---|---|---|
| 1 | Temperature readings only in whole degrees | The HS3001 sensor model truncates its value | Switched to the LIS2DW12 accelerometer, which also suits a vibration filter better | `renode/platform.repl` |
| 2 | Renode crashed with `DivideByZeroException` when signal playback started | RESD playback rate follows the sensor's output data rate, which is 0 Hz until the firmware configures it | Write `CTRL1 = 0x94` (1600 Hz) to the model over I²C before starting playback | `renode/signal.resc` |
| 3 | Every register write after the first landed in the wrong register | The STM32F4 I²C controller model never ends a transaction (`FinishTransmission`) | A small C# subclass of the sensor model ends the previous transaction at the start of each write, as a real device does; Renode compiles it at start-up | `renode/LIS2DW12_Stm32F4Fix.cs` |
| 4 | Multi-byte reads returned one valid byte | The controller model returns one byte per read transaction | The driver reads registers one byte at a time, high-low-high, and retries a torn read (counted as `retries` in the stats line). Also valid on real hardware | `firmware/drivers/lis2dw12.cpp` |
| 5 | Renode's memory grew ~70 MB per simulated second | Two separate causes: the I²C model keeps memory on every status-register read (unpaced polling), and the first fix for #3, a Python write hook, ran a script on every write | Paced polling: one status check per ~1 µs, plenty for a ~22 µs byte at 400 kHz; the C# subclass replaced the Python hook | `firmware/drivers/i2c_polling.cpp` |
| 6 | Long captures ran out of memory | The UART *file* backend leaks | Capture tools use a TCP socket terminal instead | `tools/packets.py` |
| 7 | Interrupt-driven I²C was slow and lost samples | The model raises TXE with ITBUFEN cleared, keeps the IRQ line high after a transfer, and spaces interrupt-driven steps ~100 µs apart | Driver fixes that are also hardware-correct (end the write phase on TXE, disable the IRQ in the NVIC between transfers). Polling stays the default in simulation | `firmware/drivers/i2c.cpp`, `docs/tuning_phase8.md` |
| 8 | First RTOS tick ~100 ms late; captures are offset by 99 ms | SysTick starts counting down from `0xFFFFFF` instead of the reload value | The analysis tools search for the time offset that best fits the generated signal instead of assuming t = 0 | `tools/check_samples.py` |
| 9 | Cycle counts stayed at 0 | No DWT cycle counter in the model | `cycle_counter.hpp` falls back to SysTick; simulated timings are labelled as estimates | `firmware/bsp/cycle_counter.hpp` |
| 10 | The 1 MHz microsecond timer ran 8.4× slow (busy-waits and lock-wait timings in the bug demos) | TIM2's default input clock is 10 MHz, not the chip's 84 MHz | `timer2: frequency: 84000000` | `renode/platform.repl` |
| 11 | A bad function pointer ended in `Default_Handler` with no information | With the UsageFault handler disabled the model delivered exception 6 instead of escalating to HardFault | Enable MemManage/BusFault/UsageFault handlers and route all of them to one fault report (good practice on hardware anyway) | `firmware/bsp/fault.cpp` |
| 12 | I²C tests failed on a Renode nightly build | The nightly's I²C controller model behaves differently from 1.16.1 | Pinned Renode 1.16.1 everywhere (local setup and CI); the driver keeps a second-STOP fallback | `.github/workflows/ci.yml` |

Two smaller differences worth knowing when reading a debugging session:

- On an INVSTATE UsageFault the stacked PC is the call site in Renode; on silicon it is the (even)
  branch target. Either way the stacked LR leads to the faulty call.
- Simulated time is not cycle-accurate. CPU percentages and DSP cycle counts are good for
  comparisons between builds, not as absolute numbers for the real chip.

## Why Renode rather than QEMU

QEMU's STM32F4 machines model the CPU and a handful of peripherals, but offer nothing like an
STM32F4 I²C controller with a sensor model behind it. Renode models the whole Discovery board, ships sensor models that can play
back recorded or generated data (RESD files), has a Robot Framework test runner, and exposes a GDB
server, which together cover every part of this project without real hardware.
