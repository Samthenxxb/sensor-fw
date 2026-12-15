#include "app/log.hpp"
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include "FreeRTOS.h"
#include "task.h"
#include "rtos/mutex.hpp"

namespace app::log {

namespace {
drivers::ISerialLink* g_out = nullptr;

rtos::Mutex& mutex()
{
    static rtos::Mutex m{"log_mutex"};   // created on first use
    return m;
}

void send(const char* s)
{
    static constexpr std::uint8_t kCrLf[] = {'\r', '\n'};
    for (; *s != '\0'; ++s) {
        if (*s == '\n') {
            g_out->write(kCrLf, sizeof kCrLf);
        } else {
            g_out->write(reinterpret_cast<const std::uint8_t*>(s), 1);
        }
    }
}
} // namespace

void init(drivers::ISerialLink& out)
{
    g_out = &out;
    (void)mutex();
}

void printf(const char* fmt, ...)
{
    if (g_out == nullptr) {
        return;
    }
    // Format on the caller's stack first, so the mutex is held only while sending.
    char line[160];
    const int prefix = std::snprintf(line, sizeof line, "[%7lu] ",
                                     static_cast<unsigned long>(xTaskGetTickCount()));
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line + prefix, sizeof line - prefix, fmt, args);
    va_end(args);

    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        rtos::LockGuard lock(mutex());
        send(line);
    } else {
        send(line);
    }
}

} // namespace app::log
