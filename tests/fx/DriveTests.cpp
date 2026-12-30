// Drive measurements: at small signal every mode's gain is exactly Drive plus Level, tape's
// emphasis included (its de-emphasis is the exact inverse); Tube adds a second harmonic that the
// symmetric modes do not; silence stays silence at any Bias; and Tone limits the band.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/Drive/DriveEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr std::array<const char*, 5> kModes{ "Tube", "Tape", "Transistor", "Diode", "Fold" };

EffectValues setting(int mode, float driveDb, float bias = 0.0f)
{
    EffectValues values{ DriveEffect::describe() };
    values.set("Mode", static_cast<float>(mode))
        .set("Drive", driveDb)
        .set("Bias", bias)
        .set("Tone", 20000.0f)
        .set("Level", -6.0f);
    return values;
}

/** Level of the second harmonic relative to the fundamental, in dB, for a 1 kHz sine at full drive. */
float secondHarmonicDb(int mode, float bias)
{
    auto effect = makeEffect("drive");
    std::vector<float> left(std::size_t{ 1 } << 16);
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 1000.0 *
                                                     static_cast<double>(i) / kSampleRate));
    auto right = left;
    render(*effect, setting(mode, 18.0f, bias), left, right);
    const auto spectrum = analyse(std::span{ left }.subspan(left.size() / 2), kSampleRate);
    return spectrum.levelDbAt(2000.0) - spectrum.levelDbAt(1000.0);
}

} // namespace

TEST_CASE("Drive: at small signal the gain is exactly Drive plus Level, in every mode", "[fx][drive]")
{
    for (int mode = 0; mode < 5; ++mode)
    {
        for (const auto driveDb : { 0.0f, 12.0f, 30.0f })
        {
            for (const auto bias : { 0.0f, 100.0f })
            {
                INFO(kModes[static_cast<std::size_t>(mode)] << ", drive " << driveDb << " dB, bias " << bias);
                auto effect = makeEffect("drive");
                // 200 Hz: the 10 Hz DC blocker and the 20 kHz tone filter are both within 0.02 dB.
                // The curve's input peaks at 1e-3 whatever the drive: small enough to be linear,
                // large against a float's step at the operating point (6e-8 at 0.8), which a
                // smaller test signal would measure instead of the gain.
                const auto amplitude = 1.0e-3f / dsp::dbToGain(driveDb);
                const auto gain = steadySineGain(*effect, setting(mode, driveDb, bias), 200.0, amplitude);
                CHECK(std::abs(dsp::gainToDb(gain) - (driveDb - 6.0f)) < 0.03f);
            }
        }
    }
}

TEST_CASE("Drive: Tube adds a second harmonic and the symmetric modes do not", "[fx][drive]")
{
    const auto tube = secondHarmonicDb(0, 0.0f);
    WARN("Tube second harmonic: " << tube << " dB");
    CHECK(tube > -40.0f);

    for (int mode = 1; mode < 5; ++mode)
    {
        INFO(kModes[static_cast<std::size_t>(mode)]);
        const auto level = secondHarmonicDb(mode, 0.0f);
        WARN(kModes[static_cast<std::size_t>(mode)] << " second harmonic at Bias 0: " << level << " dB");
        CHECK(level < -90.0f);

        // Bias makes any mode asymmetric.
        CHECK(secondHarmonicDb(mode, 60.0f) > -50.0f);
    }
}

TEST_CASE("Drive: silence stays silence at any Bias, with no step at the start", "[fx][drive]")
{
    for (int mode = 0; mode < 5; ++mode)
    {
        INFO(kModes[static_cast<std::size_t>(mode)]);
        auto effect = makeEffect("drive");
        std::vector<float> left(4800, 0.0f);
        auto right = left;
        render(*effect, setting(mode, 36.0f, 100.0f), left, right);
        CHECK(peakMagnitude(left) == 0.0f);
        CHECK(peakMagnitude(right) == 0.0f);
    }
}

TEST_CASE("Drive: Tone sets the band limit after the curve", "[fx][drive]")
{
    const auto gainAt = [](float toneHz, double hz)
    {
        auto effect = makeEffect("drive");
        auto values = setting(2, 0.0f);
        values.set("Tone", toneHz);
        return steadySineGain(*effect, values, hz, 1.0e-4f);
    };

    // A 12 dB/oct Butterworth: -3 dB at the corner, about -24 dB two octaves above it.
    CHECK(std::abs(dsp::gainToDb(gainAt(2000.0f, 2000.0)) - (-6.0f - 3.01f)) < 0.2f);
    CHECK(dsp::gainToDb(gainAt(2000.0f, 8000.0)) < -6.0f - 22.0f);
}
