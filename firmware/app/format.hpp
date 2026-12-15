#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace app {

// Formats a value in g with 4 decimals as fixed-point (newlib-nano's printf has no %f by default)
inline void format_g(char* buf, std::size_t size, float v)
{
    const long scaled = std::lround(v * 10000.0f);
    std::snprintf(buf, size, "%s%ld.%04ld", scaled < 0 ? "-" : "", std::labs(scaled) / 10000,
                  std::labs(scaled) % 10000);
}

} // namespace app
