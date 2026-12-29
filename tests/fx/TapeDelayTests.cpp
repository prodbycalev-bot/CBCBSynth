// Tape delay measurements: the echo lands at the set time, sync follows the tempo, each repeat
// is Feedback times the last, feedback above 100 % saturates instead of running away, and a change
// of time glides rather than clicking.

#include "FxTestUtils.h"

#include "core/fx/units/TapeDelay/TapeDelayEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{

constexpr double kSampleRate = 48000.0;

/** A clean echo: no wow, flutter, bump or spread, a wide band, and the tanh near-linear. */
EffectValues clean()
{
    EffectValues values{ TapeDelayEffect::describe() };
    values.set("Wow", 0.0f)
        .set("Flutter", 0.0f)
        .set("Head Bump", 0.0f)
        .set("Saturation", 0.0f)
        .set("Spread", 0.0f)
        .set("Low Cut", 20.0f)
        .set("High Cut", 20000.0f);
    return values;
}

std::vector<float> burst(std::size_t length, std::size_t burstLength, double hz, float amplitude)
{
    std::vector<float> out(length, 0.0f);
    for (std::size_t i = 0; i < burstLength; ++i)
        out[i] =
            amplitude *
            static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / kSampleRate));
    return out;
}

} // namespace

TEST_CASE("Tape delay: the first echo lands at the set time", "[fx][delay]")
{
    for (const auto ms : { 20.0f, 250.0f, 1000.0f })
    {
        auto effect = makeEffect("tapeDelay", kSampleRate);
        auto values = clean();
        values.set("Time", ms).set("Feedback", 0.0f);

        std::vector<float> left(static_cast<std::size_t>(kSampleRate * 1.5), 0.0f);
        left[0] = 0.1f;
        auto right = left;
        render(*effect, values, left, right);

        const auto peak = std::distance(
            left.begin(),
            std::max_element(
                left.begin(), left.end(), [](float a, float b) { return std::abs(a) < std::abs(b); }));
        INFO(ms << " ms: echo peak at sample " << peak);
        // The band filters add a sample or two of group delay.
        CHECK_THAT(static_cast<double>(peak), WithinAbs(ms * 0.001 * kSampleRate, 3.0));
    }
}

TEST_CASE("Tape delay: Sync replaces Time with a note value at the host tempo", "[fx][delay]")
{
    EffectValues values{ TapeDelayEffect::describe() };
    values.set("Time", 123.0f);

    CHECK_THAT(TapeDelayEffect::targetSeconds(values.plain, 120.0), WithinAbs(0.123, 1e-6));

    values.set("Sync", 6.0f); // 1/4
    CHECK_THAT(TapeDelayEffect::targetSeconds(values.plain, 120.0), WithinAbs(0.5, 1e-6));

    values.set("Sync", 4.0f); // 1/8 dotted
    CHECK_THAT(TapeDelayEffect::targetSeconds(values.plain, 100.0), WithinAbs(0.45, 1e-6));

    values.set("Sync", 2.0f); // 1/8 triplet
    CHECK_THAT(TapeDelayEffect::targetSeconds(values.plain, 120.0), WithinAbs(1.0 / 6.0, 1e-6));

    // 1/1 at 20 bpm would be 12 s: held inside the buffer.
    values.set("Sync", 9.0f);
    CHECK(TapeDelayEffect::targetSeconds(values.plain, 20.0) < TapeDelayEffect::kMaxDelaySeconds);
}

TEST_CASE("Tape delay: each repeat is Feedback times the one before", "[fx][delay]")
{
    for (const auto feedback : { 30.0f, 50.0f, 80.0f })
    {
        auto effect = makeEffect("tapeDelay", kSampleRate);
        auto values = clean();
        values.set("Time", 100.0f).set("Feedback", feedback);

        // A 20 ms burst at 1 kHz, small enough that the tanh is linear to 0.03 %.
        auto left = burst(48000, 960, 1000.0, 0.05f);
        auto right = left;
        render(*effect, values, left, right);

        const auto echo = [&left](int k)
        { return rms(std::span{ left }.subspan(static_cast<std::size_t>(k) * 4800, 960)); };

        for (int k = 2; k <= 4; ++k)
        {
            INFO("feedback " << feedback << " %, echo " << k);
            CHECK_THAT(echo(k) / echo(k - 1), WithinRel(feedback * 0.01f, 0.03f));
        }
    }
}

TEST_CASE("Tape delay: feedback above 100 percent saturates, and never exceeds full scale", "[fx][delay]")
{
    auto effect = makeEffect("tapeDelay", kSampleRate);
    auto values = clean();
    values.set("Time", 50.0f).set("Feedback", 110.0f);

    auto left = burst(static_cast<std::size_t>(kSampleRate * 10.0), 2400, 500.0, 0.5f);
    auto right = left;
    render(*effect, values, left, right);

    CHECK(allFinite(left));
    CHECK(peakMagnitude(left) <= 1.0f);
    // It sustains: at 110 % the loop holds itself up at the tanh's limit rather than dying away.
    CHECK(rms(std::span{ left }.last(48000)) > 0.1f);
}

TEST_CASE("Tape delay: a change of time glides, without a click", "[fx][delay]")
{
    auto effect = makeEffect("tapeDelay", kSampleRate);
    auto values = clean();
    values.set("Time", 300.0f).set("Feedback", 40.0f);

    std::vector<float> left(static_cast<std::size_t>(kSampleRate * 4.0));
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = 0.4f * static_cast<float>(
                             std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / kSampleRate));
    auto right = left;
    const auto inputStep = largestSampleStep(left);

    const auto half = left.size() / 2;
    std::vector<float> firstL(left.begin(), left.begin() + static_cast<std::ptrdiff_t>(half));
    std::vector<float> firstR = firstL;
    std::vector<float> secondL(left.begin() + static_cast<std::ptrdiff_t>(half), left.end());
    std::vector<float> secondR = secondL;

    render(*effect, values, firstL, firstR);
    values.set("Time", 600.0f);
    render(*effect, values, secondL, secondR);

    firstL.insert(firstL.end(), secondL.begin(), secondL.end());
    const auto step = largestSampleStep(firstL);

    // The echo, at up to 0.4 / (1 - 0.4) x the input's slope, bends in pitch as the tape speed
    // changes; it never jumps.
    INFO("input step " << inputStep << ", output step " << step);
    CHECK(step < 3.0f * inputStep);
}

TEST_CASE("Tape delay: Spread delays the right side by up to 30 ms", "[fx][delay]")
{
    auto effect = makeEffect("tapeDelay", kSampleRate);
    auto values = clean();
    values.set("Time", 100.0f).set("Feedback", 0.0f).set("Spread", 100.0f);

    std::vector<float> left(24000, 0.0f);
    left[0] = 0.1f;
    auto right = left;
    render(*effect, values, left, right);

    const auto peakOf = [](const std::vector<float>& x)
    {
        return std::distance(
            x.begin(),
            std::max_element(x.begin(), x.end(), [](float a, float b) { return std::abs(a) < std::abs(b); }));
    };

    CHECK_THAT(static_cast<double>(peakOf(right) - peakOf(left)), WithinAbs(0.030 * kSampleRate, 2.0));
}
