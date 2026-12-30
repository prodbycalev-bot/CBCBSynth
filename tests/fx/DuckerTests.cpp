// Ducker measurements: each note-on pulls the level down by Depth along a linear attack, holds,
// and releases as a one-pole, all to the sample; a note-on mid-release attacks from where the
// envelope is; and the timing survives the rack splitting a host block into chunks.

#include "FxTestUtils.h"

#include "core/dsp/DspMath.h"
#include "core/fx/FxParams.h"
#include "core/fx/FxRack.h"
#include "core/fx/units/Ducker/DuckerEffect.h"
#include "core/params/ParameterRegistry.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <string>

using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;

EffectValues duck(float depthDb, float attackMs, float holdMs, float releaseMs)
{
    EffectValues values{ DuckerEffect::describe() };
    values.set("Depth", depthDb).set("Attack", attackMs).set("Hold", holdMs).set("Release", releaseMs);
    return values;
}

/** Runs @p effect over a constant 1.0 in blocks of @p block, with note-ons at the absolute
    positions @p notes, handing each block its offset as the rack does with its chunks. */
std::vector<float>
render(Effect& effect, const EffectValues& values, std::size_t n, std::span<const int> notes, int block)
{
    std::vector<float> left(n, 1.0f);
    auto right = left;
    for (std::size_t start = 0; start < n; start += static_cast<std::size_t>(block))
    {
        const auto count = std::min(static_cast<std::size_t>(block), n - start);
        EffectContext context;
        context.noteOns = notes;
        context.blockOffset = static_cast<int>(start);
        effect.process(values.plain,
                       context,
                       std::span{ left }.subspan(start, count),
                       std::span{ right }.subspan(start, count));
    }
    return left;
}

float gainForLevel(float depthDb, double level)
{
    return dsp::dbToGain(-depthDb * static_cast<float>(level));
}

} // namespace

TEST_CASE("Ducker: attack, hold and release land on their samples", "[fx][ducker]")
{
    // 2 ms attack = 96 samples, 10 ms hold = 480, 100 ms release time constant = 4800.
    constexpr float kDepth = 24.0f;
    constexpr int kNote = 1000;
    constexpr int kAttack = 96;
    constexpr int kHold = 480;
    constexpr int kRelease = 4800;
    const std::array<int, 1> notes{ kNote };

    auto effect = makeEffect("ducker");
    const auto out = render(*effect, duck(kDepth, 2.0f, 10.0f, 100.0f), 12000, notes, 256);

    // Untouched before the note.
    for (int i = 0; i < kNote; ++i)
        REQUIRE(out[static_cast<std::size_t>(i)] == 1.0f);

    const auto at = [&out](int i) { return out[static_cast<std::size_t>(i)]; };

    // Halfway up the attack: half the depth in dB. Fully down on its last sample.
    CHECK(std::abs(at(kNote + kAttack / 2 - 1) - gainForLevel(kDepth, 0.5)) < 1.0e-5f);
    CHECK(std::abs(at(kNote + kAttack - 1) - gainForLevel(kDepth, 1.0)) < 1.0e-6f);

    // Held for exactly Hold samples, then the release begins. The held value is compared with
    // itself exactly (one code path) and with the prediction to a tolerance: the effect and the
    // test compute the same gain by separate expressions, which a fused multiply-add (Apple arm64)
    // can leave one bit apart.
    const auto held = at(kNote + kAttack);
    CHECK(std::abs(held - gainForLevel(kDepth, 1.0)) < 1.0e-6f);
    for (int i = kNote + kAttack; i < kNote + kAttack + kHold; ++i)
        REQUIRE(at(i) == held);
    CHECK(at(kNote + kAttack + kHold) > held);

    // One release time constant later the envelope is 1/e.
    CHECK(std::abs(at(kNote + kAttack + kHold + kRelease - 1) - gainForLevel(kDepth, std::exp(-1.0))) <
          1.0e-4f);
    CHECK(out.back() > gainForLevel(kDepth, 0.2));
}

TEST_CASE("Ducker: a note mid-release attacks from where the envelope is", "[fx][ducker]")
{
    auto effect = makeEffect("ducker");
    auto& ducker = dynamic_cast<DuckerEffect&>(*effect);
    const auto values = duck(24.0f, 2.0f, 0.0f, 100.0f);

    const std::array<int, 1> first{ 0 };
    (void)render(ducker, values, 96 + 4800, first, 512);
    const auto mid = ducker.envelope();
    CHECK(std::abs(mid - static_cast<float>(std::exp(-1.0))) < 1.0e-3f);

    // The next note: the envelope keeps rising from there at the attack's slope, no step.
    const std::array<int, 1> second{ 0 };
    const auto out = render(ducker, values, 10, second, 512);
    CHECK(std::abs(out[0] - gainForLevel(24.0f, static_cast<double>(mid) + 1.0 / 96.0)) < 1.0e-5f);
}

TEST_CASE("Ducker: the same output at every block size", "[fx][ducker]")
{
    const std::array<int, 3> notes{ 37, 2000, 2050 };
    const auto values = duck(30.0f, 1.0f, 5.0f, 50.0f);

    auto reference = makeEffect("ducker");
    const auto expected = render(*reference, values, 6000, notes, 6000);

    for (const auto block : { 1, 13, 64, 500 })
    {
        INFO("block " << block);
        auto effect = makeEffect("ducker");
        CHECK(render(*effect, values, 6000, notes, block) == expected);
    }
}

TEST_CASE("Ducker: note timing survives the rack's chunks", "[fx][ducker][rack]")
{
    // The same host block through a rack that takes it whole and one that splits it into 64s.
    const auto run = [](int maxBlock)
    {
        ParameterRegistry registry;
        registry.add(fxParams());
        REQUIRE(registry.finalise().empty());
        FxRack rack;
        rack.prepare(registry, kSampleRate, maxBlock);
        rack.installNow(0, makeEffect("ducker", kSampleRate, maxBlock));
        registry.setPlain(registry.indexOf("fx.slot1.bypass"), 0.0f);
        registry.setPlain(registry.indexOf("fx.slot1.mix"), 100.0f);

        // The slot's parameters still hold the chorus's defaults (slot 1's default effect): set the
        // ducker's own. The host sees each as 0 to 100 % of the effect parameter's range.
        const auto params = DuckerEffect::describe().params;
        const std::array<float, DuckerEffect::kNumParams> plain{ 24.0f, 1.0f, 5.0f, 50.0f };
        for (std::size_t p = 0; p < plain.size(); ++p)
        {
            const auto id = "fx.slot1.p0" + std::to_string(p + 1);
            registry.setPlain(registry.indexOf(id), 100.0f * params[p].range.toNormalised(plain[p]));
        }

        const std::array<int, 2> notes{ 300, 700 };
        EffectContext context;
        context.noteOns = notes;

        std::vector<float> left(1024, 1.0f);
        auto right = left;
        rack.process(registry, nullptr, context, left, right);
        return left;
    };

    const auto whole = run(1024);
    const auto chunked = run(64);
    CHECK(chunked == whole);
    // And the duck is there: the note at 300 is fully down by 400, with the slot ramped most of the
    // way in (its 10 ms ramp from silence).
    CHECK(whole[400] < 0.5f);
}
