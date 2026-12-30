// Compressor measurements: the static curve and its knee; every character lands a sine on the
// same steady level, since the detectors are calibrated to a sine's peak; attack and release are
// exact one-pole time constants in dB; Opto's release lengthens after long compression and VCA's
// does not; ratio 1 is transparent; the two sides share one gain.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/Compressor/CompressorEffect.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr std::array<const char*, 3> kCharacters{ "Opto", "VCA", "FET" };

EffectValues
setting(int character, float threshold, float ratio, float attackMs = 1.0f, float releaseMs = 100.0f)
{
    EffectValues values{ CompressorEffect::describe() };
    values.set("Character", static_cast<float>(character))
        .set("Threshold", threshold)
        .set("Ratio", ratio)
        .set("Attack", attackMs)
        .set("Release", releaseMs)
        .set("Makeup", 0.0f);
    return values;
}

/** Feeds a constant level one sample at a time and records the gain reduction after each. */
std::vector<float>
reductionTrace(CompressorEffect& effect, const EffectValues& values, float level, std::size_t samples)
{
    std::vector<float> trace(samples);
    for (std::size_t i = 0; i < samples; ++i)
    {
        std::array<float, 1> l{ level };
        std::array<float, 1> r{ level };
        effect.process(values.plain, {}, l, r);
        trace[i] = effect.currentGainReductionDb();
    }
    return trace;
}

/** Samples until @p trace first crosses @p from + (1 - 1/e) (@p to - @p from). */
std::size_t timeConstantSamples(const std::vector<float>& trace, float from, float to)
{
    const auto mark = from + (1.0f - std::exp(-1.0f)) * (to - from);
    for (std::size_t i = 0; i < trace.size(); ++i)
        if ((to < from && trace[i] <= mark) || (to > from && trace[i] >= mark))
            return i + 1;
    return trace.size();
}

} // namespace

TEST_CASE("Compressor: the static curve, its knee, and continuity at the knee's edges", "[fx][compressor]")
{
    using C = CompressorEffect;
    CHECK(C::gainReductionDb(-30.0f, -20.0f, 4.0f, 6.0f) == 0.0f);
    CHECK(C::gainReductionDb(-6.0f, -20.0f, 4.0f, 6.0f) == -0.75f * 14.0f);
    // At the threshold, a soft knee gives slope * knee / 8.
    CHECK(std::abs(C::gainReductionDb(-20.0f, -20.0f, 4.0f, 8.0f) - (-0.75f * 8.0f / 8.0f)) < 1.0e-6f);
    // Continuous at both edges of the knee.
    for (const auto knee : { 2.0f, 6.0f, 12.0f })
    {
        const auto edge = 0.5f * knee;
        CHECK(std::abs(C::gainReductionDb(-20.0f - edge + 1.0e-4f, -20.0f, 4.0f, knee)) < 1.0e-4f);
        CHECK(std::abs(C::gainReductionDb(-20.0f + edge - 1.0e-4f, -20.0f, 4.0f, knee) - (-0.75f * edge)) <
              1.0e-3f);
    }
}

TEST_CASE("Compressor: every character brings a sine to the same steady level", "[fx][compressor]")
{
    // A sine at -6 dBFS peak, 14 dB over a -20 dB threshold at 4:1, comes out at -16.5 dBFS. With a
    // the fastest attack and a long release the reduction holds still through each cycle, and
    // every character lands there: the detectors are calibrated alike.
    const auto steadyOut = [](int c, float attackMs, float releaseMs)
    {
        auto effect = makeEffect("compressor");
        const auto gain = steadySineGain(*effect,
                                         setting(c, -20.0f, 4.0f, attackMs, releaseMs),
                                         1000.0,
                                         dsp::dbToGain(-6.0f),
                                         kSampleRate,
                                         2.0);
        return -6.0f + dsp::gainToDb(gain);
    };

    for (int c = 0; c < 3; ++c)
    {
        INFO(kCharacters[static_cast<std::size_t>(c)]);
        CHECK(std::abs(steadyOut(c, 0.1f, 1000.0f) - (-16.5f)) < 0.05f);
    }

    // FET's peak detector at a shorter release: between peaks the reduction recovers a little and
    // attack only pulls it back near the peaks, so it settles a little short of the static curve.
    // A property of peak detection, recorded rather than asserted (docs/DSP_NOTES/Effects.md).
    WARN("FET at 1 ms / 100 ms: " << steadyOut(2, 1.0f, 100.0f)
                                  << " dBFS out; at 1 ms / 1 s: " << steadyOut(2, 1.0f, 1000.0f)
                                  << "; at 0.1 ms / 1 s: " << steadyOut(2, 0.1f, 1000.0f)
                                  << "; static curve -16.5");
}

TEST_CASE("Compressor: attack and release are one-pole time constants in dB", "[fx][compressor]")
{
    auto effect = makeEffect("compressor");
    auto& compressor = dynamic_cast<CompressorEffect&>(*effect);
    const auto values = setting(2, -20.0f, 4.0f, 10.0f, 200.0f);

    // A step to -6 dBFS: reduction heads for -10.5 dB with Attack.
    const auto attack = reductionTrace(compressor, values, dsp::dbToGain(-6.0f), 48000);
    CHECK(std::abs(attack.back() - (-10.5f)) < 1.0e-3f);
    // Within a sample: the crossing lands on 480 or 481 by rounding.
    CHECK(std::abs(static_cast<int>(timeConstantSamples(attack, 0.0f, -10.5f)) - 480) <= 1);

    // Then silence: it recovers with Release.
    const auto release = reductionTrace(compressor, values, 0.0f, 96000);
    CHECK(std::abs(static_cast<int>(timeConstantSamples(release, -10.5f, 0.0f)) - 9600) <= 1);
}

TEST_CASE("Compressor: Opto lets go more slowly after long compression, VCA does not", "[fx][compressor]")
{
    const auto releaseAfter = [](int character, std::size_t compressing)
    {
        auto effect = makeEffect("compressor");
        auto& compressor = dynamic_cast<CompressorEffect&>(*effect);
        const auto values = setting(character, -30.0f, 10.0f, 1.0f, 100.0f);
        const auto held = reductionTrace(compressor, values, dsp::dbToGain(-6.0f), compressing);
        const auto trace = reductionTrace(compressor, values, 0.0f, std::size_t{ 48000 } * 4);
        return static_cast<double>(timeConstantSamples(trace, held.back(), 0.0f)) / kSampleRate * 1000.0;
    };

    const auto optoShort = releaseAfter(0, 2400);
    const auto optoLong = releaseAfter(0, std::size_t{ 48000 } * 4);
    const auto vcaShort = releaseAfter(1, 2400);
    const auto vcaLong = releaseAfter(1, std::size_t{ 48000 } * 4);
    WARN("Opto release after 50 ms: " << optoShort << " ms, after 4 s: " << optoLong << " ms");

    // Both figures include the RMS detector's fall from 24 dB over the threshold, about 140 ms,
    // the same after either hold; what differs is Release, stretched up to 3 times by the memory.
    CHECK(optoLong > 1.5 * optoShort);
    CHECK(optoLong < 3.0 * optoShort);
    // VCA has no memory: the same after any hold.
    CHECK(std::abs(vcaLong - vcaShort) < 1.0);
}

TEST_CASE("Compressor: ratio 1 is transparent, and the sides share one gain", "[fx][compressor]")
{
    {
        auto effect = makeEffect("compressor");
        const auto gain = steadySineGain(*effect, setting(1, -60.0f, 1.0f), 1000.0, 0.9f);
        CHECK(std::abs(gain - 1.0f) < 1.0e-5f);
    }

    // Loud left, quiet right: the right is turned down by the left's reduction.
    auto effect = makeEffect("compressor");
    std::vector<float> left(48000);
    std::vector<float> right(48000);
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const auto phase = 2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / kSampleRate;
        left[i] = 0.5f * static_cast<float>(std::sin(phase));
        right[i] = 0.01f * static_cast<float>(std::sin(phase));
    }
    const auto quietIn = right;
    const auto loudIn = left;
    render(*effect, setting(2, -20.0f, 4.0f), left, right);

    for (std::size_t i = 24000; i < left.size(); i += 97)
        if (std::abs(loudIn[i]) > 0.1f)
            CHECK(std::abs(right[i] / quietIn[i] - left[i] / loudIn[i]) < 1.0e-5f);
}
