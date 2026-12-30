// Rotary measurements: the rotors move between speeds as one-poles with their own time constants,
// scaled by Ramp; a horn-band tone's level swings by the horn's directivity at the horn's speed and a
// drum-band tone's by the drum's at the drum's; the horn's Doppler moves a tone's pitch by
// 2 pi f_rotor x depth of itself; Width 0 is mono.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/Rotary/RotaryEffect.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

EffectValues speed(RotaryEffect::Speed s, float ramp = 50.0f)
{
    EffectValues values{ RotaryEffect::describe() };
    values.set("Speed", static_cast<float>(s)).set("Ramp", ramp);
    return values;
}

std::vector<float> tone(double hz, double seconds)
{
    const auto n = static_cast<std::size_t>(kSampleRate * seconds);
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i)
        x[i] = 0.1f * static_cast<float>(
                          std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / kSampleRate));
    return x;
}

/** Runs @p samples of silence through @p effect, so the rotors move without a signal. */
void idle(RotaryEffect& effect, const EffectValues& values, std::size_t samples)
{
    std::vector<float> left(samples, 0.0f);
    auto right = left;
    render(effect, values, left, right);
}

/** The level in 5 ms windows (whole cycles of the tones used): max over min, in dB, and the number
    of level peaks, after the first second. */
struct Swing
{
    double rangeDb;
    int peaks;
};

Swing levelSwing(const std::vector<float>& x, std::size_t window)
{
    std::vector<double> level;
    for (auto start = static_cast<std::size_t>(kSampleRate); start + window <= x.size(); start += window)
        level.push_back(static_cast<double>(rms(std::span{ x }.subspan(start, window))));

    const auto [lo, hi] = std::minmax_element(level.begin(), level.end());
    int peaks = 0;
    for (std::size_t i = 2; i + 2 < level.size(); ++i)
        if (level[i] >= level[i - 1] && level[i] > level[i + 1] && level[i] >= level[i - 2] &&
            level[i] > level[i + 2] && level[i] > 0.5 * (*lo + *hi))
            ++peaks;
    return { 20.0 * std::log10(*hi / *lo), peaks };
}

} // namespace

TEST_CASE("Rotary: the rotors change speed as one-poles with their own time constants", "[fx][rotary]")
{
    for (const auto ramp : { 50.0f, 100.0f })
    {
        const auto scale = std::exp2((static_cast<double>(ramp) - 50.0) / 50.0);
        INFO("Ramp " << ramp << " %");

        auto effect = makeEffect("rotary");
        auto& rotary = dynamic_cast<RotaryEffect&>(*effect);
        const auto fast = speed(RotaryEffect::Speed::Fast, ramp);

        const auto hornSamples =
            static_cast<std::size_t>(std::lround(RotaryEffect::kHornTau * scale * kSampleRate));
        idle(rotary, fast, hornSamples);
        const auto hornExpected =
            RotaryEffect::kHornHz[0] +
            (RotaryEffect::kHornHz[1] - RotaryEffect::kHornHz[0]) * (1.0 - std::exp(-1.0));
        CHECK(std::abs(rotary.hornRateHz() - hornExpected) < 1.0e-3 * hornExpected);

        const auto drumSamples =
            static_cast<std::size_t>(std::lround(RotaryEffect::kDrumTau * scale * kSampleRate));
        idle(rotary, fast, drumSamples - hornSamples);
        const auto drumExpected =
            RotaryEffect::kDrumHz[0] +
            (RotaryEffect::kDrumHz[1] - RotaryEffect::kDrumHz[0]) * (1.0 - std::exp(-1.0));
        CHECK(std::abs(rotary.drumRateHz() - drumExpected) < 1.0e-3 * drumExpected);
    }

    // Stop: both rotors brake towards standstill.
    auto effect = makeEffect("rotary");
    auto& rotary = dynamic_cast<RotaryEffect&>(*effect);
    idle(rotary, speed(RotaryEffect::Speed::Stop), static_cast<std::size_t>(kSampleRate * 30.0));
    CHECK(rotary.hornRateHz() < 1.0e-6);
    CHECK(rotary.drumRateHz() < 1.0e-3);
}

TEST_CASE("Rotary: each band's level swings by its rotor's directivity, at its rotor's speed", "[fx][rotary]")
{
    struct Case
    {
        double hz;
        double rotorHz;
        float am;
    };

    for (const auto c : { Case{ 4000.0, RotaryEffect::kHornHz[0], RotaryEffect::kHornAm },
                          Case{ 100.0, RotaryEffect::kDrumHz[0], RotaryEffect::kDrumAm } })
    {
        constexpr double kSeconds = 7.0;
        auto effect = makeEffect("rotary");
        auto left = tone(c.hz, kSeconds);
        auto right = left;
        render(*effect, speed(RotaryEffect::Speed::Slow), left, right);

        // A whole number of the tone's cycles: 5 ms at 4 kHz, 10 ms at 100 Hz.
        const auto window = static_cast<std::size_t>(c.hz > 1000.0 ? 240 : 480);
        const auto swing = levelSwing(left, window);
        const auto expectedDb = -20.0 * std::log10(1.0 - static_cast<double>(c.am));
        const auto expectedPeaks = static_cast<int>(std::floor((kSeconds - 1.0) * c.rotorHz));
        INFO(c.hz << " Hz: swing " << swing.rangeDb << " dB (predicted " << expectedDb << "), " << swing.peaks
                  << " peaks (predicted about " << expectedPeaks << ")");
        CHECK(std::abs(swing.rangeDb - expectedDb) < 0.5);
        CHECK(std::abs(swing.peaks - expectedPeaks) <= 1);
    }
}

TEST_CASE("Rotary: the horn's Doppler moves a tone's pitch by 2 pi f_rotor x depth", "[fx][rotary]")
{
    auto effect = makeEffect("rotary");
    auto& rotary = dynamic_cast<RotaryEffect&>(*effect);
    const auto fast = speed(RotaryEffect::Speed::Fast);
    idle(rotary, fast, static_cast<std::size_t>(kSampleRate * 10.0)); // fully spun up

    constexpr double kHz = 4000.0;
    auto left = tone(kHz, 2.0);
    auto right = left;
    render(*effect, fast, left, right);

    // Instantaneous frequency from upward zero crossings, interpolated, averaged over 8 cycles.
    std::vector<double> crossings;
    for (std::size_t i = 1; i < left.size(); ++i)
        if (left[i - 1] < 0.0f && left[i] >= 0.0f)
            crossings.push_back(static_cast<double>(i - 1) +
                                static_cast<double>(left[i - 1] / (left[i - 1] - left[i])));

    // From 100 ms on: the tone starts abruptly into the crossover filters and an empty delay line,
    // and the first few crossings measure that onset, not the rotor.
    double lo = 1.0e9;
    double hi = 0.0;
    for (std::size_t k = 400; k < crossings.size(); ++k)
    {
        const auto f = 8.0 * kSampleRate / (crossings[k] - crossings[k - 8]);
        lo = std::min(lo, f);
        hi = std::max(hi, f);
    }

    const auto expected = 2.0 * std::numbers::pi * rotary.hornRateHz() *
                          static_cast<double>(RotaryEffect::kHornDopplerMs) * 0.001;
    const auto measured = 0.5 * (hi - lo) / kHz;
    WARN("4 kHz on the fast horn: pitch swings +/- " << measured * 100.0 << " %, predicted "
                                                     << expected * 100.0);
    CHECK(std::abs(measured - expected) < 0.1 * expected);
}

TEST_CASE("Rotary: Width 0 is mono, and Balance takes out the drum", "[fx][rotary]")
{
    auto effect = makeEffect("rotary");
    auto values = speed(RotaryEffect::Speed::Fast);
    values.set("Width", 0.0f);
    auto left = tone(300.0, 1.0);
    auto right = left;
    render(*effect, values, left, right);
    CHECK(left == right);

    auto hornOnly = speed(RotaryEffect::Speed::Slow);
    hornOnly.set("Balance", 100.0f);
    auto drumless = makeEffect("rotary");
    // 100 Hz is the drum's: with it out, what remains is the horn's highpass, 4 octaves down.
    CHECK(dsp::gainToDb(steadySineGain(*drumless, hornOnly, 100.0, 0.1f)) < -40.0f);
}
