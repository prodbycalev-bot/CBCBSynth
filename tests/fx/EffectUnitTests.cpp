// Properties every effect unit must have, checked over all registered units: finite and bounded
// output at extreme settings and sample rates, a tail that decays to silence without denormals,
// no allocation while processing, and output independent of the block size.

#include "FxTestUtils.h"

#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <string>

using namespace relic;
using namespace relic::test;

namespace
{

std::vector<std::string> unitIds()
{
    registerAllEffects();
    std::vector<std::string> ids;
    for (const auto& entry : EffectFactory::entries())
        ids.emplace_back(entry.describe().id);
    return ids;
}

/** Full-scale noise then a full-scale square: the hardest ordinary inputs. */
void loudInput(std::vector<float>& left, std::vector<float>& right, std::uint64_t seed)
{
    Rng rng{ seed };
    const auto half = left.size() / 2;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const auto square = (i / 50) % 2 == 0 ? 1.0f : -1.0f;
        left[i] = i < half ? rng.nextBipolar() : square;
        right[i] = i < half ? rng.nextBipolar() : -square;
    }
}

} // namespace

TEST_CASE("FX units: output is finite and bounded at extreme settings and sample rates", "[fx][units]")
{
    for (const auto& id : unitIds())
    {
        for (const auto sampleRate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            for (const auto setting : { 0.0f, 1.0f, 0.5f })
            {
                INFO(id << " at " << sampleRate << " Hz, all parameters at normalised " << setting);
                auto effect = makeEffect(id, sampleRate);
                EffectValues values{ effect->descriptor() };
                values.setAllNormalised(setting);

                std::vector<float> left(static_cast<std::size_t>(sampleRate * 2.0));
                auto right = left;
                loudInput(left, right, 7);
                render(*effect, values, left, right, 333, EffectContext{ .bpm = 60.0 });

                CHECK(allFinite(left));
                CHECK(allFinite(right));
                // A reverb or a 110 % feedback delay can build above the input, but not run away.
                CHECK(peakMagnitude(left) < 4.0f);
                CHECK(peakMagnitude(right) < 4.0f);
            }
        }
    }
}

TEST_CASE("FX units: after the input stops the tail dies away with no denormals", "[fx][units]")
{
    for (const auto& id : unitIds())
    {
        INFO(id);
        auto effect = makeEffect(id);
        EffectValues values{ effect->descriptor() };

        std::vector<float> left(std::size_t{ 48000 } * 30, 0.0f);
        auto right = left;
        Rng rng{ 3 };
        for (std::size_t i = 0; i < 48000; ++i)
        {
            left[i] = 0.5f * rng.nextBipolar();
            right[i] = 0.5f * rng.nextBipolar();
        }

        render(*effect, values, left, right);

        const std::span lastSecondL{ left.end() - 48000, left.end() };
        const std::span lastSecondR{ right.end() - 48000, right.end() };
        CHECK(rms(lastSecondL) < 1.0e-4f);
        CHECK(rms(lastSecondR) < 1.0e-4f);
        CHECK(std::none_of(left.begin(), left.end(), isDenormal));
        CHECK(std::none_of(right.begin(), right.end(), isDenormal));
    }
}

TEST_CASE("FX units: processing allocates nothing", "[fx][units][rt-safety]")
{
    for (const auto& id : unitIds())
    {
        INFO(id);
        auto effect = makeEffect(id);
        EffectValues values{ effect->descriptor() };
        std::vector<float> left(4800, 0.1f);
        auto right = left;
        const auto before = RtGuard::violationCount();

        {
            const RtGuard::Scope scope;
            render(*effect, values, left, right, 256);
            effect->reset();
            render(*effect, values.setAllNormalised(1.0f), left, right, 256);
        }

        CHECK(RtGuard::violationCount() == before);
    }
}

TEST_CASE("FX units: the output does not depend on the block size", "[fx][units]")
{
    for (const auto& id : unitIds())
    {
        const auto run = [&id](int block)
        {
            auto effect = makeEffect(id, 48000.0, 512);
            EffectValues values{ effect->descriptor() };
            std::vector<float> left(24000);
            auto right = left;
            loudInput(left, right, 11);
            for (auto& x : left)
                x *= 0.3f;
            for (auto& x : right)
                x *= 0.3f;
            render(*effect, values, left, right, block);
            return std::pair{ left, right };
        };

        const auto reference = run(512);

        for (const auto block : { 1, 13, 64, 500 })
        {
            INFO(id << ", block " << block);
            const auto other = run(block);
            CHECK(other.first == reference.first);
            CHECK(other.second == reference.second);
        }
    }
}

TEST_CASE("FX units: reset clears every trace of earlier input", "[fx][units]")
{
    for (const auto& id : unitIds())
    {
        INFO(id);
        auto effect = makeEffect(id);
        EffectValues values{ effect->descriptor() };

        const auto runFresh = [&]
        {
            std::vector<float> left(9600, 0.0f);
            auto right = left;
            left[10] = 1.0f;
            right[10] = 1.0f;
            render(*effect, values, left, right);
            return left;
        };

        const auto first = runFresh();

        std::vector<float> junkL(48000);
        auto junkR = junkL;
        loudInput(junkL, junkR, 5);
        render(*effect, values, junkL, junkR);

        effect->reset();
        CHECK(runFresh() == first);
    }
}
