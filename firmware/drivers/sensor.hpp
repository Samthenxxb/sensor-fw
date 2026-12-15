#pragma once
#include <cstdint>
#include "drivers/status.hpp"

namespace drivers {

// Any sensor that produces one scalar reading at a time.
class ISensor {
public:
    virtual Status init() = 0;
    virtual Status read(float& value) = 0;

protected:
    ~ISensor() = default;
};

} // namespace drivers
