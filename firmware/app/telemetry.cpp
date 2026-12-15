#include "app/telemetry.hpp"
#include <cmath>
#include <initializer_list>

namespace app {

std::int16_t to_tenth_mg(float g)
{
    const long v = std::lround(g * kTenthMgPerG);
    if (v > 32767) { return 32767; }
    if (v < -32768) { return -32768; }
    return static_cast<std::int16_t>(v);
}

std::size_t encode_data_payload(const FilteredBlock& block, std::uint8_t* out, std::size_t capacity)
{
    comms::ByteWriter w(out, capacity);
    w.u32(block.first_seq);
    w.u32(block.first_t_ms);
    w.u8(static_cast<std::uint8_t>(kBlockSize));
    w.u8(block.flags);
    w.u16(static_cast<std::uint16_t>(kSamplePeriodMs));
    w.u32(block.dsp_cycles);
    for (float v : block.raw) { w.i16(to_tenth_mg(v)); }
    for (float v : block.filtered) { w.i16(to_tenth_mg(v)); }
    return w.ok() ? w.size() : 0;
}

std::size_t encode_stats_payload(const TelemetryStats& s, std::uint8_t* out, std::size_t capacity)
{
    comms::ByteWriter w(out, capacity);
    for (std::uint32_t v : {s.uptime_ms, s.samples, s.read_errors, s.dropped_samples, s.gaps, s.dsp_blocks,
                            s.dropped_blocks, s.dsp_max_cycles, s.tx_packets, s.tx_dropped, s.heap_free,
                            s.heap_min_free}) {
        w.u32(v);
    }
    return w.ok() ? w.size() : 0;
}

bool decode_data_payload(const std::uint8_t* payload, std::size_t len, DecodedBlock& out)
{
    comms::ByteReader r(payload, len);
    out.first_seq = r.u32();
    out.first_t_ms = r.u32();
    out.n = r.u8();
    out.flags = r.u8();
    out.period_ms = r.u16();
    out.dsp_cycles = r.u32();
    if (!r.ok() || out.n != kBlockSize || len != kDataPayloadSize) {
        return false;
    }
    for (auto& v : out.raw) { v = r.i16() / kTenthMgPerG; }
    for (auto& v : out.filtered) { v = r.i16() / kTenthMgPerG; }
    return r.ok();
}

bool decode_stats_payload(const std::uint8_t* payload, std::size_t len, TelemetryStats& out)
{
    if (len != kStatsPayloadSize) {
        return false;
    }
    comms::ByteReader r(payload, len);
    for (std::uint32_t* f : {&out.uptime_ms, &out.samples, &out.read_errors, &out.dropped_samples, &out.gaps,
                             &out.dsp_blocks, &out.dropped_blocks, &out.dsp_max_cycles, &out.tx_packets,
                             &out.tx_dropped, &out.heap_free, &out.heap_min_free}) {
        *f = r.u32();
    }
    return r.ok();
}

} // namespace app
