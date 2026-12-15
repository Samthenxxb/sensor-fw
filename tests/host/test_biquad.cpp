// The Thread 2 bandpass filter, checked on the PC against scipy and against the design goals.
#include <gtest/gtest.h>
#include <cmath>
#include <vector>
#include "data/iir_reference.hpp"
#include "dsp/bandpass_coeffs.hpp"

using Bandpass = dsp::BiquadCascade<dsp::bandpass::kSections>;

namespace {

constexpr float kFs = dsp::bandpass::kSampleRateHz;

// Steady-state amplitude of the output for a sine input, measured after the filter has settled
float sine_gain(float freq_hz)
{
    Bandpass f{dsp::bandpass::kCoeffs};
    const int settle = static_cast<int>(10.0f * kFs);   // 10 s: plenty even near the 1 Hz edge
    const int measure = static_cast<int>(2.0f * kFs);
    float peak = 0.0f;
    for (int i = 0; i < settle + measure; ++i) {
        // Generate the sine in double so the test signal itself is clean
        const auto x = static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * freq_hz * i / kFs));
        const float y = f.process(x);
        if (i >= settle) {
            peak = std::fmax(peak, std::fabs(y));
        }
    }
    return peak;
}

float db(float gain) { return 20.0f * std::log10(gain); }

} // namespace

// The C++ (float) filter must match scipy.signal.sosfilt (float64) on the same input
TEST(Bandpass, MatchesScipyReference)
{
    Bandpass f{dsp::bandpass::kCoeffs};
    float max_err = 0.0f;
    for (int i = 0; i < iir_ref::kSamples; ++i) {
        const float y = f.process(iir_ref::kInput[i]);
        max_err = std::fmax(max_err, std::fabs(y - iir_ref::kExpected[i]));
    }
    EXPECT_LT(max_err, 2e-4f) << "max error " << max_err << " g";   // < 1 sensor count (0.244 mg)
}

TEST(Bandpass, BlockAndSampleProcessingAgree)
{
    Bandpass per_sample{dsp::bandpass::kCoeffs};
    Bandpass per_block{dsp::bandpass::kCoeffs};
    constexpr std::size_t kBlock = 32;
    std::vector<float> out(kBlock);
    for (int start = 0; start + static_cast<int>(kBlock) <= iir_ref::kSamples; start += kBlock) {
        per_block.process_block(&iir_ref::kInput[start], out.data(), kBlock);
        for (std::size_t i = 0; i < kBlock; ++i) {
            ASSERT_FLOAT_EQ(out[i], per_sample.process(iir_ref::kInput[start + i])) << "sample " << start + i;
        }
    }
}

TEST(Bandpass, ResetClearsHistory)
{
    Bandpass f{dsp::bandpass::kCoeffs};
    for (int i = 0; i < 100; ++i) { f.process(1.0f); }
    f.reset();
    Bandpass fresh{dsp::bandpass::kCoeffs};
    for (int i = 0; i < 50; ++i) {
        ASSERT_FLOAT_EQ(f.process(iir_ref::kInput[i]), fresh.process(iir_ref::kInput[i]));
    }
}

TEST(Bandpass, RemovesGravityBaseline)
{
    Bandpass f{dsp::bandpass::kCoeffs};
    float y = 1.0f;
    for (int i = 0; i < static_cast<int>(10.0f * kFs); ++i) {
        y = f.process(1.0f);   // constant 1 g
    }
    EXPECT_LT(std::fabs(y), 1e-4f);
}

TEST(Bandpass, KeepsTheVibration)
{
    EXPECT_NEAR(db(sine_gain(5.0f)), 0.0f, 0.1f);
    EXPECT_NEAR(db(sine_gain(12.0f)), 0.0f, 0.1f);
}

TEST(Bandpass, HalfPowerAtTheBandEdges)
{
    EXPECT_NEAR(db(sine_gain(1.0f)), -3.0f, 0.2f);
    EXPECT_NEAR(db(sine_gain(30.0f)), -3.0f, 0.2f);
}

TEST(Bandpass, RemovesMotorHum)
{
    EXPECT_LT(db(sine_gain(120.0f)), -55.0f);
    EXPECT_LT(db(sine_gain(180.0f)), -80.0f);
}
