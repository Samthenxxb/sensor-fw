#pragma once
#include <atomic>
#include <cstdint>
#include "app/sampler_task.hpp"
#include "rtos/task.hpp"

namespace app {

// Phase 5 stand-in for the DSP thread: consumes the raw samples, checks none went missing,
// and prints every Nth one as "S,<t_ms>,<value>" so tools/check_samples.py can compare them
// with the generated signal. Phase 6 replaces this with the IIR filter task.
class MonitorTask final : public rtos::Task<384> {
public:
    MonitorTask(RawSampleQueue& in, std::uint32_t print_every, UBaseType_t priority)
        : Task("monitor", priority), in_(in), print_every_(print_every) {}

    std::uint32_t received() const { return received_.load(std::memory_order_relaxed); }
    std::uint32_t gaps() const { return gaps_.load(std::memory_order_relaxed); }

private:
    void run() override;

    RawSampleQueue& in_;
    std::uint32_t print_every_;
    std::atomic<std::uint32_t> received_{0};
    std::atomic<std::uint32_t> gaps_{0};
};

} // namespace app
