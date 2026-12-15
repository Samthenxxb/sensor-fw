#include "app/reporter_task.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "app/log.hpp"

namespace app {

namespace {
// Formats a value in g with 4 decimals as fixed-point (newlib-nano's printf has no %f by default)
void format_g(char* buf, std::size_t size, float v)
{
    const long scaled = std::lround(v * 10000.0f);
    std::snprintf(buf, size, "%s%ld.%04ld", scaled < 0 ? "-" : "", std::labs(scaled) / 10000,
                  std::labs(scaled) % 10000);
}
} // namespace

void ReporterTask::run()
{
    for (;;) {
        in_.receive(block_);
        for (std::size_t i = 0; i < kBlockSize; ++i) {
            const std::uint32_t seq = block_.first_seq + i;
            if (print_every_ == 0 || seq % print_every_ != 0) {
                continue;
            }
            char raw[16];
            char filt[16];
            format_g(raw, sizeof raw, block_.raw[i]);
            format_g(filt, sizeof filt, block_.filtered[i]);
            log::printf("F,%lu,%s,%s\n",
                        static_cast<unsigned long>(block_.first_t_ms + i * kSamplePeriodMs), raw, filt);
        }
    }
}

} // namespace app
