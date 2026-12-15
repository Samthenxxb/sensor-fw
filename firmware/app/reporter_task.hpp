#pragma once
#include <cstdint>
#include "app/dsp_task.hpp"
#include "rtos/task.hpp"

namespace app {

// Phase 6 stand-in for Thread 3: prints every Nth sample of each filtered block as
// "F,<t_ms>,<raw_g>,<filtered_g>" so tools/check_filter.py can verify the filter on the target.
// Phase 7 replaces this with binary UART packets with CRC.
class ReporterTask final : public rtos::Task<384> {
public:
    ReporterTask(FilteredQueue& in, std::uint32_t print_every, UBaseType_t priority)
        : Task("reporter", priority), in_(in), print_every_(print_every) {}

private:
    void run() override;

    FilteredQueue& in_;
    std::uint32_t print_every_;
    FilteredBlock block_{};
};

} // namespace app
