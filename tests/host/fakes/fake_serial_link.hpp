#pragma once
#include <string>
#include "drivers/serial_link.hpp"

namespace fakes {

// Captures everything written to it, so tests can check exactly which bytes went out.
class FakeSerialLink final : public drivers::ISerialLink {
public:
    std::size_t write(const std::uint8_t* data, std::size_t len) override
    {
        const std::size_t n = (accept_limit_ < len) ? accept_limit_ : len;
        sent.append(reinterpret_cast<const char*>(data), n);
        ++write_calls;
        return n;
    }

    // Simulate a link that accepts only part of a write (e.g. a full transmit buffer)
    void set_accept_limit(std::size_t n) { accept_limit_ = n; }

    std::string sent;
    int write_calls = 0;

private:
    std::size_t accept_limit_ = static_cast<std::size_t>(-1);
};

} // namespace fakes
