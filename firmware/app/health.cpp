#include "app/health.hpp"
#include <cstdio>
#include <cstring>
#include "app/log.hpp"

namespace app {

namespace {
// Appends formatted text to a fixed buffer (keeps lines within the logger's limit)
template <std::size_t N, typename... Args>
void append(char (&buf)[N], const char* fmt, Args... args)
{
    const std::size_t used = std::strlen(buf);
    if (used < N) {
        std::snprintf(buf + used, N - used, fmt, args...);
    }
}
} // namespace

bool HealthMonitor::report(const QueueInfo* queues, std::size_t n_queues, std::uint32_t extra_drops)
{
    std::uint32_t total = 0;
    const UBaseType_t n = uxTaskGetSystemState(status_, kMaxTasks, &total);
    const std::uint32_t total_delta = total - prev_total_;
    prev_total_ = total;

    // Sort by task number (creation order) so the table doesn't jump around between reports
    for (UBaseType_t i = 1; i < n; ++i) {
        for (UBaseType_t j = i; j > 0 && status_[j - 1].xTaskNumber > status_[j].xTaskNumber; --j) {
            const TaskStatus_t tmp = status_[j];
            status_[j] = status_[j - 1];
            status_[j - 1] = tmp;
        }
    }

    bool ok = true;
    char warn[120] = "";

    for (UBaseType_t i = 0; i < n; ++i) {
        const TaskStatus_t& t = status_[i];
        const std::size_t num = t.xTaskNumber <= kMaxTasks ? t.xTaskNumber : 0;
        const std::uint32_t run_delta = t.ulRunTimeCounter - prev_runtime_[num];
        prev_runtime_[num] = t.ulRunTimeCounter;
        const std::uint32_t cpu_bp = total_delta ? static_cast<std::uint32_t>(
                                                       static_cast<std::uint64_t>(run_delta) * 10000U / total_delta)
                                                 : 0U;   // basis points: 1 bp = 0.01 %

        const auto size = static_cast<std::uint32_t>(t.pxEndOfStack - t.pxStackBase + 1);
        const auto free_words = static_cast<std::uint32_t>(t.usStackHighWaterMark);
        const std::uint32_t free_pct = free_words * 100U / size;

        log::printf("health: %-8s prio %lu cpu %3lu.%02lu%% stack %4lu/%4lu W used (%2lu%% free)\n",
                    t.pcTaskName, static_cast<unsigned long>(t.uxCurrentPriority),
                    static_cast<unsigned long>(cpu_bp / 100U), static_cast<unsigned long>(cpu_bp % 100U),
                    static_cast<unsigned long>(size - free_words), static_cast<unsigned long>(size),
                    static_cast<unsigned long>(free_pct));
        if (free_pct < limits_.min_stack_free_pct) {
            ok = false;
            append(warn, " stack:%s=%lu%%", t.pcTaskName, static_cast<unsigned long>(free_pct));
        }
    }

    char line[150] = "health: queues";
    for (std::size_t q = 0; q < n_queues; ++q) {
        const QueueInfo& qi = queues[q];
        append(line, " %s %u/%u", qi.name, static_cast<unsigned>(qi.peak), static_cast<unsigned>(qi.capacity));
        if (qi.peak * 100U > qi.capacity * limits_.max_queue_peak_pct || qi.overflows != 0) {
            ok = false;
            append(warn, " queue:%s=%u/%u", qi.name, static_cast<unsigned>(qi.peak), static_cast<unsigned>(qi.capacity));
        }
    }
    const std::size_t heap_min = xPortGetMinimumEverFreeHeapSize();
    const std::size_t heap_pct = heap_min * 100U / configTOTAL_HEAP_SIZE;
    append(line, " | heap min free %u B (%u%%)", static_cast<unsigned>(heap_min), static_cast<unsigned>(heap_pct));
    log::printf("%s\n", line);
    if (heap_pct < limits_.min_heap_free_pct) {
        ok = false;
        append(warn, " heap=%u%%", static_cast<unsigned>(heap_pct));
    }
    if (extra_drops != 0) {
        ok = false;
        append(warn, " drops=%lu", static_cast<unsigned long>(extra_drops));
    }

    if (ok) {
        log::printf("health: OK (stacks >= %lu%% free, queues <= %lu%% full, heap >= %lu%% free, no drops)\n",
                    static_cast<unsigned long>(limits_.min_stack_free_pct),
                    static_cast<unsigned long>(limits_.max_queue_peak_pct),
                    static_cast<unsigned long>(limits_.min_heap_free_pct));
    } else {
        log::printf("health: WARN%s\n", warn);
    }
    return ok;
}

} // namespace app
