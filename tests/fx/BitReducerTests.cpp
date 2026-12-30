// Bit reducer measurements: the quantisation error is the step's sqrt(1/12) as for any uniform
// quantiser; mu-law trades loud-signal accuracy for quiet-signal accuracy; the held value changes
// exactly Rate times a second; without its filters a tone above Rate / 2 folds to |f - Rate|, and
// with them the fold is cut by exactly the two filters' response.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/BitReducer/BitReducerEffect.h"
#include "core/util/Rng.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

EffectValues settings(float bits, float rate, bool companded = false, bool filtered = false)
{
    EffectValues values{ BitReducerEffect::describe() };
    values.set("Bits", bits)
        .set("Rate", rate)
        .set("Mode", companded ? 1.0f : 0.0f)
        .set("Filter", filtered ? 1.0f : 0.0f);
    return values;
}

std::vector<float> sine(double hz, float amplitude, std::size_t n)
{
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i)
        x[i] = amplitude * static_cast<float>(
                               std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / kSampleRate));
    return x;
}

/** RMS of (output - input) for a sine through the unit at the host rate, so only the bits act. */
double quantisationError(float bits, bool companded, float amplitude)
{
    auto effect = makeEffect("bitReducer");
    auto left = sine(997.0, amplitude, 48000);
    const auto input = left;
    auto right = left;
    render(*effect, settings(bits, static_cast<float>(kSampleRate), companded), left, right);
    double e = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
        e += std::pow(static_cast<double>(left[i]) - static_cast<double>(input[i]), 2.0);
    return std::sqrt(e / static_cast<double>(left.size()));
}

double levelDbAt(const std::vector<float>& x, double hz)
{
    const auto spectrum = analyse(std::span{ x }.subspan(8192, 32768), kSampleRate);
    return static_cast<double>(spectrum.magnitudeDb[static_cast<std::size_t>(spectrum.binFor(hz))]);
}

/** Two cascaded 12 dB/oct Butterworth sections at @p cornerHz, prewarped TPT: each is
    1 / sqrt(1 + w^4), so the pair is 1 / (1 + w^4), -6 dB at the corner. Not a 4th-order
    Butterworth, whose 1 / sqrt(1 + w^8) is -3 dB there. */
double twoSectionsDb(double hz, double cornerHz)
{
    const auto w =
        std::tan(std::numbers::pi * hz / kSampleRate) / std::tan(std::numbers::pi * cornerHz / kSampleRate);
    return -20.0 * std::log10(1.0 + std::pow(w, 4.0));
}

} // namespace

TEST_CASE("Bit reducer: the quantisation error is the step over sqrt 12", "[fx][bits]")
{
    for (const auto bits : { 6.0f, 8.0f, 12.0f })
    {
        const auto step = 1.0 / std::exp2(static_cast<double>(bits) - 1.0);
        const auto expected = step / std::sqrt(12.0);
        const auto measured = quantisationError(bits, false, 0.9f);
        INFO(bits << " bits: expected " << expected << ", measured " << measured);
        CHECK(std::abs(measured - expected) < 0.05 * expected);
    }

    // Mid-tread: 1 bit is -1, 0 or +1, and nothing else.
    for (const auto x : { -0.9f, -0.4f, 0.0f, 0.3f, 0.7f })
    {
        const auto q = BitReducerEffect::quantise(x, 1.0f, BitReducerEffect::Mode::Linear);
        CHECK((q == -1.0f || q == 0.0f || q == 1.0f));
    }

    // 24 bits at the host rate: within half a step of the input.
    CHECK(quantisationError(24.0f, false, 0.9f) < 0.5 / std::exp2(23.0));
}

TEST_CASE("Bit reducer: mu-law is finer when quiet and coarser when loud", "[fx][bits]")
{
    const auto quietLinear = quantisationError(8.0f, false, 0.01f);
    const auto quietCompanded = quantisationError(8.0f, true, 0.01f);
    const auto loudLinear = quantisationError(8.0f, false, 0.9f);
    const auto loudCompanded = quantisationError(8.0f, true, 0.9f);
    WARN("8 bits, -40 dBFS: linear " << quietLinear << ", mu-law " << quietCompanded << "; -0.9 dBFS: linear "
                                     << loudLinear << ", mu-law " << loudCompanded);
    CHECK(quietCompanded < quietLinear * 0.25);
    CHECK(loudCompanded > loudLinear);
}

TEST_CASE("Bit reducer: the held value changes Rate times a second", "[fx][bits]")
{
    for (const auto jitter : { 0.0f, 100.0f })
    {
        auto effect = makeEffect("bitReducer");
        auto values = settings(24.0f, 12000.0f);
        values.set("Jitter", jitter);
        std::vector<float> left(48000);
        Rng rng{ 11 };
        for (auto& x : left)
            x = rng.nextBipolar();
        auto right = left;
        render(*effect, values, left, right);

        int changes = 0;
        for (std::size_t i = 1; i < left.size(); ++i)
            changes += left[i] != left[i - 1] ? 1 : 0;
        INFO("Jitter " << jitter << " %: " << changes << " changes in 1 s");
        CHECK(std::abs(changes - 12000) <= (jitter > 0.0f ? 120 : 1));
    }
}

TEST_CASE("Bit reducer: a tone above Rate / 2 folds back, and the filters cut it by their response",
          "[fx][bits]")
{
    // 10 kHz at a 12 kHz rate folds to 2 kHz.
    const auto render10k = [](bool filtered)
    {
        auto effect = makeEffect("bitReducer");
        auto left = sine(10000.0, 0.5f, 48000);
        auto right = left;
        render(*effect, settings(24.0f, 12000.0f, false, filtered), left, right);
        return left;
    };

    const auto raw = render10k(false);
    const auto aliasDb = levelDbAt(raw, 2000.0);
    WARN("Filter off: 10 kHz in, " << aliasDb << " dBFS at 2 kHz");
    CHECK(aliasDb > -12.0);

    const auto filtered = render10k(true);
    const auto expectedCut = twoSectionsDb(10000.0, 5400.0) + twoSectionsDb(2000.0, 5400.0);
    const auto measuredCut = levelDbAt(filtered, 2000.0) - aliasDb;
    WARN("Filter on: the 2 kHz fold cut by " << measuredCut << " dB, predicted " << expectedCut);
    CHECK(std::abs(measuredCut - expectedCut) < 0.05);
}
