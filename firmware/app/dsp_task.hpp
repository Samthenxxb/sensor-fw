#pragma once
#include <atomic>
#include <cstdint>
#include "app/sample.hpp"
#include "app/sampler_task.hpp"
#include "dsp/filter.hpp"
#include "rtos/queue.hpp"
#include "rtos/task.hpp"

namespace app {

constexpr std::size_t kFilteredQueueDepth = 4;   // 4 blocks = 256 ms of data
using FilteredQueue = rtos::Queue<FilteredBlock, kFilteredQueueDepth>;

// Thread 2: collects raw samples into blocks of kBlockSize, runs them through the IIR bandpass
// filter, and passes each block (raw + filtered) on to the UART thread.
class DspTask final : public rtos::Task<256> {
public:
    DspTask(RawSampleQueue& in, FilteredQueue& out, dsp::IFilter& filter, UBaseType_t priority)
        : Task("dsp", priority), in_(in), out_(out), filter_(filter) {}

    std::uint32_t blocks() const { return blocks_.load(std::memory_order_relaxed); }
    std::uint32_t gaps() const { return gaps_.load(std::memory_order_relaxed); }
    std::uint32_t dropped_blocks() const { return dropped_.load(std::memory_order_relaxed); }
    std::uint32_t last_cycles() const { return last_cycles_.load(std::memory_order_relaxed); }
    std::uint32_t max_cycles() const { return max_cycles_.load(std::memory_order_relaxed); }

private:
    void run() override;

    RawSampleQueue& in_;
    FilteredQueue& out_;
    dsp::IFilter& filter_;
    FilteredBlock block_{};   // being filled; a member so it doesn't use the task's stack

    std::atomic<std::uint32_t> blocks_{0};
    std::atomic<std::uint32_t> gaps_{0};
    std::atomic<std::uint32_t> dropped_{0};
    std::atomic<std::uint32_t> last_cycles_{0};
    std::atomic<std::uint32_t> max_cycles_{0};
};

} // namespace app
