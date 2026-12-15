// The full pipeline:
//   Thread 1 (sampler): reads the accelerometer over I2C at 500 Hz         -> raw sample queue
//   Thread 2 (dsp):     IIR bandpass on blocks of 32 samples                -> filtered block queue
//   Thread 3 (uart):    binary packets with CRC-16 on USART3 (the data link), interrupt-driven
// USART2 stays a human-readable console for logs, stats and safety-hook messages.
#include <cstdint>
#include "FreeRTOS.h"
#include "task.h"
#include "app/log.hpp"
#include "app/dsp_task.hpp"
#include "app/bugs.hpp"
#include "app/format.hpp"
#include "app/health.hpp"
#include "app/sampler_task.hpp"
#include "app/uart_task.hpp"
#include "bsp/clock.hpp"
#include "bsp/cycle_counter.hpp"
#include "bsp/led.hpp"
#include "drivers/i2c.hpp"
#include "drivers/lis2dw12.hpp"
#include "drivers/uart.hpp"
#include "drivers/uart_link.hpp"
#include "drivers/uart_tx_irq.hpp"
#include "dsp/bandpass_coeffs.hpp"
#include "rtos/task.hpp"
#include "stm32f4xx.h"

namespace {

static_assert(dsp::bandpass::kSampleRateHz == 1000.0f / app::kSamplePeriodMs,
              "filter was designed for a different sample rate: rerun tools/design_filter.py");

// Task priorities: data flows downhill, so each stage can always keep up with the one before
constexpr UBaseType_t kPrioSampler  = tskIDLE_PRIORITY + 5;
constexpr UBaseType_t kPrioDsp      = tskIDLE_PRIORITY + 4;
constexpr UBaseType_t kPrioUart     = tskIDLE_PRIORITY + 3;
constexpr UBaseType_t kPrioBlink    = tskIDLE_PRIORITY + 2;
constexpr UBaseType_t kPrioStats    = tskIDLE_PRIORITY + 1;

constexpr std::uint32_t kDataLinkBaud = 115200;

drivers::Uart2Link g_uart_link;     // console
drivers::Uart3Tx g_data_link;       // binary packets
drivers::I2c1 g_i2c;
drivers::Lis2dw12 g_sensor{g_i2c};
app::RawSampleQueue g_raw_samples{"raw_samples"};
app::FilteredQueue g_filtered{"filtered_blocks"};
dsp::BiquadCascade<dsp::bandpass::kSections> g_bandpass{dsp::bandpass::kCoeffs};

app::SamplerTask g_sampler{g_sensor, g_raw_samples, app::kSamplePeriodMs, kPrioSampler};
app::DspTask g_dsp{g_raw_samples, g_filtered, g_bandpass, kPrioDsp};

// Everything a Stats packet reports apart from the UART task's own counters
void fill_stats(app::TelemetryStats& s)
{
    s.uptime_ms = xTaskGetTickCount();
    s.samples = g_sampler.samples();
    s.read_errors = g_sampler.read_errors();
    s.dropped_samples = g_sampler.dropped();
    s.gaps = g_dsp.gaps();
    s.dsp_blocks = g_dsp.blocks();
    s.dropped_blocks = g_dsp.dropped_blocks();
    s.dsp_max_cycles = g_dsp.max_cycles();
    s.heap_free = static_cast<std::uint32_t>(xPortGetFreeHeapSize());
    s.heap_min_free = static_cast<std::uint32_t>(xPortGetMinimumEverFreeHeapSize());
}

app::UartTask g_uart_task{g_filtered, g_data_link, fill_stats, kPrioUart};

// Heartbeat LED, 1 Hz blink
class BlinkTask final : public rtos::Task<128> {
public:
    BlinkTask() : Task("blink", kPrioBlink) {}

private:
    void run() override
    {
        TickType_t last_wake = xTaskGetTickCount();
        for (;;) {
            bsp::led_toggle();
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(500));
        }
    }
};
BlinkTask g_blink;

// Once a second: pipeline counters. Every 5 seconds: a full health report (per-task CPU and stack,
// queue high-water marks, heap) checked against the targets in app::HealthLimits.
class StatsTask final : public rtos::Task<512> {
public:
    StatsTask() : Task("stats", kPrioStats) {}

private:
    void run() override
    {
        TickType_t last_wake = xTaskGetTickCount();
        std::uint32_t last_samples = 0;
        std::uint32_t last_packets = 0;
        std::uint32_t seconds = 0;
        for (;;) {
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));
            const std::uint32_t samples = g_sampler.samples();
            app::log::printf("stats: samples %lu (+%lu/s) | read errors %lu (I2C %lu, retries %lu) | dropped %lu | gaps %lu | queue peak %lu/%u\n",
                             static_cast<unsigned long>(samples),
                             static_cast<unsigned long>(samples - last_samples),
                             static_cast<unsigned long>(g_sampler.read_errors()),
                             static_cast<unsigned long>(g_i2c.error_count()),
                             static_cast<unsigned long>(g_sensor.torn_read_retries()),
                             static_cast<unsigned long>(g_sampler.dropped()),
                             static_cast<unsigned long>(g_dsp.gaps()),
                             static_cast<unsigned long>(g_raw_samples.peak()),
                             static_cast<unsigned>(app::kRawQueueDepth));
            // DSP cost: cycles -> microseconds -> share of the 64 ms a block takes to arrive
            const std::uint32_t cyc = g_dsp.max_cycles();
            const std::uint32_t us = cyc / (SystemCoreClock / 1'000'000U);
            const std::uint32_t block_us = app::kBlockSize * app::kSamplePeriodMs * 1000U;
            const std::uint32_t basis_points = us * 10000U / block_us;   // 1 bp = 0.01 %
            app::log::printf("stats: dsp blocks %lu | dropped blocks %lu | cycles/block last %lu, max %lu = %lu us = %lu.%02lu%% of CPU (%s)\n",
                             static_cast<unsigned long>(g_dsp.blocks()),
                             static_cast<unsigned long>(g_dsp.dropped_blocks()),
                             static_cast<unsigned long>(g_dsp.last_cycles()),
                             static_cast<unsigned long>(cyc),
                             static_cast<unsigned long>(us),
                             static_cast<unsigned long>(basis_points / 100U),
                             static_cast<unsigned long>(basis_points % 100U),
                             bsp::cycle_counter_is_dwt() ? "DWT" : "SysTick estimate");
            char raw[16];
            char filt[16];
            app::format_g(raw, sizeof raw, g_uart_task.last_raw());
            app::format_g(filt, sizeof filt, g_uart_task.last_filtered());
            const std::uint32_t packets = g_uart_task.packets();
            app::log::printf("stats: tx packets %lu (+%lu/s) | tx dropped %lu | link bytes %lu | last raw %s g, filtered %s g\n",
                             static_cast<unsigned long>(packets),
                             static_cast<unsigned long>(packets - last_packets),
                             static_cast<unsigned long>(g_uart_task.dropped()),
                             static_cast<unsigned long>(g_data_link.bytes_sent()),
                             raw, filt);
            ++seconds;
            bugs::on_stats_second(seconds);   // Phase 9 debugging lab (no-op in normal builds)
            if (seconds % kHealthPeriodS == 0) {
                const app::QueueInfo queues[] = {
                    {"raw", g_raw_samples.peak(), g_raw_samples.capacity(), g_raw_samples.overflows()},
                    {"filtered", g_filtered.peak(), g_filtered.capacity(), g_filtered.overflows()},
                };
                // Any lost data anywhere in the pipeline counts against health
                const std::uint32_t losses = g_sampler.read_errors() + g_sampler.dropped() + g_dsp.gaps() +
                                             g_dsp.dropped_blocks() + g_uart_task.dropped();
                health_.report(queues, sizeof queues / sizeof queues[0], losses);
            }
            last_samples = samples;
            last_packets = packets;
        }
    }

    static constexpr std::uint32_t kHealthPeriodS = 5;
    app::HealthMonitor health_;
};
StatsTask g_stats;

} // namespace

extern "C" void fault_handlers_enable();   // bsp/fault.cpp

int main()
{
    fault_handlers_enable();
    bsp::clock_init_168mhz();
    bsp::led_init();
    drivers::Uart2::init(115200);
    app::log::init(g_uart_link);
    g_data_link.init(kDataLinkBaud);
    g_i2c.init();
    bsp::cycle_counter_init();

    // Self-check: C++ new/delete must go to the FreeRTOS heap (this also sets heap_4 up,
    // which otherwise happens on the first allocation, so the stats show its real size).
    // The pointer goes through a volatile variable: C++ lets compilers delete an unused
    // new/delete pair entirely (GCC 15 does), which would silently skip this check.
    static void* volatile g_heap_probe = nullptr;
    g_heap_probe = ::operator new(64);
    const std::size_t free_after_alloc = xPortGetFreeHeapSize();
    ::operator delete(g_heap_probe);
    const bool new_uses_rtos_heap = free_after_alloc > 0 && free_after_alloc < configTOTAL_HEAP_SIZE &&
                                    xPortGetFreeHeapSize() > free_after_alloc;
    configASSERT(new_uses_rtos_heap);

    drivers::Uart2::write("\n");
    app::log::printf("FreeRTOS %s on STM32F407 @ %lu MHz\n", tskKERNEL_VERSION_NUMBER,
                     static_cast<unsigned long>(SystemCoreClock / 1'000'000U));

    g_sampler.start();
    g_dsp.start();
    g_uart_task.start();
    bugs::start();   // Phase 9 debugging lab: extra tasks for some bugs (no-op in normal builds)
    g_blink.start();
    g_stats.start();
    vTaskStartScheduler();   // never returns unless the idle/timer tasks couldn't be created

    app::log::printf("!!! scheduler failed to start\n");
    for (;;) {}
}
