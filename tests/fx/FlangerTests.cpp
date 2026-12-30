// Flanger measurements: held still, it is the predicted comb (half the input plus half the line,
// around a feedback loop of the line plus one sample); in through-zero mode at Depth 0 the two
// paths are the same and the output is the input delayed by Manual, with no comb at all; the
// sweep moves the delay down from Manual by up to 90 % in normal mode.

#include "FxTestUtils.h"

#include "core/fx/units/Flanger/FlangerEffect.h"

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
constexpr float kManualMs = 1.0f; // 48 samples

double predictedGain(double feedback, double hz)
{
    const auto w = 2.0 * std::numbers::pi * hz / kSampleRate;
    const auto d = static_cast<double>(kManualMs) * 0.001 * kSampleRate;
    const auto line = std::polar(1.0, -w * d);
    const auto z1 = std::polar(1.0, -w);
    // u = x + k * wet[n-1]; wet = u delayed by d.
    const auto wet = line / (1.0 - feedback * line * z1);
    return std::abs(0.5 * (1.0 + wet));
}

EffectValues still(float feedbackPercent, bool throughZero)
{
    EffectValues values{ FlangerEffect::describe() };
    values.set("Depth", 0.0f)
        .set("Manual", kManualMs)
        .set("Feedback", feedbackPercent)
        .set("Through Zero", throughZero ? 1.0f : 0.0f)
        .set("Width", 0.0f);
    return values;
}

} // namespace

TEST_CASE("Flanger: held still, the response is the predicted comb", "[fx][flanger]")
{
    for (const auto feedbackPercent : { 0.0f, 50.0f, -50.0f, 90.0f })
    {
        for (const auto hz : { 100.0, 500.0, 1000.0, 1500.0, 4000.0 })
        {
            INFO("feedback " << feedbackPercent << " %, " << hz << " Hz");
            auto effect = makeEffect("flanger");
            const auto measured =
                steadySineGain(*effect, still(feedbackPercent, false), hz, 0.001f, kSampleRate, 1.0);
            const auto expected = predictedGain(static_cast<double>(feedbackPercent) * 0.01, hz);
            CHECK(std::abs(static_cast<double>(measured) - expected) < 1.0e-3 + 1.0e-3 * expected);
        }
    }

    // The first notch of a 1 ms comb is at 500 Hz: half a cycle of delay.
    auto effect = makeEffect("flanger");
    CHECK(steadySineGain(*effect, still(0.0f, false), 500.0, 0.5f, kSampleRate, 2.0) < 1.0e-3f);
}

TEST_CASE("Flanger: through zero at Depth 0 is a plain delay of Manual, with no comb", "[fx][flanger]")
{
    auto effect = makeEffect("flanger");
    std::vector<float> left(1000, 0.0f);
    left[10] = 1.0f;
    auto right = left;
    render(*effect, still(0.0f, true), left, right);

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        INFO("sample " << i);
        CHECK(std::abs(left[i] - (i == 58 ? 1.0f : 0.0f)) < 1.0e-5f);
    }
}

TEST_CASE("Flanger: the sweep takes the delay from Manual down by Depth", "[fx][flanger]")
{
    // Normal mode, no feedback: the comb's first notch is at 1 / (2 delay). At full Depth the delay
    // sweeps from Manual (notch at 500 Hz for 1 ms) down to a tenth of it (notch at 5 kHz), so a
    // 500 Hz tone is notched once per sweep and a 5 kHz tone once per sweep too.
    auto effect = makeEffect("flanger");
    EffectValues values{ FlangerEffect::describe() };
    values.set("Depth", 100.0f)
        .set("Manual", kManualMs)
        .set("Feedback", 0.0f)
        .set("Rate", 1.0f)
        .set("Width", 0.0f);

    // The quietest stretch of output while the notch sweeps over a tone. The window holds a whole
    // number of the tone's half cycles, so its RMS does not depend on where it starts, and is short
    // enough that the notch moves little within it.
    const auto minimumOver = [&](double hz, std::size_t window)
    {
        effect->reset();
        std::vector<float> left(96000);
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz *
                                                         static_cast<double>(i) / kSampleRate));
        auto right = left;
        render(*effect, values, left, right);

        float quietest = 1.0f;
        for (std::size_t start = 48000; start + window < left.size(); start += 4)
            quietest = std::min(quietest, rms(std::span{ left }.subspan(start, window)));
        return quietest / (0.5f / std::numbers::sqrt2_v<float>);
    };

    CHECK(minimumOver(500.0, 48) < 0.05f);  // one half cycle
    CHECK(minimumOver(4500.0, 16) < 0.05f); // three half cycles
    // Below the longest delay's first notch (500 Hz) a tone is never notched: at most cos(pi f d).
    CHECK(minimumOver(150.0, 160) > 0.85f); // one half cycle
}
