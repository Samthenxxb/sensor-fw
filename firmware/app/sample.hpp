#pragma once
#include <cstddef>
#include <cstdint>

namespace app {

constexpr std::uint32_t kSamplePeriodMs = 2;   // 500 Hz
constexpr std::size_t kBlockSize = 32;         // samples per DSP block (64 ms)

// One sensor reading travelling from the sampler (Thread 1) to the DSP (Thread 2).
struct Sample {
    std::uint32_t seq;     // counts up by 1 per sample; a jump means samples were lost
    std::uint32_t t_ms;    // RTOS tick time when it was read (1 tick = 1 ms)
    float value;           // acceleration in g (Z axis)
};

// A block of samples after filtering, travelling from the DSP (Thread 2) to the UART (Thread 3).
// Sample i was taken at first_t_ms + i * kSamplePeriodMs and has sequence number first_seq + i.
struct FilteredBlock {
    static constexpr std::uint8_t kFlagGapBefore = 0x01;   // samples were lost just before this block

    std::uint32_t first_seq;
    std::uint32_t first_t_ms;
    std::uint32_t dsp_cycles;          // CPU cycles the filter took for this block
    std::uint8_t flags;
    float raw[kBlockSize];             // input to the filter (g)
    float filtered[kBlockSize];        // output of the filter (g)
};

} // namespace app
