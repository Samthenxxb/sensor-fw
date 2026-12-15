#pragma once
#include <atomic>
#include <cstdint>
#include "app/sample.hpp"
#include "drivers/sensor.hpp"
#include "rtos/queue.hpp"
#include "rtos/task.hpp"

namespace app {

// Measured peak in Phase 8: 1 (the DSP task outranks everything but the sampler, so it empties the
// queue at once). 8 = 16 ms of slack keeps the peak far below the 50% limit.
constexpr std::size_t kRawQueueDepth = 8;
using RawSampleQueue = rtos::Queue<Sample, kRawQueueDepth>;

// Thread 1: reads the sensor at a fixed rate and pushes each reading into the raw-sample queue.
// Highest-priority application task, so the sampling rate stays steady. It never blocks on
// the queue: if the consumer falls behind, samples are dropped and counted.
class SamplerTask final : public rtos::Task<256> {
public:
    SamplerTask(drivers::ISensor& sensor, RawSampleQueue& out, std::uint32_t period_ms, UBaseType_t priority)
        : Task("sampler", priority), sensor_(sensor), out_(out), period_ms_(period_ms) {}

    std::uint32_t samples() const { return seq_.load(std::memory_order_relaxed); }
    std::uint32_t read_errors() const { return read_errors_.load(std::memory_order_relaxed); }
    std::uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    void run() override;

    drivers::ISensor& sensor_;
    RawSampleQueue& out_;
    std::uint32_t period_ms_;
    std::atomic<std::uint32_t> seq_{0};
    std::atomic<std::uint32_t> read_errors_{0};
    std::atomic<std::uint32_t> dropped_{0};
};

} // namespace app
