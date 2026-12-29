// BBD chorus measurements. The delay a chorus applies can be read off directly: feed it a slow
// ramp, x[n] = k n, and the output is k (n - D[n]) less the filters' constant group delay, so
// D[n] = n - y[n] / k sample by sample.

#include "FxTestUtils.h"

#include "core/fx/units/BbdChorus/BbdChorusEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>

using namespace relic;
using namespace relic::test;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr float kRampSlope = 1.0e-4f;

struct DelayTrace
{
    std::vector<float> left;
    std::vector<float> right;
};

/** The delay in samples each side applies, sample by sample, after a settling second. */
DelayTrace traceDelay(EffectValues values, int seconds)
{
    auto effect = makeEffect("bbdChorus", kSampleRate);
    values.set("Noise", 0.0f).set("Tone", 16000.0f);

    const auto n = static_cast<std::size_t>(kSampleRate) * static_cast<std::size_t>(seconds + 1);
    std::vector<float> left(n);
    for (std::size_t i = 0; i < n; ++i)
        left[i] = kRampSlope * static_cast<float>(i) - 10.0f; // centred, for float precision
    auto right = left;
    const auto input = left;

    render(*effect, values, left, right);

    DelayTrace trace;
    for (auto i = static_cast<std::size_t>(kSampleRate); i < n; ++i)
    {
        trace.left.push_back((input[i] - left[i]) / kRampSlope);
        trace.right.push_back((input[i] - right[i]) / kRampSlope);
    }
    return trace;
}

/** Mean spacing, in samples, of upward crossings of the trace's midpoint: the sweep's period. */
double meanPeriod(const std::vector<float>& d)
{
    const auto [lo, hi] = std::minmax_element(d.begin(), d.end());
    const auto mid = 0.5f * (*lo + *hi);
    std::vector<std::size_t> ups;
    for (std::size_t i = 1; i < d.size(); ++i)
        if (d[i - 1] < mid && d[i] >= mid)
            ups.push_back(i);

    REQUIRE(ups.size() >= 3);
    return static_cast<double>(ups.back() - ups.front()) / static_cast<double>(ups.size() - 1);
}

} // namespace

TEST_CASE("BBD chorus: mode I sweeps its delay by the set depth around its centre, at the set rate",
          "[fx][chorus]")
{
    EffectValues values{ BbdChorusEffect::describe() };
    values.set("Mode", 0.0f).set("Rate", 2.0f).set("Depth", 100.0f).set("Width", 100.0f);
    const auto trace = traceDelay(values, 3);

    const auto [lo, hi] = std::minmax_element(trace.left.begin(), trace.left.end());
    const auto msToSamples = static_cast<float>(kSampleRate) * 0.001f;

    // +/- 1.85 ms around 3.5 ms: 88.8 samples either side of 168, plus about 1.35 samples of
    // group delay from the two 2-pole lowpasses at 16 kHz.
    INFO("delay " << *lo << " to " << *hi << " samples");
    CHECK_THAT(*hi - *lo, WithinAbs(2.0f * 1.85f * msToSamples, 1.0));
    CHECK_THAT(0.5f * (*hi + *lo), WithinAbs(3.5f * msToSamples + 1.35f, 1.0));
    CHECK_THAT(meanPeriod(trace.left), WithinRel(kSampleRate / 2.0, 0.005));

    // At full Width the right side sweeps in opposition: the two delays sum to a constant.
    float spread = 0.0f;
    const auto sum0 = trace.left[0] + trace.right[0];
    for (std::size_t i = 0; i < trace.left.size(); ++i)
        spread = std::max(spread, std::abs(trace.left[i] + trace.right[i] - sum0));
    CHECK(spread < 1.0f);
}

TEST_CASE("BBD chorus: Width 0 sweeps both sides together, and Depth 0 holds the delay still", "[fx][chorus]")
{
    SECTION("width 0")
    {
        EffectValues values{ BbdChorusEffect::describe() };
        values.set("Width", 0.0f).set("Depth", 100.0f);
        const auto trace = traceDelay(values, 1);
        CHECK(trace.left == trace.right);
    }

    SECTION("depth 0")
    {
        EffectValues values{ BbdChorusEffect::describe() };
        values.set("Depth", 0.0f);
        const auto trace = traceDelay(values, 1);
        const auto [lo, hi] = std::minmax_element(trace.left.begin(), trace.left.end());
        CHECK(*hi - *lo < 0.05f);
    }
}

TEST_CASE("BBD chorus: II sweeps 1.6 times deeper than I", "[fx][chorus]")
{
    const auto excursion = [](float mode)
    {
        EffectValues values{ BbdChorusEffect::describe() };
        values.set("Mode", mode).set("Rate", 2.0f).set("Depth", 100.0f);
        const auto trace = traceDelay(values, 2);
        const auto [lo, hi] = std::minmax_element(trace.left.begin(), trace.left.end());
        return *hi - *lo;
    };

    CHECK_THAT(excursion(1.0f) / excursion(0.0f), WithinRel(1.6f, 0.01f));
}

TEST_CASE("BBD chorus: Tone sets the band limit of the delayed signal", "[fx][chorus]")
{
    // A 12 kHz tone through Depth 0: against Tone at 16 kHz, Tone at 3 kHz takes it down by the
    // four poles' 24 dB/oct over two octaves, about 48 dB (less a little near the corner).
    const auto level = [](float tone)
    {
        auto effect = makeEffect("bbdChorus", kSampleRate);
        EffectValues values{ effect->descriptor() };
        values.set("Depth", 0.0f).set("Noise", 0.0f).set("Tone", tone);
        std::vector<float> left(48000);
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 12000.0 *
                                                         static_cast<double>(i) / kSampleRate));
        auto right = left;
        render(*effect, values, left, right);
        return rms(std::span{ left }.subspan(24000));
    };

    const auto drop = dsp::gainToDb(level(3000.0f) / level(16000.0f));
    INFO("drop " << drop << " dB");
    CHECK(drop < -40.0f);
}

TEST_CASE("BBD chorus: the hiss follows the signal, as a compander makes it", "[fx][chorus]")
{
    // Depth 0, Noise 100: the hiss with a loud input is several times the hiss with none.
    const auto hissWith = [](float level)
    {
        auto effect = makeEffect("bbdChorus", kSampleRate);
        EffectValues values{ effect->descriptor() };
        values.set("Depth", 0.0f).set("Noise", 100.0f).set("Tone", 16000.0f);
        std::vector<float> left(48000, level);
        auto right = left;
        render(*effect, values, left, right);
        // The constant input passes as DC; what varies is the hiss.
        const std::span tail{ left.begin() + 24000, left.end() };
        const auto mean = dcOffset(tail);
        double sum = 0.0;
        for (const auto x : tail)
            sum += static_cast<double>((x - mean) * (x - mean));
        return std::sqrt(sum / static_cast<double>(tail.size()));
    };

    const auto quiet = hissWith(0.0f);
    const auto loud = hissWith(0.5f);
    INFO("hiss " << quiet << " silent, " << loud << " loud");
    CHECK(quiet > 0.0);
    CHECK(loud > 4.0 * quiet);
}
