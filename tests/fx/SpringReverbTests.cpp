// Spring reverb measurements: a tone burst's first trip arrives after the spring's transit plus
// the dispersion chain's group delay at the tone's frequency, so lows trail highs by what the
// chain's formula predicts and Drip widens the gap; the decay time follows Decay; Shake kicks the
// tank only when it rises; Width 0 is mono.

#include "FxTestUtils.h"

#include "core/fx/units/SpringReverb/SpringReverbEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

EffectValues open(float drip)
{
    EffectValues values{ SpringReverbEffect::describe() };
    values.set("Drip", drip)
        .set("Tone", 8000.0f)
        .set("Low Cut", 20.0f)
        .set("Width", 100.0f)
        .set("Decay", 1.0f);
    return values;
}

/** When a 2 ms Gaussian tone burst centred at 10 ms first comes back on the left, which hears
    spring 1 first: the peak of its envelope (RMS over one period of the tone) within 5 ms of
    @p expectedMs. */
double arrivalMs(const EffectValues& values, double hz, double expectedMs)
{
    auto effect = makeEffect("springReverb");
    std::vector<float> left(9600, 0.0f);
    constexpr double kCentre = 0.010;
    constexpr double kSigma = 0.002;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const auto t = static_cast<double>(i) / kSampleRate;
        left[i] = static_cast<float>(std::exp(-0.5 * std::pow((t - kCentre) / kSigma, 2.0)) *
                                     std::sin(2.0 * std::numbers::pi * hz * t));
    }
    auto right = left;
    render(*effect, values, left, right);

    const auto period = static_cast<std::size_t>(std::round(kSampleRate / hz));
    const auto from = static_cast<std::size_t>((kCentre * 1000.0 + expectedMs - 5.0) * 48.0);
    const auto to = static_cast<std::size_t>((kCentre * 1000.0 + expectedMs + 5.0) * 48.0);
    std::size_t best = from;
    float bestLevel = 0.0f;
    for (std::size_t i = from; i < to; ++i)
    {
        const auto level = rms(std::span{ left }.subspan(i - period / 2, period));
        if (level > bestLevel)
        {
            bestLevel = level;
            best = i;
        }
    }
    return static_cast<double>(best) / 48.0 - kCentre * 1000.0;
}

double t30Seconds(const std::vector<float>& x)
{
    constexpr std::size_t kWindow = 2400;
    std::vector<double> energy;
    for (std::size_t start = 0; start + kWindow <= x.size(); start += kWindow)
    {
        double e = 0.0;
        for (std::size_t i = start; i < start + kWindow; ++i)
            e += static_cast<double>(x[i]) * static_cast<double>(x[i]);
        energy.push_back(e);
    }
    const auto peak = std::max_element(energy.begin(), energy.end());
    const auto below = std::find_if(peak, energy.end(), [&peak](double e) { return e < *peak * 1.0e-3; });
    REQUIRE(below != energy.end());
    return static_cast<double>(std::distance(peak, below)) * kWindow / kSampleRate;
}

} // namespace

TEST_CASE("Spring: each trip's lows trail its highs by the dispersion chain's delay", "[fx][spring]")
{
    const auto transitMs = static_cast<double>(SpringReverbEffect::kTransitMs[0]);

    for (const auto drip : { 0.0f, 100.0f })
    {
        const auto a = SpringReverbEffect::coefficientFor(drip);
        for (const auto hz : { 300.0, 3000.0 })
        {
            const auto expected =
                transitMs + SpringReverbEffect::chainDelaySamples(a, hz, kSampleRate) / 48.0;
            const auto measured = arrivalMs(open(drip), hz, expected);
            INFO("Drip " << drip << " %, " << hz << " Hz: expected " << expected << " ms, measured "
                         << measured);
            // Within a millisecond: the tone and low-cut filters' own group delay, and the burst.
            CHECK(std::abs(measured - expected) < 1.0);
        }
    }

    // At Drip 100 % the lows trail by over 13 ms each trip; at 0 % by under 1.
    const auto gap = [](float drip)
    {
        const auto a = SpringReverbEffect::coefficientFor(drip);
        return (SpringReverbEffect::chainDelaySamples(a, 300.0, kSampleRate) -
                SpringReverbEffect::chainDelaySamples(a, 3000.0, kSampleRate)) /
               48.0;
    };
    CHECK(gap(100.0f) > 13.0);
    CHECK(gap(0.0f) < 1.0);
}

TEST_CASE("Spring: the decay time follows Decay", "[fx][spring]")
{
    const auto t30For = [](float decaySeconds)
    {
        auto effect = makeEffect("springReverb");
        auto values = open(60.0f);
        values.set("Decay", decaySeconds).set("Tone", 4000.0f);
        std::vector<float> left(static_cast<std::size_t>(kSampleRate * (decaySeconds + 1.0)), 0.0f);
        left[0] = 1.0f;
        auto right = left;
        render(*effect, values, left, right);
        return t30Seconds(left);
    };

    for (const auto decay : { 1.0f, 3.0f })
    {
        const auto t30 = t30For(decay);
        WARN("Decay " << decay << " s: T30 " << t30 << " s");
        CHECK(std::abs(2.0 * t30 - static_cast<double>(decay)) < 0.25 * static_cast<double>(decay));
    }
}

TEST_CASE("Spring: Shake kicks the tank when it rises, and only then", "[fx][spring]")
{
    const auto output = [](bool rise)
    {
        auto effect = makeEffect("springReverb");
        auto values = open(60.0f);
        values.set("Shake", rise ? 0.0f : 100.0f);
        std::vector<float> left(256, 0.0f);
        auto right = left;
        render(*effect, values, left, right);
        values.set("Shake", 100.0f);
        std::vector<float> tail(48000, 0.0f);
        auto tailRight = tail;
        render(*effect, values, tail, tailRight);
        return rms(tail);
    };

    CHECK(output(true) > 1.0e-3f);
    CHECK(output(false) == 0.0f);
}

TEST_CASE("Spring: Width 0 is mono", "[fx][spring]")
{
    auto effect = makeEffect("springReverb");
    auto values = open(60.0f);
    values.set("Width", 0.0f);
    std::vector<float> left(24000, 0.0f);
    left[0] = 1.0f;
    auto right = left;
    render(*effect, values, left, right);
    CHECK(left == right);
}
