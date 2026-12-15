#pragma once
#include <array>
#include <cstddef>
#include "dsp/filter.hpp"

namespace dsp {

// One second-order IIR section: y = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2) * x
struct BiquadCoeffs {
    float b0, b1, b2, a1, a2;
};

// A chain of biquads (the standard way to build a high-order IIR filter: one big 8th-order
// polynomial would be numerically fragile in float; second-order pieces are well behaved).
//
// Each section uses the "Direct Form II Transposed" structure: 2 state values per section,
// 5 multiplies and 4 adds per sample, and good float accuracy. No heap, no dynamic sizes.
template <std::size_t Sections>
class BiquadCascade final : public IFilter {
public:
    explicit constexpr BiquadCascade(const std::array<BiquadCoeffs, Sections>& coeffs) : coeffs_(coeffs) {}

    void reset() override { state_ = {}; }

    float process(float x) override
    {
        for (std::size_t s = 0; s < Sections; ++s) {
            x = step(coeffs_[s], state_[s], x);
        }
        return x;
    }

    // Section by section over the whole block: the coefficients and state of one section stay
    // in registers for the inner loop, which is faster than process() sample by sample.
    void process_block(const float* in, float* out, std::size_t n) override
    {
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = in[i];
        }
        for (std::size_t s = 0; s < Sections; ++s) {
            const BiquadCoeffs c = coeffs_[s];
            State st = state_[s];
            for (std::size_t i = 0; i < n; ++i) {
                out[i] = step(c, st, out[i]);
            }
            state_[s] = st;
        }
    }

    static constexpr std::size_t sections() { return Sections; }

private:
    struct State {
        float z1 = 0.0f;
        float z2 = 0.0f;
    };

    static float step(const BiquadCoeffs& c, State& st, float x)
    {
        const float y = c.b0 * x + st.z1;
        st.z1 = c.b1 * x - c.a1 * y + st.z2;
        st.z2 = c.b2 * x - c.a2 * y;
        return y;
    }

    std::array<BiquadCoeffs, Sections> coeffs_;
    std::array<State, Sections> state_{};
};

} // namespace dsp
