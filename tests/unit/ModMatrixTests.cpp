// The modulation matrix: routing, compilation (meta-modulation, loops, scope) and evaluation
// (curves, polarity, via, clamp, lag, bypass), against a small registry with one per-voice and one
// global destination.

#include "core/modulation/ModMatrix.h"
#include "core/modulation/ModParams.h"
#include "core/modulation/ModPlan.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <string>

using Catch::Approx;
using namespace relic;

namespace
{

constexpr double kRate = 48000.0;
constexpr int kInterval = 8;
constexpr int kVoices = 4;

constexpr std::array<ParamSpec, 3> kTestParams{ {
    ParamSpec{ .id = "test.voiceDest",
               .name = "Voice Dest",
               .range = ParamRange::linear(0.0f, 100.0f),
               .defaultPlain = 50.0f,
               .isModDestination = true,
               .modScope = ModScope::PerVoice },
    ParamSpec{ .id = "test.globalDest",
               .name = "Global Dest",
               .range = ParamRange::linear(0.0f, 1.0f),
               .defaultPlain = 0.0f,
               .isModDestination = true,
               .modScope = ModScope::Global },
    ParamSpec{ .id = "test.fixed", .name = "Fixed", .range = ParamRange::linear(0.0f, 1.0f) },
} };

struct Rig
{
    ParameterRegistry registry;
    ModMatrix matrix;
    ModRouting routing;
    std::unique_ptr<ModPlan> plan;
    std::unique_ptr<ModPlan> previous; ///< alive until the matrix has moved off it, as setPlan() requires

    Rig()
    {
        registry.add(kTestParams);
        registry.add(modulationParams());
        REQUIRE(registry.finalise().empty());
        matrix.prepare(registry, kRate, kVoices, kInterval);
    }

    [[nodiscard]] int index(std::string_view id) const
    {
        const auto i = registry.indexOf(id);
        REQUIRE(i >= 0);
        return i;
    }

    void route(int slot, ModSource source, std::string destination, float amountPercent)
    {
        auto& s = routing.slots[static_cast<std::size_t>(slot)];
        s.source = source;
        s.destination = std::move(destination);
        registry.setPlain(index(modSlotAmountId(slot)), amountPercent);
    }

    void macro(int m, float percent) { registry.setPlain(index(macroId(m)), percent); }

    /** Compiles, settles every smoother at its target, and runs one tick. */
    void compileAndTick()
    {
        previous = std::move(plan);
        plan = compileModPlan(routing, registry);
        matrix.prepare(registry, kRate, kVoices, kInterval); // snaps smoothers to the registry
        matrix.setPlan(plan.get());
        previous.reset();
        matrix.beginBlock(registry, 0.0f, 0.0f, 0.0f);
        matrix.tick();
    }

    [[nodiscard]] float voiceOffset(int voice) const { return matrix.offset(voice, index("test.voiceDest")); }
};

ModSourceValues voiceSources(float velocity, float lfo = 0.0f)
{
    ModSourceValues v{};
    v[sourceIndex(ModSource::Velocity)] = velocity;
    v[sourceIndex(ModSource::Lfo1)] = lfo;
    return v;
}

} // namespace

TEST_CASE("An empty matrix modulates nothing", "[modulation]")
{
    Rig rig;
    rig.compileAndTick();
    CHECK(rig.plan->empty());
    CHECK_FALSE(rig.matrix.isModulated(rig.index("test.voiceDest")));
    rig.matrix.evaluateVoice(0, voiceSources(1.0f));
    CHECK(rig.voiceOffset(0) == 0.0f);
}

TEST_CASE("A macro moves a destination by amount times value, for every voice", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "test.voiceDest", 50.0f);
    rig.macro(0, 100.0f);
    rig.compileAndTick();

    REQUIRE(rig.plan->status[0] == ModSlotStatus::Active);
    CHECK_FALSE(rig.plan->order[0].perVoice);
    CHECK(rig.matrix.isModulated(rig.index("test.voiceDest")));

    for (int v = 0; v < kVoices; ++v)
        CHECK(rig.voiceOffset(v) == Approx(0.5f));

    const auto& spec = rig.registry.spec(rig.index("test.voiceDest"));
    CHECK(applyModulation(spec, 50.0f, rig.voiceOffset(0)) == Approx(100.0f));
    CHECK(applyModulation(spec, 80.0f, rig.voiceOffset(0)) == Approx(100.0f)); // clamped at the top
    CHECK(applyModulation(spec, 80.0f, -0.25f) == Approx(55.0f));
}

TEST_CASE("A per-voice source gives each voice its own offset", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Velocity, "test.voiceDest", 100.0f);
    rig.compileAndTick();
    REQUIRE(rig.plan->order[0].perVoice);

    rig.matrix.evaluateVoice(0, voiceSources(0.2f));
    rig.matrix.evaluateVoice(1, voiceSources(0.9f));
    CHECK(rig.voiceOffset(0) == Approx(0.2f));
    CHECK(rig.voiceOffset(1) == Approx(0.9f));
    CHECK(rig.voiceOffset(2) == 0.0f); // never evaluated
}

TEST_CASE("Curves shape the source's magnitude and keep its sign", "[modulation]")
{
    const auto run = [](ModCurve curve, int steps, float lfo)
    {
        Rig rig;
        rig.route(0, ModSource::Lfo1, "test.voiceDest", 100.0f);
        rig.routing.slots[0].curve = curve;
        rig.routing.slots[0].steps = steps;
        rig.compileAndTick();
        rig.matrix.evaluateVoice(0, voiceSources(0.0f, lfo));
        return rig.voiceOffset(0);
    };

    CHECK(run(ModCurve::Linear, 8, 0.5f) == Approx(0.5f));
    CHECK(run(ModCurve::Exponential, 8, 0.5f) == Approx(0.25f));
    CHECK(run(ModCurve::Logarithmic, 8, 0.5f) == Approx(0.75f));
    CHECK(run(ModCurve::SCurve, 8, 0.25f) == Approx(0.15625f));
    CHECK(run(ModCurve::Step, 4, 0.6f) == Approx(2.0f / 3.0f));
    CHECK(run(ModCurve::Step, 4, 1.0f) == Approx(1.0f));
    CHECK(run(ModCurve::Exponential, 8, -0.5f) == Approx(-0.25f));
}

TEST_CASE("Polarity maps a source into the slot's range", "[modulation]")
{
    const auto run = [](ModSource source, ModPolarity polarity, float value)
    {
        Rig rig;
        rig.route(0, source, "test.voiceDest", 100.0f);
        rig.routing.slots[0].polarity = polarity;
        rig.compileAndTick();
        ModSourceValues v{};
        v[sourceIndex(source)] = value;
        rig.matrix.evaluateVoice(0, v);
        return rig.voiceOffset(0);
    };

    CHECK(run(ModSource::Lfo1, ModPolarity::Unipolar, -1.0f) == Approx(0.0f));
    CHECK(run(ModSource::Lfo1, ModPolarity::Unipolar, 1.0f) == Approx(1.0f));
    CHECK(run(ModSource::Velocity, ModPolarity::Bipolar, 0.0f) == Approx(-1.0f));
    CHECK(run(ModSource::Velocity, ModPolarity::Bipolar, 0.75f) == Approx(0.5f));
    CHECK(run(ModSource::Velocity, ModPolarity::Source, 0.75f) == Approx(0.75f));
}

TEST_CASE("Via scales the amount, clamp limits the output, bypass silences it", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "test.voiceDest", 100.0f);
    rig.routing.slots[0].via = ModSource::Macro2;
    rig.macro(0, 100.0f);
    rig.macro(1, 30.0f);
    rig.compileAndTick();
    CHECK(rig.voiceOffset(0) == Approx(0.3f));

    rig.routing.slots[0].clampMax = 0.2f;
    rig.compileAndTick();
    CHECK(rig.voiceOffset(0) == Approx(0.2f));

    rig.registry.setPlain(rig.index(modSlotBypassId(0)), 1.0f);
    rig.compileAndTick();
    CHECK(rig.voiceOffset(0) == 0.0f);
}

TEST_CASE("Lag is a one-pole with the slot's time constant", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "test.voiceDest", 100.0f);
    rig.routing.slots[0].lagMs = 10.0f;
    rig.macro(0, 100.0f);
    rig.compileAndTick(); // first tick

    const auto tickSeconds = kInterval / kRate;
    const auto step = 1.0 - std::exp(-tickSeconds / 0.010);
    CHECK(rig.voiceOffset(0) == Approx(step).epsilon(1e-4));

    // After one time constant, 1 - 1/e of the way (to within a tick).
    const auto ticks = static_cast<int>(std::lround(0.010 / tickSeconds));

    for (int t = 1; t < ticks; ++t)
        rig.matrix.tick();

    CHECK(rig.voiceOffset(0) == Approx(1.0 - std::exp(-1.0)).margin(0.002));
}

TEST_CASE("Meta-modulation drives another slot's amount, evaluated first", "[modulation]")
{
    Rig rig;
    // Slot 6 sets slot 2's amount from Macro 1; slot 2 routes Macro 2 to the destination with a
    // base amount of zero. Slot 6 is later in the matrix and must still run first.
    rig.route(1, ModSource::Macro2, "test.voiceDest", 0.0f);
    rig.route(5, ModSource::Macro1, std::string{ modSlotAmountId(1) }, 50.0f);
    rig.macro(0, 100.0f);
    rig.macro(1, 100.0f);
    rig.compileAndTick();

    REQUIRE(rig.plan->status[1] == ModSlotStatus::Active);
    REQUIRE(rig.plan->status[5] == ModSlotStatus::Active);
    REQUIRE(rig.plan->order.size() == 2);
    CHECK(rig.plan->order[0].slot == 5);
    CHECK(rig.plan->order[1].slot == 1);

    // Slot 2's amount moves from 0 % by half its range (200 %) to 100 %: Macro 2 at full -> +1.
    CHECK(rig.voiceOffset(0) == Approx(1.0f));
}

TEST_CASE("A per-voice slot modulating a global slot's amount makes it per voice", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "test.voiceDest", 0.0f);
    rig.route(1, ModSource::Velocity, std::string{ modSlotAmountId(0) }, 50.0f);
    rig.macro(0, 100.0f);
    rig.compileAndTick();

    REQUIRE(rig.plan->order.size() == 2);
    CHECK(rig.plan->order[1].slot == 0);
    CHECK(rig.plan->order[1].perVoice);

    rig.matrix.evaluateVoice(0, voiceSources(1.0f));
    rig.matrix.evaluateVoice(1, voiceSources(0.0f));
    CHECK(rig.voiceOffset(0) == Approx(1.0f));
    CHECK(rig.voiceOffset(1) == Approx(0.0f));
}

TEST_CASE("Meta-modulation loops are disabled and named; slots around them still work", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, std::string{ modSlotAmountId(1) }, 50.0f);
    rig.route(1, ModSource::Macro1, std::string{ modSlotAmountId(0) }, 50.0f);
    rig.route(2, ModSource::Macro1, std::string{ modSlotAmountId(0) }, 50.0f); // feeds the loop
    rig.route(3, ModSource::Macro1, std::string{ modSlotAmountId(3) }, 50.0f); // modulates itself
    rig.route(4, ModSource::Macro1, "test.voiceDest", 50.0f);                  // unrelated
    rig.compileAndTick();

    CHECK(rig.plan->status[0] == ModSlotStatus::Cycle);
    CHECK(rig.plan->status[1] == ModSlotStatus::Cycle);
    CHECK(rig.plan->status[2] == ModSlotStatus::Active);
    CHECK(rig.plan->status[3] == ModSlotStatus::Cycle);
    CHECK(rig.plan->status[4] == ModSlotStatus::Active);
    CHECK(describeSlotStatus(*rig.plan, 0) == "Disabled: it would modulate itself through slot 2");
    CHECK(describeSlotStatus(*rig.plan, 3) == "Disabled: it would modulate itself through slot 4");

    ModRouting clean;
    clean.slots[0].source = ModSource::Macro1;
    clean.slots[0].destination = std::string{ modSlotAmountId(1) };
    CHECK(wouldCreateCycle(clean, 1, std::string{ modSlotAmountId(0) }, rig.registry));
    CHECK(wouldCreateCycle(clean, 1, std::string{ modSlotAmountId(1) }, rig.registry));
    CHECK_FALSE(wouldCreateCycle(clean, 1, "test.voiceDest", rig.registry));
}

TEST_CASE("Destinations that do not exist or cannot be modulated are reported", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "engine.gone.cutoff", 50.0f);
    rig.route(1, ModSource::Macro1, "test.fixed", 50.0f);
    rig.route(2, ModSource::None, "test.voiceDest", 50.0f);
    rig.compileAndTick();
    CHECK(rig.plan->status[0] == ModSlotStatus::UnknownDestination);
    CHECK(rig.plan->status[1] == ModSlotStatus::NotADestination);
    CHECK(rig.plan->status[2] == ModSlotStatus::Empty);
    CHECK(rig.plan->empty());
}

TEST_CASE("A per-voice slot on a global destination follows the latest voice", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Velocity, "test.globalDest", 100.0f);
    rig.compileAndTick();
    rig.matrix.noteStarted(2);
    rig.matrix.evaluateVoice(1, voiceSources(0.4f));
    rig.matrix.evaluateVoice(2, voiceSources(0.7f));
    CHECK(rig.matrix.globalOffset(rig.index("test.globalDest")) == Approx(0.7f));
}

TEST_CASE("Changing plans leaves no stale offsets", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "test.voiceDest", 100.0f);
    rig.macro(0, 100.0f);
    rig.compileAndTick();
    REQUIRE(rig.voiceOffset(0) == Approx(1.0f));

    rig.routing.slots[0] = {};
    rig.compileAndTick();
    CHECK(rig.voiceOffset(0) == 0.0f);
    CHECK_FALSE(rig.matrix.isModulated(rig.index("test.voiceDest")));
}

TEST_CASE("Evaluation neither allocates nor locks", "[modulation][rt-safety]")
{
    Rig rig;
    rig.route(0, ModSource::Velocity, "test.voiceDest", 70.0f);
    rig.route(1, ModSource::Macro1, std::string{ modSlotAmountId(0) }, 20.0f);
    rig.route(2, ModSource::Lfo1, "test.globalDest", -40.0f);
    rig.routing.slots[2].lagMs = 5.0f;
    auto plan = compileModPlan(rig.routing, rig.registry);
    auto other = compileModPlan(ModRouting{}, rig.registry);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();
    {
        const RtGuard::Scope scope;

        for (int block = 0; block < 200; ++block)
        {
            rig.matrix.setPlan(block % 50 == 49 ? other.get() : plan.get());
            rig.matrix.beginBlock(rig.registry, 0.5f, -0.2f, 0.1f);

            for (int t = 0; t < 16; ++t)
            {
                rig.matrix.tick();

                for (int v = 0; v < kVoices; ++v)
                    rig.matrix.evaluateVoice(v, voiceSources(0.25f * static_cast<float>(v), 0.3f));
            }
        }
    }
    CHECK(RtGuard::violationCount() == 0);
    RtGuard::setAbortOnViolation(previousAbort);
}

TEST_CASE("Re-preparing keeps the current plan", "[modulation]")
{
    Rig rig;
    rig.route(0, ModSource::Macro1, "test.voiceDest", 100.0f);
    rig.macro(0, 100.0f);
    rig.compileAndTick();

    rig.matrix.prepare(rig.registry, 2.0 * kRate, kVoices, kInterval);
    rig.matrix.beginBlock(rig.registry, 0.0f, 0.0f, 0.0f);
    rig.matrix.tick();
    CHECK(rig.matrix.isModulated(rig.index("test.voiceDest")));
    CHECK(rig.voiceOffset(0) == Approx(1.0f));
}

TEST_CASE("A chain of meta-modulation evaluates in dependency order, not slot order", "[modulation]")
{
    // Slot 3 drives slot 8's amount, slot 8 drives slot 1's amount, slot 1 drives the destination.
    // Every base amount on the chain is zero, so only the order 3, 8, 1 lets anything through:
    // slot order (1, 3, 8) or reverse order (8, 3, 1) leaves the destination at zero.
    Rig rig;
    rig.route(0, ModSource::Macro3, "test.voiceDest", 0.0f);
    rig.route(7, ModSource::Macro1, std::string{ modSlotAmountId(0) }, 0.0f);
    rig.route(2, ModSource::Macro2, std::string{ modSlotAmountId(7) }, 50.0f);
    rig.macro(0, 100.0f);
    rig.macro(1, 100.0f);
    rig.macro(2, 50.0f);
    rig.compileAndTick();

    REQUIRE(rig.plan->order.size() == 3);
    CHECK(rig.plan->order[0].slot == 2);
    CHECK(rig.plan->order[1].slot == 7);
    CHECK(rig.plan->order[2].slot == 0);

    // Slot 3 lifts slot 8's amount to +100 %, slot 8 then lifts slot 1's to +100 %, and slot 1
    // passes Macro 3 (50 %) through at full amount.
    CHECK(rig.voiceOffset(0) == Approx(0.5f));
}

TEST_CASE("A macro that comes into use acts at its current value, without a glide", "[modulation]")
{
    Rig rig;
    rig.compileAndTick(); // nothing routed: the macro's smoother is not advanced

    rig.macro(0, 100.0f);
    rig.matrix.beginBlock(rig.registry, 0.0f, 0.0f, 0.0f); // the target moves; nothing reads it

    rig.route(0, ModSource::Macro1, "test.voiceDest", 100.0f);
    rig.previous = std::move(rig.plan);
    rig.plan = compileModPlan(rig.routing, rig.registry);
    rig.matrix.setPlan(rig.plan.get());

    // The processor's order: the plan is swapped in, then the block's targets are read, then the
    // engine ticks.
    rig.matrix.beginBlock(rig.registry, 0.0f, 0.0f, 0.0f);
    rig.matrix.tick();

    CHECK(rig.voiceOffset(0) == Approx(1.0f));
}
