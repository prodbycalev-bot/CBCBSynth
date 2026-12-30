// Phaser measurements: with the sweep held still, the response is exactly half the input plus
// half the allpass cascade around its one-sample feedback loop, at every stage count, feedback and
// voicing; the notches fall where the cascade's phase reaches -180 degrees; Width offsets the
// sweep between the sides.

#include "FxTestUtils.h"

#include "core/fx/units/Phaser/PhaserEffect.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <numbers>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr float kCentre = 1000.0f;

/** The response the phaser should have with its sweep held at Centre, from its design: N
    first-order allpasses at Centre, around a loop of gain k (the tanh is linear at small signal)
    and one sample of delay, mixed half and half with the input. */
double predictedGain(int stages, double feedback, double hz)
{
    const auto w = 2.0 * std::numbers::pi * hz / kSampleRate;
    const auto z1 = std::polar(1.0, -w); // z^-1
    const auto t = std::tan(std::numbers::pi * static_cast<double>(kCentre) / kSampleRate);
    const auto a = (t - 1.0) / (t + 1.0);
    const auto stage = (a + z1) / (1.0 + a * z1);
    const auto cascade = std::pow(stage, stages);
    return std::abs(0.5 * (1.0 + cascade / (1.0 - feedback * cascade * z1)));
}

EffectValues still(int stageIndex, float feedbackPercent, bool deep)
{
    EffectValues values{ PhaserEffect::describe() };
    values.set("Stages", static_cast<float>(stageIndex))
        .set("Depth", 0.0f)
        .set("Centre", kCentre)
        .set("Feedback", feedbackPercent)
        .set("Voicing", deep ? 1.0f : 0.0f)
        .set("Width", 0.0f);
    return values;
}

} // namespace

TEST_CASE("Phaser: held still, the response is the predicted allpass mix at every setting", "[fx][phaser]")
{
    constexpr std::array<int, 4> kStages{ 4, 6, 8, 12 };

    for (int s = 0; s < 4; ++s)
    {
        for (const auto feedbackPercent : { 0.0f, 50.0f, -50.0f, 90.0f })
        {
            for (const auto deep : { false, true })
            {
                // Classic scales the feedback control by half, its design's gentle loop.
                const auto k = static_cast<double>(feedbackPercent) * 0.01 * (deep ? 1.0 : 0.5);

                for (const auto hz : { 100.0, 400.0, 1000.0, 2000.0, 7000.0 })
                {
                    INFO(kStages[static_cast<std::size_t>(s)] << " stages, feedback " << feedbackPercent
                                                              << " %, " << (deep ? "Deep" : "Classic") << ", "
                                                              << hz << " Hz");
                    auto effect = makeEffect("phaser");
                    const auto measured = steadySineGain(
                        *effect, still(s, feedbackPercent, deep), hz, 0.001f, kSampleRate, 1.0);
                    const auto expected = predictedGain(kStages[static_cast<std::size_t>(s)], k, hz);
                    CHECK(std::abs(static_cast<double>(measured) - expected) < 1.0e-3 + 1.0e-3 * expected);
                }
            }
        }
    }
}

TEST_CASE("Phaser: the notches are where the cascade's phase reaches -180 degrees", "[fx][phaser]")
{
    // A first-order allpass turns from 0 to -180 degrees, passing -90 at its corner, so N stages
    // are back in phase at Centre (a peak) and notch where each stage gives an odd multiple of
    // -180/N degrees: N/2 notches. A stage's phase is -2 atan(tan(pi f / fs) / t); solve for f.
    const auto t = std::tan(std::numbers::pi * static_cast<double>(kCentre) / kSampleRate);
    const auto frequencyFor = [t](double stagePhaseDegrees)
    {
        const auto halfAngle = stagePhaseDegrees * std::numbers::pi / 360.0;
        return kSampleRate / std::numbers::pi * std::atan(t * std::tan(halfAngle));
    };

    constexpr std::array<int, 4> kStages{ 4, 6, 8, 12 };

    for (int s = 0; s < 4; ++s)
    {
        const auto stages = kStages[static_cast<std::size_t>(s)];

        for (int notch = 0; notch < stages / 2; ++notch)
        {
            const auto hz = frequencyFor(180.0 * (2.0 * notch + 1.0) / static_cast<double>(stages));
            INFO(stages << " stages, notch " << notch + 1 << " at " << hz << " Hz");
            auto effect = makeEffect("phaser");
            const auto gain = steadySineGain(*effect, still(s, 0.0f, false), hz, 0.5f, kSampleRate, 1.0);
            CHECK(gain < 2.0e-3f);
        }

        // At Centre each stage gives -90 degrees: a peak when N is a multiple of 4, a notch when not.
        auto effect = makeEffect("phaser");
        const auto atCentre = steadySineGain(*effect, still(s, 0.0f, false), kCentre, 0.5f, kSampleRate, 1.0);
        CHECK(std::abs(static_cast<double>(atCentre) - (stages % 4 == 0 ? 1.0 : 0.0)) < 2.0e-3);
    }
}

TEST_CASE("Phaser: Width 0 sweeps both sides together, and Width 100 sweeps them apart", "[fx][phaser]")
{
    const auto sidesDiffer = [](float width)
    {
        auto effect = makeEffect("phaser");
        EffectValues values{ PhaserEffect::describe() };
        values.set("Width", width).set("Rate", 2.0f).set("Depth", 100.0f);
        std::vector<float> left(48000);
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = 0.3f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 700.0 *
                                                         static_cast<double>(i) / kSampleRate));
        auto right = left;
        render(*effect, values, left, right);
        float largest = 0.0f;
        for (std::size_t i = 0; i < left.size(); ++i)
            largest = std::max(largest, std::abs(left[i] - right[i]));
        return largest;
    };

    CHECK(sidesDiffer(0.0f) == 0.0f);
    CHECK(sidesDiffer(100.0f) > 0.05f);
}
