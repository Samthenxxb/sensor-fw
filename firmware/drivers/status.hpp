#pragma once

namespace drivers {

// Result of a driver operation. No exceptions in this firmware, so errors are return values.
enum class Status {
    Ok,
    Timeout,   // hardware didn't respond in time
    Nack,      // I2C device didn't acknowledge (wrong address, or busy)
    Busy,      // resource in use
    Error,     // anything else
};

constexpr bool ok(Status s) { return s == Status::Ok; }

} // namespace drivers
