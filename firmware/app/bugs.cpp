// Deliberate bugs for the Phase 9 debugging lab. Only built when FW_BUG is set (see bugs.hpp).
// Each one is written the way it tends to appear in real code, with the mistake marked BUG.
#include "app/bugs.hpp"
#include <atomic>
#include <cstring>
#include "FreeRTOS.h"
#include "task.h"
#include "app/log.hpp"
#include "bsp/runtime_timer.hpp"
#include "rtos/mutex.hpp"
#include "rtos/semaphore.hpp"
#include "rtos/task.hpp"

namespace bugs {

namespace {

// Keeps the CPU busy for roughly us microseconds (stand-in for real work)
[[maybe_unused]] void busy_us(std::uint32_t us)
{
    const std::uint32_t start = bsp_runtime_timer_now();
    while (bsp_runtime_timer_now() - start < us) {}
}

} // namespace

// ================================================================================================
#if defined(FW_BUG_STACK_OVERFLOW)
// A "temporary" buffer on the stack that is bigger than the whole stats task stack (512 words).
__attribute__((noinline)) static void format_big_report()
{
    volatile char report[2048];   // BUG: 2 KB local in a task with a 2 KB stack
    for (auto& c : report) { c = 0x55; }
}

void on_stats_second(std::uint32_t seconds)
{
    if (seconds == 2) {
        format_big_report();
    }
}
void start() {}
void on_sample() {}
void on_dsp_block() {}
void on_uart_packet(bool) {}
#endif

// ================================================================================================
#if defined(FW_BUG_LEAK)
// The UART task keeps the last Stats packet so it could be re-sent on request.
static std::uint8_t* g_last_stats_copy = nullptr;

void on_uart_packet(bool is_stats)
{
    if (!is_stats) {
        return;
    }
    // BUG: the previous copy is never deleted before the pointer is overwritten.
    // Should be: delete[] g_last_stats_copy;
    g_last_stats_copy = new std::uint8_t[64];
    std::memset(g_last_stats_copy, 0, 64);
}
void start() {}
void on_sample() {}
void on_dsp_block() {}
void on_stats_second(std::uint32_t) {}
#endif

// ================================================================================================
#if defined(FW_BUG_DEADLOCK)
// Two pieces of shared state, each with its own mutex.
static rtos::Mutex g_cal_mutex{"cal_mutex"};   // calibration table
static rtos::Mutex g_cfg_mutex{"cfg_mutex"};   // link configuration

// DSP task: updates calibration, which also needs the link configuration
void on_dsp_block()
{
    g_cal_mutex.lock();
    vTaskDelay(1);            // some work in between (lets the other task run)
    g_cfg_mutex.lock();       // BUG: DSP takes cal -> cfg ...
    g_cfg_mutex.unlock();
    g_cal_mutex.unlock();
}

// UART task: applies link configuration, which also reads the calibration table
void on_uart_packet(bool)
{
    g_cfg_mutex.lock();
    vTaskDelay(1);
    g_cal_mutex.lock();       // BUG: ... while UART takes cfg -> cal. Opposite order = deadlock.
    g_cal_mutex.unlock();
    g_cfg_mutex.unlock();
}
void start() {}
void on_sample() {}
void on_stats_second(std::uint32_t) {}
#endif

// ================================================================================================
#if defined(FW_BUG_PRIORITY_INVERSION) || defined(FW_BUG_PRIORITY_INVERSION_FIXED)
// A shared log buffer in "flash", used by the high-priority DSP task and a low-priority logger.
#if defined(FW_BUG_PRIORITY_INVERSION)
// BUG: a binary semaphore used as a lock. It has no owner, so FreeRTOS can't boost the task
// holding it when a higher-priority task has to wait.
static rtos::BinarySemaphore g_log_lock{"log_lock", true};
static void lock_log() { g_log_lock.take(); }
static void unlock_log() { g_log_lock.give(); }
#else
// FIX: a mutex. Whoever holds it inherits the priority of the highest task waiting for it.
static rtos::Mutex g_log_lock{"log_lock"};
static void lock_log() { g_log_lock.lock(); }
static void unlock_log() { g_log_lock.unlock(); }
#endif

static std::atomic<std::uint32_t> g_max_wait_us{0};
static TaskHandle_t g_hog_handle = nullptr;

// Low priority (1): every 100 ms writes a log record, holding the lock for ~2 ms
class FlashLoggerTask final : public rtos::Task<256> {
public:
    FlashLoggerTask() : Task("flashlog", tskIDLE_PRIORITY + 1) {}
private:
    void run() override
    {
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(100));
            lock_log();
            xTaskNotifyGive(g_hog_handle);   // (the medium task happens to wake up now)
            busy_us(2000);                   // "write to flash"
            unlock_log();
        }
    }
};

// Medium priority (3): unrelated number crunching, 30 ms of CPU at a time
class HogTask final : public rtos::Task<256> {
public:
    HogTask() : Task("hog", tskIDLE_PRIORITY + 3) {}
private:
    void run() override
    {
        for (;;) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            busy_us(30000);
        }
    }
};

static FlashLoggerTask g_logger;
static HogTask g_hog;

void start()
{
    g_hog.start();
    g_hog_handle = g_hog.handle();
    g_logger.start();
}

// High priority (4): the DSP task appends each block's summary to the shared log
void on_dsp_block()
{
    const std::uint32_t t0 = bsp_runtime_timer_now();
    lock_log();
    const std::uint32_t waited = bsp_runtime_timer_now() - t0;
    unlock_log();
    if (waited > g_max_wait_us.load()) {
        g_max_wait_us.store(waited);
    }
}

void on_stats_second(std::uint32_t)
{
    const std::uint32_t w = g_max_wait_us.load();
    app::log::printf("bug: dsp waited up to %lu.%lu ms for log_lock (a block arrives every 64 ms; the raw queue holds 16 ms)\n",
                     static_cast<unsigned long>(w / 1000), static_cast<unsigned long>(w % 1000 / 100));
}
void on_sample() {}
void on_uart_packet(bool) {}
#endif

// ================================================================================================
#if defined(FW_BUG_RACE)
// A shared activity counter, bumped by the sampler for each sample and by the UART task for
// each packet (e.g. to blink an activity LED).
volatile std::uint32_t g_activity_count = 0;

static std::atomic<std::uint32_t> g_samples{0};
static std::atomic<std::uint32_t> g_packets{0};

void on_sample()
{
    g_samples.fetch_add(1);
    g_activity_count = g_activity_count + 1;   // sampler: priority 5, can interrupt the UART task
}

void on_uart_packet(bool)
{
    g_packets.fetch_add(1);
    // BUG: read-modify-write of shared data without protection. If the sampler runs between the
    // read and the write, its increment is overwritten and lost.
    const std::uint32_t count = g_activity_count;   // read
    busy_us(2500);                                  // work between read and write: longer than the
                                                    // 2 ms sample period, so the sampler always gets in
    g_activity_count = count + 1;                   // write
}

void on_stats_second(std::uint32_t)
{
    const std::uint32_t expected = g_samples.load() + g_packets.load();
    const std::uint32_t actual = g_activity_count;
    app::log::printf("bug: activity count %lu, expected %lu (%lu updates lost)\n",
                     static_cast<unsigned long>(actual), static_cast<unsigned long>(expected),
                     static_cast<unsigned long>(expected - actual));
}
void start() {}
void on_dsp_block() {}
#endif

// ================================================================================================
#if defined(FW_BUG_HARDFAULT)
// A table of handlers, one of which gets corrupted (as by a stray write).
static void handler_ok() { app::log::printf("bug: handler called\n"); }
using Handler = void (*)();
static volatile Handler g_handlers[2] = {handler_ok, handler_ok};

void on_stats_second(std::uint32_t seconds)
{
    if (seconds == 3) {
        // BUG: simulate a stray write that clears bit 0 of a function pointer. On Cortex-M
        // bit 0 must be 1 (Thumb state); jumping to an even address raises a UsageFault
        // (INVSTATE). With the UsageFault handler enabled (bsp/fault.cpp) it is reported as
        // a UsageFault; without it, it would escalate to a HardFault.
        g_handlers[1] = reinterpret_cast<Handler>(reinterpret_cast<std::uintptr_t>(g_handlers[1]) & ~1U);
    }
    g_handlers[seconds & 1U]();
}
void start() {}
void on_sample() {}
void on_dsp_block() {}
void on_uart_packet(bool) {}
#endif

} // namespace bugs
