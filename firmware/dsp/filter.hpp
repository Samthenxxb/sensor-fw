#pragma once
#include <cstddef>

namespace dsp {

// A filter that processes one sample at a time (the IIR bandpass in Phase 6 implements this).
class IFilter {
public:
    virtual void reset() = 0;
    virtual float process(float x) = 0;

    // Default block version; implementations can override with something faster
    virtual void process_block(const float* in, float* out, std::size_t n)
    {
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = process(in[i]);
        }
    }

protected:
    ~IFilter() = default;
};

} // namespace dsp
