// Stereo imager measurements: transparent at its defaults; Width scales the side signal and never
// the mid; Bass Mono's side highpass follows its Butterworth curve; Balance and Output are exact.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/units/StereoImager/StereoImagerEffect.h"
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

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

Stereo noise(std::size_t n)
{
    Stereo s{ std::vector<float>(n), std::vector<float>(n) };
    Rng rng{ 5 };
    for (std::size_t i = 0; i < n; ++i)
    {
        s.left[i] = 0.5f * rng.nextBipolar();
        s.right[i] = 0.5f * rng.nextBipolar();
    }
    return s;
}

Stereo process(const EffectValues& values, Stereo s)
{
    auto effect = makeEffect("stereoImager");
    render(*effect, values, s.left, s.right);
    return s;
}

EffectValues defaults()
{
    return EffectValues{ StereoImagerEffect::describe() };
}

} // namespace

TEST_CASE("Stereo imager: transparent at its defaults", "[fx][imager]")
{
    const auto in = noise(4800);
    const auto out = process(defaults(), in);
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        CHECK(std::abs(out.left[i] - in.left[i]) < 1.0e-6f);
        CHECK(std::abs(out.right[i] - in.right[i]) < 1.0e-6f);
    }
}

TEST_CASE("Stereo imager: Width scales the side and leaves the mid", "[fx][imager]")
{
    const auto in = noise(4800);

    auto mono = defaults();
    mono.set("Width", 0.0f);
    const auto narrow = process(mono, in);
    CHECK(narrow.left == narrow.right);

    auto wide = defaults();
    wide.set("Width", 175.0f);
    const auto doubled = process(wide, in);
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        const auto sideIn = in.left[i] - in.right[i];
        CHECK(std::abs((doubled.left[i] - doubled.right[i]) - 1.75f * sideIn) < 1.0e-5f);
        CHECK(std::abs((doubled.left[i] + doubled.right[i]) - (in.left[i] + in.right[i])) < 1.0e-5f);
        CHECK(std::abs((narrow.left[i] + narrow.right[i]) - (in.left[i] + in.right[i])) < 1.0e-5f);
    }
}

TEST_CASE("Stereo imager: Bass Mono cuts the side below Bass Freq on its Butterworth curve", "[fx][imager]")
{
    constexpr double kCorner = 120.0;
    auto values = defaults();
    values.set("Bass Mono", 1.0f).set("Bass Freq", static_cast<float>(kCorner));

    for (const auto hz : { 30.0, 120.0, 1000.0 })
    {
        // A pure side signal: left and right in opposite phase.
        const auto n = static_cast<std::size_t>(kSampleRate * 2.0);
        Stereo s{ std::vector<float>(n), std::vector<float>(n) };
        for (std::size_t i = 0; i < n; ++i)
        {
            s.left[i] = 0.1f * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz *
                                                           static_cast<double>(i) / kSampleRate));
            s.right[i] = -s.left[i];
        }
        const auto out = process(values, s);
        const auto gain = rms(std::span{ out.left }.last(n / 2)) / rms(std::span{ s.left }.last(n / 2));

        const auto w = std::tan(std::numbers::pi * hz / kSampleRate) /
                       std::tan(std::numbers::pi * kCorner / kSampleRate);
        const auto expectedDb = -10.0 * std::log10(1.0 + std::pow(1.0 / w, 4.0));
        INFO(hz << " Hz: expected " << expectedDb << " dB");
        CHECK(std::abs(static_cast<double>(dsp::gainToDb(gain)) - expectedDb) < 0.05);
    }

    // The mid is untouched: a mono bass note passes whole.
    auto effect = makeEffect("stereoImager");
    CHECK(std::abs(dsp::gainToDb(steadySineGain(*effect, values, 40.0, 0.1f))) < 0.001f);
}

TEST_CASE("Stereo imager: Balance and Output are exact", "[fx][imager]")
{
    const auto in = noise(4800);

    auto hardRight = defaults();
    hardRight.set("Balance", 100.0f);
    const auto r = process(hardRight, in);
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        CHECK(r.left[i] == 0.0f);
        CHECK(std::abs(r.right[i] - in.right[i]) < 1.0e-6f);
    }

    auto halfLeft = defaults();
    halfLeft.set("Balance", -50.0f).set("Output", -6.0f);
    const auto l = process(halfLeft, in);
    const auto g = dsp::dbToGain(-6.0f);
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        CHECK(std::abs(l.left[i] - g * in.left[i]) < 1.0e-5f);
        CHECK(std::abs(l.right[i] - 0.5f * g * in.right[i]) < 1.0e-5f);
    }
}
