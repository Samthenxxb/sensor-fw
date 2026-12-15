#include "app/monitor_task.hpp"
#include <cmath>
#include <cstdlib>
#include "app/log.hpp"

namespace app {

void MonitorTask::run()
{
    std::uint32_t expected_seq = 0;
    for (;;) {
        Sample s{};
        in_.receive(s);   // sleeps until the sampler delivers something

        if (s.seq != expected_seq) {
            gaps_.fetch_add(1, std::memory_order_relaxed);   // samples lost between sampler and here
        }
        expected_seq = s.seq + 1;
        received_.fetch_add(1, std::memory_order_relaxed);

        if (print_every_ != 0 && s.seq % print_every_ == 0) {
            // Print with 4 decimals as fixed-point (newlib-nano's printf has no %f by default)
            const long scaled = std::lround(s.value * 10000.0f);
            const long whole = std::labs(scaled) / 10000;
            const long frac = std::labs(scaled) % 10000;
            log::printf("S,%lu,%s%ld.%04ld\n", static_cast<unsigned long>(s.t_ms),
                        scaled < 0 ? "-" : "", whole, frac);
        }
    }
}

} // namespace app
