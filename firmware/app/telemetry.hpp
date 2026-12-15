#pragma once
#include <cstddef>
#include <cstdint>
#include "app/sample.hpp"
#include "comms/packet.hpp"

namespace app {

// Payload of a Data packet (comms::PacketType::Data), little-endian:
//
//   offset      size  field
//   0           4     sequence number of the first sample in the block
//   4           4     time of the first sample (ms since the scheduler started)
//   8           1     number of samples N (kBlockSize = 32)
//   9           1     flags (bit 0: samples were lost just before this block)
//   10          2     sample period in ms (2)
//   12          4     DSP cycles spent filtering this block
//   16          2*N   raw samples, int16, units of 0.1 mg (so +/-3.2767 g fits)
//   16+2N       2*N   filtered samples, int16, units of 0.1 mg
//
// For N = 32 that's 144 bytes, 154 with the packet framing: 2.4 kB/s at 500 samples/s,
// about 21% of a 115200-baud link.
constexpr std::size_t kDataPayloadSize = 16 + 4 * kBlockSize;
constexpr float kTenthMgPerG = 10000.0f;

// Payload of a Stats packet (comms::PacketType::Stats): 12 little-endian u32 values, in this order
struct TelemetryStats {
    std::uint32_t uptime_ms;
    std::uint32_t samples;
    std::uint32_t read_errors;
    std::uint32_t dropped_samples;     // raw queue full
    std::uint32_t gaps;                // sequence jumps seen by the DSP
    std::uint32_t dsp_blocks;
    std::uint32_t dropped_blocks;      // filtered queue full
    std::uint32_t dsp_max_cycles;
    std::uint32_t tx_packets;
    std::uint32_t tx_dropped;          // packets discarded because the UART buffer stayed full
    std::uint32_t heap_free;
    std::uint32_t heap_min_free;
};
constexpr std::size_t kStatsPayloadSize = 12 * 4;

// Converts g to int16 tenths of a milligram, clamping out-of-range values
std::int16_t to_tenth_mg(float g);

// Fill out with a payload; returns its size (0 if out is too small)
std::size_t encode_data_payload(const FilteredBlock& block, std::uint8_t* out, std::size_t capacity);
std::size_t encode_stats_payload(const TelemetryStats& stats, std::uint8_t* out, std::size_t capacity);

// Decoders (used by the PC tests; the Python tools have their own copy in tools/packets.py)
struct DecodedBlock {
    std::uint32_t first_seq;
    std::uint32_t first_t_ms;
    std::uint8_t n;
    std::uint8_t flags;
    std::uint16_t period_ms;
    std::uint32_t dsp_cycles;
    float raw[kBlockSize];
    float filtered[kBlockSize];
};
bool decode_data_payload(const std::uint8_t* payload, std::size_t len, DecodedBlock& out);
bool decode_stats_payload(const std::uint8_t* payload, std::size_t len, TelemetryStats& out);

} // namespace app
