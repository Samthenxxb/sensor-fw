#pragma once
#include "drivers/serial_link.hpp"

namespace app::log {

// Selects where log lines go. Call once before the scheduler starts.
void init(drivers::ISerialLink& out);

// printf-style logging. Safe to call from any task (not from interrupts).
// Every line is prefixed with the current tick time in milliseconds; "\n" is sent as "\r\n".
void printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

} // namespace app::log
