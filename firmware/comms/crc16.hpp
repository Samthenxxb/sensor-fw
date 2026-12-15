#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace comms {

// CRC-16/CCITT-FALSE: polynomial 0x1021, initial value 0xFFFF, no reflection, no final XOR.
// Check value: crc16("123456789") == 0x29B1. Table-driven: one lookup per byte.
// The 256-entry table is computed at compile time and stored in flash.
namespace detail {
constexpr std::array<std::uint16_t, 256> make_crc16_table()
{
    std::array<std::uint16_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        auto crc = static_cast<std::uint16_t>(i << 8);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000U) ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021U)
                                  : static_cast<std::uint16_t>(crc << 1);
        }
        table[i] = crc;
    }
    return table;
}
inline constexpr auto kCrc16Table = make_crc16_table();
} // namespace detail

constexpr std::uint16_t kCrc16Init = 0xFFFF;

// Continue a CRC over more data (pass the previous result as crc)
inline std::uint16_t crc16_update(std::uint16_t crc, const std::uint8_t* data, std::size_t len)
{
    for (std::size_t i = 0; i < len; ++i) {
        crc = static_cast<std::uint16_t>((crc << 8) ^ detail::kCrc16Table[((crc >> 8) ^ data[i]) & 0xFFU]);
    }
    return crc;
}

inline std::uint16_t crc16(const std::uint8_t* data, std::size_t len)
{
    return crc16_update(kCrc16Init, data, len);
}

} // namespace comms
