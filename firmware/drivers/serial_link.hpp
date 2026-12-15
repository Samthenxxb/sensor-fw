#pragma once
#include <cstddef>
#include <cstdint>

namespace drivers {

// A byte stream out of the device (UART today; could be USB or a socket later).
// The packet layer (Phase 7) writes through this, so it can be tested on the PC with a fake.
class ISerialLink {
public:
    // Returns how many bytes were accepted
    virtual std::size_t write(const std::uint8_t* data, std::size_t len) = 0;

protected:
    ~ISerialLink() = default;
};

} // namespace drivers
