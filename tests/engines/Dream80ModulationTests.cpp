// Dream80 driven through a real mod matrix (ADR-026): its own sources reach the matrix, and the
// matrix's offsets reach the sound, per voice.

#include "engines/Dream80/Dream80Engine.h"

#include "core/modulation/ModMatrix.h"
#include "core/modulation/ModParams.h"
#include "core/modulation/ModPlan.h"
#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/RtGuard.h"
#include "core/voice/VoiceAllocator.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace relic;
using relic::dream80::Param;

namespace
{

constexpr double kRate = 96000.0;
constexpr int kMaxBlock = 1024;
constexpr int kBlock = 256;

std::string_view idOf(Param p)
{
    return dream80::params()[static_cast<std::size_t>(dream80::index(p))].id;
}

struct Rig
{
    explicit Rig(bool withMatrix)
        : useMatrix(withMatrix)
    {
        registry.add(globalParams());
        registry.add(dream80::params());
        registry.add(modulationParams());
        REQUIRE(registry.finalise().empty());
        set(ids::kAge, 0.0f);

        engine = std::make_unique<Dream80Engine>();
        allocator.setTarget(engine.get());
        AllocatorSettings s;
        s.voices = 8;
        allocator.setSettings(s);
        settle();
    }

    void set(std::string_view id, float plain)
    {
        const auto index = registry.indexOf(id);
        REQUIRE(index >= 0);
        registry.setPlain(index, plain);
    }

    void set(Param p, float plain) { set(idOf(p), plain); }

    /** Routes @p slot and recompiles. */
    void route(int slot, ModSource source, std::string_view destination, float amountPercent)
    {
        auto& r = routing.slots[static_cast<std::size_t>(slot)];
        r.source = source;
        r.destination = std::string{ destination };
        set(modSlotAmountId(slot), amountPercent);
        compile();
    }

    void compile()
    {
        auto next = compileModPlan(routing, registry);
        matrix.setPlan(next.get());
        plan = std::move(next);
    }

    /** Snaps every smoother to the registry, as a preset load does. */
    void settle()
    {
        engine->prepare(EnginePrepare{ kRate, kMaxBlock, 32, 0 }, registry);
        matrix.prepare(registry, kRate, 32, Dream80Engine::kControlInterval);
    }

    void noteOn(std::uint32_t id, int note, float velocity)
    {
        NoteOnEvent e;
        e.noteId = id;
        e.note = static_cast<std::uint8_t>(note);
        e.velocity = velocity;
        allocator.noteOn(e);
    }

    void noteOff(std::uint32_t id, int note)
    {
        NoteOffEvent e;
        e.noteId = id;
        e.note = static_cast<std::uint8_t>(note);
        allocator.noteOff(e);
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): runs the engine it owns
    std::vector<float> render(int count, float modWheel = 0.0f)
    {
        std::vector<float> left(static_cast<std::size_t>(count), 0.0f);
        std::vector<float> right(static_cast<std::size_t>(count), 0.0f);

        for (int start = 0; start < count; start += kBlock)
        {
            const auto n = static_cast<std::size_t>(std::min(kBlock, count - start));
            ModulationContext context;
            context.modWheel = modWheel;

            if (useMatrix)
            {
                matrix.beginBlock(registry, modWheel, 0.0f, 0.0f);
                context.matrix = &matrix;
            }

            engine->beginBlock(registry, context);
            engine->render(std::span{ left }.subspan(static_cast<std::size_t>(start), n),
                           std::span{ right }.subspan(static_cast<std::size_t>(start), n));
        }

        return left;
    }

    bool useMatrix;
    ParameterRegistry registry;
    std::unique_ptr<Dream80Engine> engine;
    VoiceAllocator allocator;
    ModMatrix matrix;
    ModRouting routing;
    std::unique_ptr<ModPlan> plan;
};

double rms(const std::vector<float>& x, std::size_t from = 0)
{
    double sum = 0.0;

    for (auto i = from; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * x[i];

    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, x.size() - from)));
}

/** Level-independent brightness: the RMS of the first difference over the RMS of the signal. It
    rises with the share of high-frequency energy. */
double brightness(const std::vector<float>& x, std::size_t from)
{
    double diff = 0.0;
    double level = 0.0;

    for (auto i = from + 1; i < x.size(); ++i)
    {
        const auto d = static_cast<double>(x[i]) - x[i - 1];
        diff += d * d;
        level += static_cast<double>(x[i]) * x[i];
    }

    return std::sqrt(diff / std::max(level, 1.0e-30));
}

/** A dark saw with a long sustain, so the filter's cutoff is what the brightness measures. */
void darkPatch(Rig& rig)
{
    rig.set(Param::Cutoff, 300.0f);
    rig.set(Param::Resonance, 0.0f);
    rig.set(Param::FilterEnvAmount, 0.0f);
    rig.set(Param::KeyTrack, 0.0f);
    rig.set(Param::VelocityToAmp, 0.0f);
    rig.set(Param::AmpSustain, 100.0f);
}

constexpr int kSettleSamples = 9600;   // 100 ms at the engine rate: past the attack
constexpr int kMeasureSamples = 38400; // 400 ms

} // namespace

TEST_CASE("Dream80 with an empty plan sounds exactly as it does without a matrix", "[engine][modulation]")
{
    Rig plain(false);
    Rig matrixed(true);
    matrixed.compile();

    for (auto* rig : { &plain, &matrixed })
    {
        rig->set(ids::kAge, 40.0f); // drift and tolerances on: every per-voice path is exercised
        rig->settle();
        rig->noteOn(1, 48, 0.7f);
        rig->noteOn(2, 55, 0.4f);
    }

    const auto a = plain.render(48000);
    const auto b = matrixed.render(48000);
    CHECK(a == b);
}

TEST_CASE("A macro routed to an oscillator level turns the oscillator off", "[engine][modulation]")
{
    Rig rig(true);
    rig.route(0, ModSource::Macro1, idOf(Param::Osc1Level), -100.0f);

    rig.set(macroId(0), 0.0f);
    rig.settle();
    rig.noteOn(1, 57, 1.0f);
    const auto open = rig.render(kSettleSamples + kMeasureSamples);
    CHECK(rms(open, kSettleSamples) > 0.01);

    Rig closed(true);
    closed.route(0, ModSource::Macro1, idOf(Param::Osc1Level), -100.0f);
    closed.set(macroId(0), 100.0f);
    closed.settle();
    closed.noteOn(1, 57, 1.0f);
    const auto silent = closed.render(kSettleSamples + kMeasureSamples);
    CHECK(rms(silent, kSettleSamples) < 1.0e-6);
}

TEST_CASE("Velocity routed to cutoff brightens harder notes, voice by voice", "[engine][modulation]")
{
    const auto measure = [](bool routed, float velocity)
    {
        Rig rig(true);
        darkPatch(rig);

        if (routed)
            rig.route(0, ModSource::Velocity, idOf(Param::Cutoff), 60.0f);
        else
            rig.compile();

        rig.settle();
        rig.noteOn(1, 45, velocity);
        return brightness(rig.render(kSettleSamples + kMeasureSamples), kSettleSamples);
    };

    const auto unroutedSoft = measure(false, 0.2f);
    const auto unroutedHard = measure(false, 1.0f);
    const auto routedSoft = measure(true, 0.2f);
    const auto routedHard = measure(true, 1.0f);

    // Unrouted, velocity does not touch the filter (velocity-to-amp is off in this patch).
    CHECK(std::abs(unroutedHard - unroutedSoft) < 0.01 * unroutedSoft);

    // Routed, a hard note is markedly brighter than a soft one, and both brighter than unrouted.
    CHECK(routedHard > 1.5 * routedSoft);
    CHECK(routedSoft > unroutedSoft);
}

TEST_CASE("The mod wheel routed to cutoff opens the filter", "[engine][modulation]")
{
    const auto measure = [](float wheel)
    {
        Rig rig(true);
        darkPatch(rig);
        rig.route(0, ModSource::ModWheel, idOf(Param::Cutoff), 70.0f);
        rig.settle();
        rig.noteOn(1, 45, 1.0f);
        return brightness(rig.render(kSettleSamples + kMeasureSamples, wheel), kSettleSamples);
    };

    CHECK(measure(1.0f) > 1.5 * measure(0.0f));
}

TEST_CASE("Dream80's filter envelope reaches the matrix as Env 2", "[engine][modulation]")
{
    // Env 2 -> oscillator 1 level at -100 %: with the filter envelope's sustain at full the
    // oscillator is shut once the attack is over; with it at zero it plays.
    const auto measure = [](float filterSustain)
    {
        Rig rig(true);
        darkPatch(rig);
        rig.set(Param::FilterAttack, 0.001f);
        rig.set(Param::FilterDecay, 0.01f);
        rig.set(Param::FilterSustain, filterSustain);
        rig.route(0, ModSource::Env2, idOf(Param::Osc1Level), -100.0f);
        rig.settle();
        rig.noteOn(1, 57, 1.0f);
        return rms(rig.render(kSettleSamples + kMeasureSamples), kSettleSamples);
    };

    CHECK(measure(0.0f) > 0.01);
    CHECK(measure(100.0f) < 1.0e-4);
}

TEST_CASE("Rendering with a routed plan neither allocates nor locks", "[engine][modulation][rt-safety]")
{
    Rig rig(true);
    rig.route(0, ModSource::Velocity, idOf(Param::Cutoff), 50.0f);
    rig.route(1, ModSource::Lfo1, idOf(Param::Osc1Fine), 30.0f);
    rig.route(2, ModSource::Env1, idOf(Param::AmpRelease), 20.0f); // per-voice envelope reconfiguration
    rig.route(3, ModSource::Macro2, std::string{ modSlotAmountId(0) }, 40.0f);
    rig.route(4, ModSource::NoteRandom, idOf(Param::LfoRate), 25.0f);
    rig.settle();

    // Notes start outside the guarded scope, as the allocator's bookkeeping is tested elsewhere;
    // rendering evaluates every voice's slots at every tick.
    for (std::uint32_t n = 0; n < 6; ++n)
        rig.noteOn(n + 1, 40 + 5 * static_cast<int>(n), 0.15f * static_cast<float>(n + 1));

    std::vector<float> left(kBlock);
    std::vector<float> right(kBlock);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();
    {
        const RtGuard::Scope scope;

        for (int block = 0; block < 200; ++block)
        {
            rig.matrix.beginBlock(rig.registry, 0.5f, 0.0f, 0.0f);
            ModulationContext context;
            context.matrix = &rig.matrix;
            rig.engine->beginBlock(rig.registry, context);
            rig.engine->render(left, right);
        }
    }
    CHECK(RtGuard::violationCount() == 0);
    RtGuard::setAbortOnViolation(previousAbort);
}

TEST_CASE("Every Dream80 parameter offered as a destination responds to modulation",
          "[engine][dream80][modulation]")
{
    // ADR-026: an engine must apply offsets to every parameter it marks isModDestination, or the
    // matrix offers a target that does nothing. A patch in which every such control is audible:
    // three oscillators (one a pulse, for the width), noise, a high-pass, an LFO on pitch that
    // restarts with each note (for its phase), the wheel up (for wheel vibrato) and per-note
    // pressure (for pressure to cutoff, level and pitch), high-pass resonance, the ribbon held off centre,
    // layer 2 and the ring modulator on. Each destination in turn gets a constant +/-50 % from Macro 1, and
    // the note must sound different from the same patch unrouted.
    const auto configure = [](Rig& rig)
    {
        rig.set(Param::Osc1Wave, 1.0f);
        rig.set(Param::PulseWidth, 30.0f); // the default, 50 %, is the top of its range
        rig.set(Param::Osc2On, 1.0f);
        rig.set(Param::Osc3On, 1.0f);
        rig.set(Param::Osc2Level, 50.0f);
        rig.set(Param::Osc3Level, 50.0f);
        rig.set(Param::NoiseLevel, 20.0f);
        rig.set(Param::HighPass, 200.0f);
        rig.set(Param::LfoAmount, 30.0f);
        rig.set(Param::LfoRetrigger, 1.0f);
        rig.set(Param::FilterEnvAmount, 30.0f);
        rig.set(Param::PressureToCutoff, 30.0f);
        rig.set(Param::HighPassResonance, 30.0f);
        rig.set(Param::Ribbon, 30.0f); // so the ribbon's range has something to scale
        rig.set(Param::Layer2On, 1.0f);
        rig.set(Param::Layer2Resonance, 30.0f);
        rig.set(Param::RingDepth, 30.0f);
        rig.set(Param::RingSweep, 12.0f); // so the ring's attack and decay move something
        rig.set(macroId(0), 100.0f);
        rig.settle();
    };

    const auto play = [&](Rig& rig)
    {
        // As in a host: blocks have run before the note, so the matrix has ticked.
        (void)rig.render(kBlock, 0.5f);
        rig.noteOn(1, 57, 0.6f);
        NoteExpression pressure;
        pressure.pressure = 0.5f;
        rig.allocator.noteExpression(1, pressure);
        auto out = rig.render(12000, 0.5f);
        rig.noteOff(1, 57);
        const auto tail = rig.render(12000, 0.5f);
        out.insert(out.end(), tail.begin(), tail.end());
        return out;
    };

    Rig reference{ true };
    configure(reference);
    const auto unrouted = play(reference);

    int checked = 0;

    for (const auto& spec : dream80::params())
    {
        if (!spec.isModDestination)
            continue;

        for (const auto amount : { 50.0f, -50.0f })
        {
            // A direction in which the default already sits at the end of its range cannot move.
            const auto start = spec.range.toNormalised(spec.defaultPlain);

            if ((amount > 0.0f && start >= 1.0f) || (amount < 0.0f && start <= 0.0f))
                continue;

            Rig rig{ true };
            configure(rig);
            rig.route(0, ModSource::Macro1, spec.id, amount);
            const auto routed = play(rig);

            double difference = 0.0;
            double level = 0.0;

            for (std::size_t i = 0; i < routed.size(); ++i)
            {
                difference += std::abs(static_cast<double>(routed[i]) - unrouted[i]);
                level += std::abs(static_cast<double>(unrouted[i]));
            }

            INFO(std::string{ spec.id } << " at " << amount << " %: mean difference "
                                        << difference / static_cast<double>(routed.size()) << ", relative "
                                        << difference / level);
            CHECK(difference > 1.0e-3 * level);
        }

        ++checked;
    }

    CHECK(checked == 48); // 28, + 7 for ADR-031, + 13 for layer 2 and the ring modulator (ADR-032)
}
