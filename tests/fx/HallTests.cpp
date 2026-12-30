// Hall measurements: the decay time is the set Decay, since every line loses what its length
// calls for; Damping shortens the highs' decay; the outputs are decorrelated; Pre-Delay holds back
// the onset.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/Hall/HallEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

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

Response impulseResponse(const EffectValues& values, double seconds, double sampleRate = kSampleRate)
{
    auto effect = makeEffect("hall", sampleRate);
    Response r;
    r.left.assign(static_cast<std::size_t>(sampleRate * seconds), 0.0f);
    r.left[0] = 1.0f;
    r.right = r.left;
    render(*effect, values, r.left, r.right);
    return r;
}

/** Energy in 50 ms windows; seconds from the loudest window until 30 dB below it. */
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

EffectValues still(float decay)
{
    EffectValues values{ HallEffect::describe() };
    values.set("Decay", decay)
        .set("Damping", 0.0f)
        .set("Modulation", 0.0f)
        .set("Pre-Delay", 0.0f)
        .set("Low Cut", 20.0f);
    return values;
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

TEST_CASE("Hall: the decay time is the set Decay", "[fx][hall]")
{
    for (const auto decay : { 1.0f, 2.5f, 6.0f })
    {
        const auto r = impulseResponse(still(decay), static_cast<double>(decay) * 0.75 + 0.5);
        const auto t30 = t30Seconds(r.left);
        WARN("Decay " << decay << " s: T30 " << t30 << " s");
        // T30 is half of T60; 50 ms windows bound the reading to +/- 0.05 s.
        CHECK(std::abs(t30 - 0.5 * static_cast<double>(decay)) < 0.05 + 0.05 * static_cast<double>(decay));
    }
}

TEST_CASE("Hall: Damping shortens the highs' decay, alike at every sample rate", "[fx][hall]")
{
    const auto highOverLow = [](float damping, double sampleRate)
    {
        auto values = still(2.5f);
        values.set("Damping", damping);
        const auto r = impulseResponse(values, 1.5, sampleRate);
        // The 0.68 s of tail from 0.5 s on, by when the highs have fallen behind: 2^15 samples at
        // 48 kHz, 2^16 at 96 kHz, so both rates see the same stretch.
        const auto doubled = sampleRate > kSampleRate;
        const auto start = static_cast<std::size_t>(sampleRate * 0.5);
        const auto length = std::size_t{ doubled ? 65536U : 32768U };
        const auto spectrum =
            analyse(std::span{ r.left }.subspan(start, length), sampleRate, doubled ? 16 : 15);
        double low = 0.0;
        double high = 0.0;
        for (int bin = spectrum.binFor(200.0); bin <= spectrum.binFor(1000.0); ++bin)
            low += std::pow(10.0,
                            static_cast<double>(spectrum.magnitudeDb[static_cast<std::size_t>(bin)]) / 10.0);
        for (int bin = spectrum.binFor(6000.0); bin <= spectrum.binFor(12000.0); ++bin)
            high += std::pow(10.0,
                             static_cast<double>(spectrum.magnitudeDb[static_cast<std::size_t>(bin)]) / 10.0);
        return 10.0 * std::log10(high / low);
    };

    const auto bright = highOverLow(0.0f, kSampleRate);
    const auto dark = highOverLow(80.0f, kSampleRate);
    const auto darkAt96 = highOverLow(80.0f, 96000.0);
    WARN("6-12 kHz over 200 Hz-1 kHz in the tail: " << bright << " dB at Damping 0, " << dark
                                                    << " dB at 80 %, " << darkAt96
                                                    << " dB at 80 % and 96 kHz");
    CHECK(dark < bright - 15.0);
    // Damping is set at 8 kHz, not at Nyquist, so doubling the rate barely changes it.
    CHECK(std::abs(darkAt96 - dark) < 3.0);
}

TEST_CASE("Hall: the outputs are decorrelated, and identical at Width 0", "[fx][hall]")
{
    const auto r = impulseResponse(still(2.5f), 1.0);
    const auto c =
        correlation(std::span{ r.left }.subspan(4800, 24000), std::span{ r.right }.subspan(4800, 24000));
    WARN("tail correlation " << c);
    CHECK(std::abs(c) < 0.2);

    auto values = still(2.5f);
    values.set("Width", 0.0f);
    const auto mono = impulseResponse(values, 0.5);
    CHECK(mono.left == mono.right);
}

TEST_CASE("Hall: Pre-Delay holds back the onset", "[fx][hall]")
{
    const auto onset = [](float preDelayMs)
    {
        auto values = still(2.5f);
        values.set("Pre-Delay", preDelayMs);
        const auto r = impulseResponse(values, 0.5);
        const auto first =
            std::find_if(r.left.begin(), r.left.end(), [](float x) { return std::abs(x) > 1.0e-4f; });
        return std::distance(r.left.begin(), first);
    };

    const auto without = onset(0.0f);
    CHECK(onset(100.0f) - without == 4800);
}
