// BBD delay measurements: the band of the echo is set by the clock, so it narrows as the delay
// lengthens exactly as the design says; the echo lands at the set time plus the filters' delay;
// each repeat is Feedback times one trip through the filters, so the highs fall away faster than
// the lows; above 100 % the loop holds, bounded.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/BbdDelay/BbdDelayEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

EffectValues clean(float timeMs, float feedbackPercent = 0.0f)
{
    EffectValues values{ BbdDelayEffect::describe() };
    values.set("Time", timeMs)
        .set("Feedback", feedbackPercent)
        .set("Low Cut", 20.0f)
        .set("Tone", 20000.0f)
        .set("Mod", 0.0f)
        .set("Noise", 0.0f)
        .set("Spread", 0.0f);
    return values;
}

/** A bilinear filter prewarped at @p cornerHz is the analogue one at this ratio, not at f / fc. */
double warped(double hz, double cornerHz)
{
    return std::tan(std::numbers::pi * hz / kSampleRate) /
           std::tan(std::numbers::pi * cornerHz / kSampleRate);
}

/** One trip's filters: the chain's two 12 dB/oct Butterworth lowpasses at the clock's corner,
    |H| = 1 / (1 + w^4), then the repeats' Tone lowpass at 20 kHz and Low Cut highpass at 20 Hz,
    each 1 / sqrt(1 + w^4) or its mirror; w is the warped ratio, since all are prewarped TPT SVFs. */
double filtersGain(double hz, double cornerHz)
{
    const auto chain = 1.0 / (1.0 + std::pow(warped(hz, cornerHz), 4.0));
    const auto tone = 1.0 / std::sqrt(1.0 + std::pow(warped(hz, 20000.0), 4.0));
    const auto lowCut = 1.0 / std::sqrt(1.0 + std::pow(1.0 / warped(hz, 20.0), 4.0));
    return chain * tone * lowCut;
}

} // namespace

TEST_CASE("BBD delay: the echo's band narrows as the delay lengthens, as the clock sets it", "[fx][bbd]")
{
    for (const auto timeMs : { 300.0f, 600.0f })
    {
        const auto corner = static_cast<double>(BbdDelayEffect::bandwidthHz(timeMs * 0.001f));
        INFO(timeMs << " ms, corner " << corner << " Hz");

        for (const auto share : { 0.25, 1.0, 1.5 })
        {
            const auto hz = std::round(corner * share);
            INFO("at " << hz << " Hz, predicted "
                       << dsp::gainToDb(static_cast<float>(filtersGain(hz, corner))) << " dB");
            auto effect = makeEffect("bbdDelay");
            const auto gain = steadySineGain(*effect, clean(timeMs), hz, 0.01f, kSampleRate, 3.0);
            INFO("measured " << dsp::gainToDb(gain) << " dB");
            CHECK(std::abs(dsp::gainToDb(gain) - dsp::gainToDb(static_cast<float>(filtersGain(hz, corner)))) <
                  0.1f);
        }
    }

    // At 600 ms the band ends near 2.7 kHz; at 100 ms the corner is past the rate's limit.
    CHECK(std::abs(BbdDelayEffect::bandwidthHz(0.6f) - 2730.67f) < 0.1f);
    auto effect = makeEffect("bbdDelay");
    const auto open = steadySineGain(*effect, clean(100.0f), 5000.0, 0.01f, kSampleRate, 2.0);
    CHECK(std::abs(dsp::gainToDb(open) -
                   dsp::gainToDb(static_cast<float>(filtersGain(5000.0, 0.45 * kSampleRate)))) < 0.1f);
}

/** The lowpasses' group delay near DC, samples: a second-order Butterworth's is sqrt 2 / (2 pi fc)
    seconds; two at the clock's corner plus the Tone filter at 20 kHz. */
double filtersDelaySamples(double timeMs)
{
    const auto corner = static_cast<double>(BbdDelayEffect::bandwidthHz(static_cast<float>(timeMs) * 0.001f));
    const auto butterworth = [](double hz)
    { return std::numbers::sqrt2 / (2.0 * std::numbers::pi * hz) * kSampleRate; };
    return 2.0 * butterworth(corner) + butterworth(20000.0);
}

TEST_CASE("BBD delay: the echo lands at the set time, plus the filters' delay", "[fx][bbd]")
{
    for (const auto timeMs : { 50.0f, 100.0f, 250.0f, 600.0f })
    {
        const auto expected = static_cast<double>(timeMs) * 48.0 + filtersDelaySamples(timeMs);
        INFO(timeMs << " ms: expected the peak at " << expected);
        auto effect = makeEffect("bbdDelay");
        std::vector<float> left(30000, 0.0f);
        left[0] = 1.0f;
        auto right = left;
        render(*effect, clean(timeMs), left, right);
        const auto peak = std::distance(left.begin(), std::max_element(left.begin(), left.end()));
        // The peak of a lowpassed impulse falls within a sample of the filters' group delay.
        CHECK(std::abs(static_cast<double>(peak) - expected) <= 1.0);
    }
}

TEST_CASE("BBD delay: each repeat loses Feedback times one trip through the filters", "[fx][bbd]")
{
    constexpr float kTimeMs = 600.0f;
    constexpr float kFeedback = 50.0f;
    const auto corner = static_cast<double>(BbdDelayEffect::bandwidthHz(kTimeMs * 0.001f));

    for (const auto hz : { 200.0, std::round(corner) })
    {
        INFO(hz << " Hz");
        auto effect = makeEffect("bbdDelay");
        constexpr std::size_t kDelay = 28800;
        constexpr std::size_t kBurst = 1920; // 40 ms
        std::vector<float> left(kDelay * 4, 0.0f);
        for (std::size_t i = 0; i < kBurst; ++i)
            left[i] = 0.01f * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz *
                                                          static_cast<double>(i) / kSampleRate));
        auto right = left;
        render(*effect, clean(kTimeMs, kFeedback), left, right);

        // The middle 20 ms of each echo, clear of its onset and its end.
        const auto echo = [&left](std::size_t k)
        { return static_cast<double>(rms(std::span{ left }.subspan(k * kDelay + 480, 960))); };

        const auto expected = static_cast<double>(kFeedback) * 0.01 * filtersGain(hz, corner);
        CHECK(std::abs(echo(2) / echo(1) - expected) < 0.03 * expected);
        CHECK(std::abs(echo(3) / echo(2) - expected) < 0.03 * expected);
    }
}

TEST_CASE("BBD delay: above 100 percent the loop sustains, and stays bounded", "[fx][bbd]")
{
    auto effect = makeEffect("bbdDelay");
    std::vector<float> left(std::size_t{ 48000 } * 6, 0.0f);
    for (std::size_t i = 0; i < 4800; ++i)
        left[i] = 0.5f * static_cast<float>(
                             std::sin(2.0 * std::numbers::pi * 300.0 * static_cast<double>(i) / kSampleRate));
    auto right = left;
    render(*effect, clean(200.0f, 110.0f), left, right);

    CHECK(rms(std::span{ left }.last(48000)) > 0.05f);
    CHECK(peakMagnitude(left) < 1.0f);
}

TEST_CASE("BBD delay: Sync replaces Time with a note value at the host tempo", "[fx][bbd]")
{
    EffectValues values{ BbdDelayEffect::describe() };
    values.set("Sync", 6.0f); // 1/4
    CHECK(std::abs(BbdDelayEffect::targetSeconds(values.plain, 120.0) - 0.5f) < 1.0e-6f);
    values.set("Sync", 3.0f); // 1/8
    CHECK(std::abs(BbdDelayEffect::targetSeconds(values.plain, 100.0) - 0.3f) < 1.0e-6f);
    // Longer than the chain reaches: held at 600 ms.
    values.set("Sync", 9.0f); // 1/1 at 60 bpm is 4 s
    CHECK(BbdDelayEffect::targetSeconds(values.plain, 60.0) == 0.6f);
}
