// Vintage EQ measurements: flat when nothing is set; each band lands where its design puts it
// (a peak's gain exact at its centre, a second-order shelf at half its gain at its corner, the
// first-order attenuator on its analogue curve); boost and atten together give the lift-and-dip
// shape; the output stage compresses gently and bounds the level.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/VintageEq/VintageEqEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

/** Small enough that the output stage is linear to 1e-7. */
constexpr float kLevel = 1.0e-3f;

float gainDbAt(const EffectValues& values, double hz)
{
    auto effect = makeEffect("vintageEq");
    return dsp::gainToDb(steadySineGain(*effect, values, hz, kLevel));
}

EffectValues program()
{
    return EffectValues{ VintageEqEffect::describe() };
}

EffectValues console()
{
    EffectValues values{ VintageEqEffect::describe() };
    values.set("Mode", 1.0f);
    return values;
}

} // namespace

TEST_CASE("Vintage EQ: flat with nothing set, in both modes", "[fx][eq]")
{
    for (const auto hz : { 30.0, 1000.0, 12000.0 })
    {
        INFO(hz << " Hz");
        CHECK(std::abs(gainDbAt(program(), hz)) < 0.001f);
        CHECK(std::abs(gainDbAt(console(), hz)) < 0.001f);
    }
}

TEST_CASE("Vintage EQ: each band lands where its design puts it", "[fx][eq]")
{
    SECTION("High Boost: the full gain at its centre")
    {
        auto values = program();
        values.set("High Freq", 3.0f).set("High Boost", 8.0f); // 8 kHz
        CHECK(std::abs(gainDbAt(values, 8000.0) - 8.0f) < 0.02f);
        CHECK(std::abs(gainDbAt(values, 100.0)) < 0.02f);
    }

    SECTION("High Atten: half its cut at the corner, nearly all of it an octave above")
    {
        auto values = program();
        values.set("Atten Freq", 0.0f).set("High Atten", 6.0f); // 5 kHz
        CHECK(std::abs(gainDbAt(values, 5000.0) - (-3.0f)) < 0.02f);
        CHECK(gainDbAt(values, 15000.0) < -5.0f);
    }

    SECTION("Low Boost: half its gain at the corner")
    {
        auto values = program();
        values.set("Low Freq", 2.0f).set("Low Boost", 10.0f); // 60 Hz
        CHECK(std::abs(gainDbAt(values, 60.0) - 5.0f) < 0.02f);
        CHECK(std::abs(gainDbAt(values, 10.0) - 10.0f) < 0.8f);
        CHECK(std::abs(gainDbAt(values, 2000.0)) < 0.05f);
    }

    SECTION("Low Atten: the first-order curve, a half octave above Low Freq")
    {
        auto values = program();
        values.set("Low Freq", 2.0f).set("Low Atten", 6.0f);
        const auto corner = 60.0 * static_cast<double>(VintageEqEffect::kAttenCornerRatio);
        const auto g = std::pow(10.0, -6.0 / 20.0);
        for (const auto hz : { 10.0, 85.0, 300.0 })
        {
            // Bilinear, prewarped at the corner: the analogue curve at the warped frequency.
            const auto omega = std::tan(std::numbers::pi * hz / kSampleRate) /
                               std::tan(std::numbers::pi * corner / kSampleRate);
            const auto expected =
                std::abs((std::complex<double>{ g, omega }) / std::complex<double>{ 1.0, omega });
            CHECK(std::abs(gainDbAt(values, hz) - static_cast<float>(20.0 * std::log10(expected))) < 0.02f);
        }
    }

    SECTION("Console: low and high shelves at half gain at 100 Hz and 10 kHz, the mid exact")
    {
        auto values = console();
        values.set("Low", 6.0f)
            .set("Mid Freq", 1500.0f)
            .set("Mid", 9.0f)
            .set("Mid Q", 2.0f)
            .set("High", -6.0f);
        CHECK(std::abs(gainDbAt(values, 100.0) - 3.0f) < 0.05f);
        CHECK(std::abs(gainDbAt(values, 1500.0) - 9.0f) < 0.05f);
        CHECK(std::abs(gainDbAt(values, 10000.0) - (-3.0f)) < 0.05f);
    }
}

TEST_CASE("Vintage EQ: Low Boost and Low Atten together lift the bottom and dip above it", "[fx][eq]")
{
    auto values = program();
    values.set("Low Freq", 2.0f).set("Low Boost", 10.0f).set("Low Atten", 10.0f);

    const auto bottom = gainDbAt(values, 20.0);
    float dip = 0.0f;
    double dipAt = 0.0;
    for (const auto hz : { 80.0, 120.0, 160.0, 200.0, 300.0, 400.0 })
    {
        const auto g = gainDbAt(values, hz);
        if (g < dip)
        {
            dip = g;
            dipAt = hz;
        }
    }

    WARN("both at 10 dB, 60 Hz: " << bottom << " dB at 20 Hz, deepest " << dip << " dB at " << dipAt
                                  << " Hz");
    CHECK(bottom > 0.5f);
    CHECK(dip < -0.5f);
}

TEST_CASE("Vintage EQ: the output stage compresses gently and bounds the level", "[fx][eq]")
{
    // c tanh(x / c), c = 1.9: a sine's peak at -12 dBFS loses under 0.06 dB.
    auto effect = makeEffect("vintageEq");
    CHECK(std::abs(dsp::gainToDb(steadySineGain(*effect, program(), 1000.0, dsp::dbToGain(-12.0f)))) < 0.06f);

    auto values = console();
    values.set("Low", 15.0f).set("Mid", 15.0f).set("High", 15.0f).set("Output", 6.0f);
    auto loud = makeEffect("vintageEq");
    std::vector<float> left(48000);
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = static_cast<float>(
            std::sin(2.0 * std::numbers::pi * 1500.0 * static_cast<double>(i) / kSampleRate));
    auto right = left;
    render(*loud, values, left, right);
    CHECK(peakMagnitude(left) < 2.0f * 1.9f);
}
