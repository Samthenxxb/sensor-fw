#pragma once
#include <cstddef>
#include <cstdint>
#include "FreeRTOS.h"
#include "task.h"

namespace app {

// A queue's measured high-water mark, for the health report
struct QueueInfo {
    const char* name;
    std::size_t peak;
    std::size_t capacity;
    std::uint32_t overflows;
};

// Targets the system must meet. Checked on every report; any miss is printed as a warning.
struct HealthLimits {
    std::uint32_t min_stack_free_pct = 25;   // every task keeps at least this much stack unused
    std::uint32_t max_queue_peak_pct = 50;   // no queue ever more than half full
    std::uint32_t min_heap_free_pct = 25;    // lowest-ever free heap
};

// Measures every task (including FreeRTOS's own idle and timer tasks) and prints:
//   health: <name> prio <p> cpu <x.xx>% stack <used>/<size> W (<free>% free)   one line per task
//   health: queues <name> <peak>/<capacity> ... | heap min free <n> B (<x>%)
//   health: OK                                    or   health: WARN <what is outside the limits>
// CPU percentages cover the time since the previous report. They come from FreeRTOS run-time
// statistics (TIM2 at 1 MHz); interrupt time is counted to whichever task was interrupted.
class HealthMonitor {
public:
    explicit HealthMonitor(HealthLimits limits = {}) : limits_(limits) {}

    // Returns true if everything is within limits. extra_drops: samples/blocks/packets dropped
    // anywhere in the pipeline (must be 0).
    bool report(const QueueInfo* queues, std::size_t n_queues, std::uint32_t extra_drops);

private:
    static constexpr std::size_t kMaxTasks = 12;

    HealthLimits limits_;
    TaskStatus_t status_[kMaxTasks] = {};
    std::uint32_t prev_runtime_[kMaxTasks + 1] = {};   // indexed by FreeRTOS task number
    std::uint32_t prev_total_ = 0;
};

} // namespace app
