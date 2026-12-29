// Plate reverb measurements: decay time rises with Decay, Damping darkens the tail, the two outputs
// are decorrelated (and identical at Width 0), and Pre-Delay holds back the onset.

#include "FxTestUtils.h"

#include "core/fx/units/PlateReverb/PlateReverbEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

struct Response
{
    std::vector<float> left;
    std::vector<float> right;
};

Response impulseResponse(const EffectValues& values, double seconds)
{
    auto effect = makeEffect("plateReverb", kSampleRate);
    Response r;
    r.left.assign(static_cast<std::size_t>(kSampleRate * seconds), 0.0f);
    r.left[0] = 1.0f;
    r.right = r.left;
    render(*effect, values, r.left, r.right);
    return r;
}

/** Seconds for the energy, in 50 ms windows, to fall 30 dB below its peak window (T30). */
double t30(const std::vector<float>& x)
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
    const auto threshold = *peak * 1.0e-3;
    const auto below = std::find_if(peak, energy.end(), [threshold](double e) { return e < threshold; });
    REQUIRE(below != energy.end());
    return static_cast<double>(std::distance(peak, below)) * kWindow / kSampleRate;
}

/** Total power, in dB, of the spectrum's bins from @p loHz to @p hiHz. */
double bandPowerDb(const Spectrum& spectrum, double loHz, double hiHz)
{
    double power = 0.0;
    for (int bin = spectrum.binFor(loHz); bin <= spectrum.binFor(hiHz); ++bin)
    {
        const auto magnitude =
            static_cast<double>(dsp::dbToGain(spectrum.magnitudeDb[static_cast<std::size_t>(bin)]));
        power += magnitude * magnitude;
    }
    return 10.0 * std::log10(power + 1.0e-30);
}

double correlation(std::span<const float> a, std::span<const float> b)
{
    double ab = 0.0;
    double aa = 0.0;
    double bb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        ab += static_cast<double>(a[i]) * static_cast<double>(b[i]);
        aa += static_cast<double>(a[i]) * static_cast<double>(a[i]);
        bb += static_cast<double>(b[i]) * static_cast<double>(b[i]);
    }
    return ab / std::sqrt(aa * bb);
}

} // namespace

TEST_CASE("Plate: the tank's gain never reaches 1", "[fx][plate]")
{
    CHECK(PlateReverbEffect::decayGain(0.0f) > 0.0f);
    CHECK(PlateReverbEffect::decayGain(100.0f) < 1.0f);
    CHECK(PlateReverbEffect::decayGain(150.0f) == PlateReverbEffect::decayGain(100.0f));
    CHECK(PlateReverbEffect::decayGain(30.0f) < PlateReverbEffect::decayGain(60.0f));
}

TEST_CASE("Plate: the decay time rises with Decay and with Size", "[fx][plate]")
{
    const auto decayTime = [](float decay, float size)
    {
        EffectValues values{ PlateReverbEffect::describe() };
        values.set("Decay", decay).set("Size", size).set("Pre-Delay", 0.0f).set("Damping", 18000.0f);
        return t30(impulseResponse(values, 12.0).left);
    };

    const auto shortTail = decayTime(20.0f, 50.0f);
    const auto longTail = decayTime(70.0f, 50.0f);
    const auto biggerRoom = decayTime(70.0f, 100.0f);
    INFO("T30: decay 20 % " << shortTail << " s, decay 70 % " << longTail << " s, size 100 % " << biggerRoom
                            << " s");

    CHECK(shortTail < 1.0);
    CHECK(longTail > 2.0 * shortTail);
    CHECK(biggerRoom > 1.2 * longTail);
}

TEST_CASE("Plate: Damping darkens the tail", "[fx][plate]")
{
    const auto brightness = [](float damping)
    {
        EffectValues values{ PlateReverbEffect::describe() };
        values.set("Damping", damping).set("Decay", 60.0f).set("Pre-Delay", 0.0f);
        const auto response = impulseResponse(values, 2.0);
        // A second of tail, from half a second in.
        const auto spectrum = analyse(std::span{ response.left }.subspan(24000, 32768), kSampleRate);
        return bandPowerDb(spectrum, 6000.0, 12000.0) - bandPowerDb(spectrum, 200.0, 1000.0);
    };

    const auto bright = brightness(18000.0f);
    const auto dark = brightness(1500.0f);
    INFO("high band relative to low: " << bright << " dB bright, " << dark << " dB dark");
    CHECK(dark < bright - 10.0);
}

TEST_CASE("Plate: the outputs are decorrelated, and identical at Width 0", "[fx][plate]")
{
    EffectValues values{ PlateReverbEffect::describe() };
    values.set("Pre-Delay", 0.0f);

    const auto wide = impulseResponse(values.set("Width", 100.0f), 2.0);
    const auto c = correlation(std::span{ wide.left }.subspan(4800), std::span{ wide.right }.subspan(4800));
    INFO("correlation " << c);
    CHECK(std::abs(c) < 0.3);

    const auto mono = impulseResponse(values.set("Width", 0.0f), 2.0);
    CHECK(mono.left == mono.right);
}

TEST_CASE("Plate: Pre-Delay holds back the onset", "[fx][plate]")
{
    for (const auto ms : { 0.0f, 100.0f })
    {
        EffectValues values{ PlateReverbEffect::describe() };
        values.set("Pre-Delay", ms);
        const auto response = impulseResponse(values, 0.5);
        const auto onset = std::distance(response.left.begin(),
                                         std::find_if(response.left.begin(),
                                                      response.left.end(),
                                                      [](float x) { return std::abs(x) > 1.0e-6f; }));

        // The shortest path is the pre-delay, the input diffusers' direct terms and the first
        // output tap, 266 paper samples into the first tank delay: 429 samples at Size 50 %.
        INFO("pre-delay " << ms << " ms, onset at " << onset);
        const auto preDelaySamples = static_cast<double>(ms) * 0.001 * kSampleRate;
        CHECK(static_cast<double>(onset) >= preDelaySamples);
        CHECK(static_cast<double>(onset) <= preDelaySamples + 600.0);
    }
}
