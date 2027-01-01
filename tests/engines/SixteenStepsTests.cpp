// Sixteen Steps: the engine end to end, driven through the voice allocator as the plugin drives it,
// with and without a mod matrix.

#include "engines/EngineBase/EngineFactory.h"
#include "engines/SixteenSteps/SixteenStepsEngine.h"

#include "core/modulation/ModMatrix.h"
#include "core/modulation/ModParams.h"
#include "core/modulation/ModPlan.h"
#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"
#include "core/voice/VoiceAllocator.h"
#include "dsp/DspTestUtils.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using Catch::Approx;
using relic::AllocatorSettings;
using relic::EngineFactory;
using relic::EnginePrepare;
using relic::ModSource;
using relic::ModulationContext;
using relic::NoteOffEvent;
using relic::NoteOnEvent;
using relic::ParameterRegistry;
using relic::RtGuard;
using relic::SixteenStepsEngine;
using relic::VoiceAllocator;
using relic::VoiceModeSetting;
using relic::sixteensteps::Column;
using relic::sixteensteps::Direction;
using relic::sixteensteps::Lane;
using relic::sixteensteps::Param;
using relic::sixteensteps::Row;

namespace
{

/** The engine's own rate: 48 kHz at 2x, as the plugin runs it. */
constexpr double kRate = 96000.0;
constexpr int kMaxBlock = 1024;

std::string_view idOf(Param p)
{
    return relic::sixteensteps::params()[static_cast<std::size_t>(relic::sixteensteps::index(p))].id;
}

struct Rig
{
    explicit Rig(int voices = 4, bool withMatrix = false)
        : useMatrix(withMatrix)
    {
        registry.add(relic::globalParams());
        registry.add(relic::sixteensteps::params());
        registry.add(relic::modulationParams());
        const auto error = registry.finalise();
        REQUIRE(error.empty());

        // Deterministic and in tune unless a test asks otherwise.
        set(relic::ids::kAge, 0.0f);

        engine = std::make_unique<SixteenStepsEngine>();
        settle();

        allocator.setTarget(engine.get());
        AllocatorSettings s;
        s.mode = VoiceModeSetting::Poly;
        s.voices = voices;
        allocator.setSettings(s);
    }

    void set(std::string_view id, float plain)
    {
        const auto index = registry.indexOf(id);
        REQUIRE(index >= 0);
        registry.setPlain(index, plain);
    }

    void set(Param p, float plain) { set(idOf(p), plain); }

    // NOLINTNEXTLINE(readability-make-member-function-const): changes the engine it owns
    void pin(Row r, Column c, float level)
    {
        engine->pinMatrix()->setPin(static_cast<int>(r), static_cast<int>(c), level);
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): changes the engine it owns
    void clearPins() { engine->pinMatrix()->clear(); }

    // NOLINTNEXTLINE(readability-make-member-function-const): changes the engine it owns
    void step(Lane lane, int s, float value)
    {
        engine->stepPattern()->setPin(static_cast<int>(lane), s, value);
    }

    /** Routes @p slot and recompiles. */
    void route(int slot, ModSource source, std::string_view destination, float amountPercent)
    {
        auto& r = routing.slots[static_cast<std::size_t>(slot)];
        r.source = source;
        r.destination = std::string{ destination };
        set(relic::modSlotAmountId(slot), amountPercent);
        auto next = relic::compileModPlan(routing, registry);
        matrix.setPlan(next.get());
        plan = std::move(next);
    }

    /** Snaps every smoother to the current values, as a preset load does. */
    void settle()
    {
        engine->prepare(EnginePrepare{ kRate, kMaxBlock, 32, 0 }, registry);
        matrix.prepare(registry, kRate, 32, SixteenStepsEngine::kControlInterval);
    }

    void noteOn(std::uint32_t id, int note, float velocity = 1.0f)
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

    /** Renders @p count samples in blocks of @p blockSize; returns the left channel. */
    // NOLINTNEXTLINE(readability-make-member-function-const): runs the engine it owns, which changes it
    std::vector<float> render(int count, int blockSize = 256, std::vector<float>* rightOut = nullptr)
    {
        std::vector<float> left(static_cast<std::size_t>(count), 0.0f);
        std::vector<float> right(static_cast<std::size_t>(count), 0.0f);

        for (int start = 0; start < count; start += blockSize)
        {
            const auto n = static_cast<std::size_t>(std::min(blockSize, count - start));
            auto blockContext = context;

            if (useMatrix)
            {
                matrix.beginBlock(registry, 0.0f, 0.0f, 0.0f);
                blockContext.matrix = &matrix;
            }

            engine->beginBlock(registry, blockContext);
            engine->render(std::span{ left }.subspan(static_cast<std::size_t>(start), n),
                           std::span{ right }.subspan(static_cast<std::size_t>(start), n));
        }

        if (rightOut != nullptr)
            *rightOut = std::move(right);

        return left;
    }

    bool useMatrix;
    ParameterRegistry registry;
    std::unique_ptr<SixteenStepsEngine> engine;
    VoiceAllocator allocator;
    ModulationContext context{};
    relic::ModMatrix matrix;
    relic::ModRouting routing;
    std::unique_ptr<relic::ModPlan> plan;
};

/** Oscillator 3's sine through the amplifier, held fully open, to both outputs: the plainest patch,
    whose spectrum peak is the oscillator's pitch. */
void sinePatch(Rig& rig)
{
    rig.clearPins();
    rig.pin(Row::Osc3Sine, Column::AmpInput, 1.0f);
    rig.pin(Row::Amp, Column::OutLeft, 1.0f);
    rig.pin(Row::Amp, Column::OutRight, 1.0f);
    rig.set(Param::Osc3Pitch, 0.0f);
    rig.set(Param::Osc3KeyTrack, 1.0f);
    rig.set(Param::Osc3SineLevel, 100.0f);
    rig.set(Param::AmpGain, 100.0f);
    rig.settle();
}

/** A source patched straight to the left output, the amplifier bypassed: what the source does,
    sample by sample, times kVoiceGain (one voice, centred). */
void probePatch(Rig& rig, Row source)
{
    rig.clearPins();
    rig.pin(source, Column::OutLeft, 1.0f);
    rig.settle();
}

/** Free-running sequencer at @p stepsPerSecond, no host tempo. */
void freeClock(Rig& rig, float stepsPerSecond)
{
    rig.set(Param::SeqSync, 0.0f);
    rig.set(Param::SeqRate, stepsPerSecond);
}

double pitchOf(std::span<const float> signal)
{
    return relic::test::peakFrequencyHz(relic::test::analyse(signal, kRate, 15), 20.0);
}

float cents(double measured, double expected)
{
    return static_cast<float>(1200.0 * std::log2(measured / expected));
}

double hzOf(double note)
{
    return 440.0 * std::exp2((note - 69.0) / 12.0);
}

float db(float ratio)
{
    return 20.0f * std::log10(ratio);
}

/** The step the sequencer is on at the middle of each of @p count steps of @p samplesPerStep. */
std::vector<int> visitedSteps(Rig& rig, int count, int samplesPerStep)
{
    std::vector<int> steps;
    (void)rig.render(samplesPerStep / 2, 97);

    for (int k = 0; k < count; ++k)
    {
        steps.push_back(rig.engine->currentStep());
        (void)rig.render(samplesPerStep, 97);
    }

    return steps;
}

} // namespace

TEST_CASE("Sixteen Steps registers itself and describes its parameters", "[engine][sixteensteps]")
{
    relic::registerAllEngines();
    const auto created = EngineFactory::create("sixteensteps");
    REQUIRE(created != nullptr);
    CHECK(created->describe().id == "sixteensteps");

    const auto& d = SixteenStepsEngine::descriptor();
    CHECK(d.displayName == "Sixteen Steps");
    CHECK(d.params.size() == static_cast<std::size_t>(relic::sixteensteps::kNumParams));
    CHECK(d.nativeVoices == 4);

    std::set<std::string> ids;

    for (const auto& spec : d.params)
    {
        CHECK(std::string_view{ spec.id }.starts_with("engine.sixteensteps."));
        CHECK(ids.insert(std::string{ spec.id }).second);
        CHECK(spec.range.minValue <= spec.defaultPlain);
        CHECK(spec.defaultPlain <= spec.range.maxValue);
    }

    CHECK(created->pinMatrix() != nullptr);
    REQUIRE(created->stepPattern() != nullptr);
    CHECK(created->stepPattern()->rows() == relic::sixteensteps::kNumLanes);
    CHECK(created->stepPattern()->columns() == relic::sixteensteps::kNumSteps);
}

TEST_CASE("Sixteen Steps is silent with no notes, and with no pins", "[engine][sixteensteps]")
{
    Rig rig;
    CHECK(relic::test::peakMagnitude(rig.render(48000)) == 0.0f);

    rig.clearPins();
    rig.noteOn(1, 60);
    CHECK(relic::test::peakMagnitude(rig.render(8192)) == 0.0f);
}

TEST_CASE("Sixteen Steps default patch plays a note and releases to silence", "[engine][sixteensteps]")
{
    Rig rig;
    rig.noteOn(1, 57);
    const auto held = rig.render(48000);
    const auto level = relic::test::rms(std::span{ held }.subspan(4800, 9600));
    WARN("default patch, 0.05-0.15 s, RMS " << db(level) << " dBFS");
    CHECK(level > 0.02f);
    CHECK(relic::test::peakMagnitude(held) < 1.0f);
    CHECK(relic::test::allFinite(held));

    // Envelope 1 releases in 0.3 s at the default; then the voice frees.
    rig.noteOff(1, 57);
    const auto after = rig.render(96000 * 2);
    CHECK(relic::test::peakMagnitude(std::span{ after }.subspan(after.size() / 2)) == 0.0f);
    CHECK(rig.engine->soundingVoiceCount() == 0);
}

TEST_CASE("Sixteen Steps oscillators play in tune and follow PITCH and key tracking",
          "[engine][sixteensteps]")
{
    {
        Rig rig;
        sinePatch(rig);
        rig.noteOn(1, 57);
        const auto out = rig.render(65536);
        const auto f = pitchOf(std::span{ out }.subspan(16384));
        WARN("oscillator 3 sine at A3: " << f << " Hz");
        CHECK(std::abs(cents(f, hzOf(57))) < 2.0f);
    }
    {
        Rig rig;
        sinePatch(rig);
        rig.set(Param::Osc3Pitch, 7.0f);
        rig.settle();
        rig.noteOn(1, 57);
        const auto out = rig.render(65536);
        CHECK(std::abs(cents(pitchOf(std::span{ out }.subspan(16384)), hzOf(64))) < 2.0f);
    }
    {
        // Key tracking off: middle C whatever the key.
        Rig rig;
        sinePatch(rig);
        rig.set(Param::Osc3KeyTrack, 0.0f);
        rig.settle();
        rig.noteOn(1, 45);
        const auto out = rig.render(65536);
        CHECK(std::abs(cents(pitchOf(std::span{ out }.subspan(16384)), hzOf(60))) < 2.0f);
    }
}

TEST_CASE("Sixteen Steps oscillator 2 syncs to oscillator 1", "[engine][sixteensteps]")
{
    // Oscillator 2's saw a fifth above oscillator 1, alone at the output. Free, its fundamental is
    // its own; synced, the waveform repeats at oscillator 1's period, so its lowest partial is
    // oscillator 1's pitch and nothing sits at oscillator 2's own.
    const auto render = [](bool sync)
    {
        Rig rig;
        rig.clearPins();
        rig.pin(Row::Osc2Saw, Column::OutLeft, 1.0f);
        rig.set(Param::Osc2Pitch, 7.0f);
        rig.set(Param::Osc2Sync, sync ? 1.0f : 0.0f);
        rig.settle();
        rig.noteOn(1, 45);
        const auto out = rig.render(65536);
        return relic::test::analyse(std::span{ out }.subspan(16384), kRate, 15);
    };

    const auto free = render(false);
    const auto synced = render(true);
    const auto f1 = hzOf(45);
    const auto f2 = hzOf(52);

    WARN("at osc 1's pitch: free " << free.levelDbAt(f1) << " dB, synced " << synced.levelDbAt(f1)
                                   << " dB; at osc 2's: free " << free.levelDbAt(f2) << " dB, synced "
                                   << synced.levelDbAt(f2) << " dB");
    CHECK(free.levelDbAt(f1) < free.levelDbAt(f2) - 40.0f);
    CHECK(synced.levelDbAt(f1) > synced.levelDbAt(f2) + 10.0f);
    CHECK(std::abs(cents(relic::test::peakFrequencyHz(synced, 20.0), f1)) < 5.0f);
}

TEST_CASE("Sixteen Steps filter self-oscillates at its cutoff and tracks the keyboard",
          "[engine][sixteensteps]")
{
    // A whisper of noise starts it; full resonance sustains it.
    const auto selfOscillation = [](int note)
    {
        Rig rig;
        rig.clearPins();
        rig.pin(Row::Noise, Column::FilterInput, 1.0f);
        rig.pin(Row::Filter, Column::AmpInput, 1.0f);
        rig.pin(Row::Amp, Column::OutLeft, 1.0f);
        rig.set(Param::AmpGain, 100.0f);
        rig.set(Param::NoiseLevel, 0.1f);
        rig.set(Param::FilterResonance, 100.0f);
        rig.set(Param::FilterCutoff, 1000.0f);
        rig.set(Param::FilterKeyTrack, 100.0f);
        rig.set(Param::FilterDrive, 0.0f);
        rig.settle();
        rig.noteOn(1, note);
        return rig.render(96000 * 2);
    };

    const auto atC = selfOscillation(60);
    const auto atC5 = selfOscillation(72);
    const auto f1 = pitchOf(std::span{ atC }.subspan(atC.size() / 4));
    const auto f2 = pitchOf(std::span{ atC5 }.subspan(atC5.size() / 4));
    WARN("self-oscillation: " << f1 << " Hz at middle C (cutoff 1000 Hz), " << f2 << " Hz an octave up");

    CHECK(std::abs(cents(f1, 1000.0)) < 50.0f);
    CHECK(std::abs(cents(f2, 2.0 * f1)) < 10.0f);
    CHECK(relic::test::peakMagnitude(atC) < 1.0f);
}

TEST_CASE("Sixteen Steps ring modulator multiplies its two inputs", "[engine][sixteensteps]")
{
    // Oscillator 3's sine times the sequencer's row A, held at -0.5 on
    // every step: the product is exactly the sine scaled by -0.5, sample for sample.
    Rig rig;
    rig.clearPins();
    rig.pin(Row::Osc3Sine, Column::RingA, 1.0f);
    rig.pin(Row::SeqA, Column::RingB, 1.0f);
    rig.pin(Row::Ring, Column::OutLeft, 1.0f);
    rig.pin(Row::Osc3Sine, Column::OutRight, 1.0f);
    rig.set(Param::Osc3Pitch, 9.0f);
    rig.set(Param::Osc3SineLevel, 100.0f);
    rig.set(Param::RingLevel, 100.0f);
    rig.set(Param::SeqQuantize, 0.0f);
    for (int s = 0; s < relic::sixteensteps::kNumSteps; ++s)
        rig.step(Lane::A, s, -0.5f);
    rig.settle();
    rig.noteOn(1, 60);
    std::vector<float> right;
    const auto left = rig.render(24000, 256, &right);

    float worst = 0.0f;
    for (std::size_t i = 100; i < left.size(); ++i)
        worst = std::max(worst, std::abs(left[i] + 0.5f * right[i]));

    WARN("ring: |ring - sine x (-0.5)| at most " << worst);
    CHECK(worst < 1.0e-6f);
}

TEST_CASE("Sixteen Steps sequencer steps at its own rate and at the host's tempo", "[engine][sixteensteps]")
{
    SECTION("Free: 8 steps a second is 12000 samples a step")
    {
        Rig rig;
        freeClock(rig, 8.0f);
        rig.settle();
        const auto steps = visitedSteps(rig, 20, 12000);
        for (int k = 0; k < 20; ++k)
            CHECK(steps[static_cast<std::size_t>(k)] == k % 16);
    }

    SECTION("Synced: 1/16 at 120 bpm is 8 steps a second")
    {
        Rig rig;
        rig.context.bpm = 120.0;
        rig.set(Param::SeqDivision, static_cast<float>(relic::sixteensteps::Division::Sixteenth));
        rig.settle();
        const auto steps = visitedSteps(rig, 20, 12000);
        for (int k = 0; k < 20; ++k)
            CHECK(steps[static_cast<std::size_t>(k)] == k % 16);
    }

    SECTION("Synced: 1/8 triplets at 90 bpm is 4.5 steps a second")
    {
        Rig rig;
        rig.context.bpm = 90.0;
        rig.set(Param::SeqDivision, static_cast<float>(relic::sixteensteps::Division::EighthTriplet));
        rig.settle();
        const auto steps = visitedSteps(rig, 18, 96000 * 2 / 9);
        for (int k = 0; k < 18; ++k)
            CHECK(steps[static_cast<std::size_t>(k)] == k % 16);
    }

    SECTION("Stopped: it holds its step")
    {
        Rig rig;
        freeClock(rig, 8.0f);
        rig.set(Param::SeqRun, 0.0f);
        rig.settle();
        const auto steps = visitedSteps(rig, 5, 12000);
        for (const auto s : steps)
            CHECK(s == 0);
    }
}

TEST_CASE("Sixteen Steps sequencer length and directions", "[engine][sixteensteps]")
{
    const auto run = [](Direction d, int length, int count)
    {
        Rig rig;
        freeClock(rig, 8.0f);
        rig.set(Param::SeqLength, static_cast<float>(length));
        rig.set(Param::SeqDirection, static_cast<float>(d));
        rig.settle();
        // A key restarts the sequence from its first step for the direction, then lets go.
        rig.noteOn(1, 60);
        (void)rig.render(1);
        rig.noteOff(1, 60);
        return visitedSteps(rig, count, 12000);
    };

    CHECK(run(Direction::Forward, 3, 7) == std::vector<int>{ 0, 1, 2, 0, 1, 2, 0 });
    CHECK(run(Direction::Backward, 4, 6) == std::vector<int>{ 3, 2, 1, 0, 3, 2 });
    CHECK(run(Direction::PingPong, 4, 9) == std::vector<int>{ 0, 1, 2, 3, 2, 1, 0, 1, 2 });
    CHECK(run(Direction::PingPong, 1, 3) == std::vector<int>{ 0, 0, 0 });

    const auto random = run(Direction::Random, 5, 200);
    std::array<int, 5> seen{};
    for (const auto s : random)
    {
        REQUIRE(s >= 0);
        REQUIRE(s < 5);
        ++seen[static_cast<std::size_t>(s)];
    }
    for (const auto count : seen)
        CHECK(count > 20); // 40 expected each
    CHECK(random == run(Direction::Random, 5, 200));
}

TEST_CASE("Sixteen Steps key reset restarts the sequence at the first key", "[engine][sixteensteps]")
{
    const auto stepAfterKey = [](bool reset)
    {
        Rig rig;
        freeClock(rig, 8.0f);
        rig.set(Param::SeqKeyReset, reset ? 1.0f : 0.0f);
        rig.settle();
        (void)rig.render(12000 * 5 + 6000); // half-way through step 5
        rig.noteOn(1, 60);
        (void)rig.render(100);
        const auto first = rig.engine->currentStep();

        // A second key while the first is held does not restart it.
        (void)rig.render(12000 * 2);
        rig.noteOn(2, 64);
        (void)rig.render(100);
        return std::array<int, 2>{ first, rig.engine->currentStep() };
    };

    CHECK(stepAfterKey(true) == std::array<int, 2>{ 0, 2 });
    CHECK(stepAfterKey(false) == std::array<int, 2>{ 5, 7 });
}

TEST_CASE("Sixteen Steps row A transposes by semitones through a full pin", "[engine][sixteensteps]")
{
    // Row A into oscillator 3's pitch at a full pin: each quantized step is one semitone.
    constexpr std::array<int, 4> kSemitones{ 0, 7, 12, -5 };

    const auto measure = [&](bool quantize, float nudge)
    {
        Rig rig;
        sinePatch(rig);
        rig.pin(Row::SeqA, Column::Osc3Pitch, 1.0f);
        freeClock(rig, 1.0f); // 96000 samples a step
        rig.set(Param::SeqLength, 4.0f);
        rig.set(Param::SeqQuantize, quantize ? 1.0f : 0.0f);
        for (int s = 0; s < 4; ++s)
            rig.step(
                Lane::A, s, (static_cast<float>(kSemitones[static_cast<std::size_t>(s)]) + nudge) / 48.0f);
        rig.settle();
        rig.noteOn(1, 57);
        const auto out = rig.render(96000 * 4);

        std::array<float, 4> offsetCents{};
        for (std::size_t s = 0; s < 4; ++s)
        {
            const auto f = pitchOf(std::span{ out }.subspan(s * 96000 + 16000, 65536));
            offsetCents[s] = cents(f, hzOf(57 + kSemitones[s]));
        }
        return offsetCents;
    };

    // A step 0.3 semitones off the grid: quantized, it lands on the semitone; not, 30 cents sharp.
    for (const auto c : measure(true, 0.3f))
        CHECK(std::abs(c) < 2.0f);

    const auto unquantized = measure(false, 0.3f);
    WARN("unquantized, 0.3 semitones off the grid: " << unquantized[0] << ", " << unquantized[1] << ", "
                                                     << unquantized[2] << ", " << unquantized[3] << " cents");
    for (const auto c : unquantized)
        CHECK(std::abs(c - 30.0f) < 3.0f);
}

TEST_CASE("Sixteen Steps sequencer gates the envelopes of a held key", "[engine][sixteensteps]")
{
    // Gates open on even steps, rests on odd; a fast envelope; half-length gates.
    Rig rig;
    rig.set(Param::SeqGatesEnvelopes, 1.0f);
    freeClock(rig, 8.0f);
    rig.set(Param::SeqGateLength, 50.0f);
    rig.set(Param::Env1Attack, 0.001f);
    rig.set(Param::Env1Decay, 0.01f);
    rig.set(Param::Env1Sustain, 100.0f);
    rig.set(Param::Env1Release, 0.002f);
    for (int s = 0; s < relic::sixteensteps::kNumSteps; ++s)
        rig.step(Lane::Gate, s, s % 2 == 0 ? 1.0f : 0.0f);
    rig.settle();
    rig.noteOn(1, 57);
    const auto out = rig.render(12000 * 8);

    for (int s = 0; s < 8; ++s)
    {
        const auto start = static_cast<std::size_t>(s) * 12000;
        const auto gated = relic::test::rms(std::span{ out }.subspan(start + 1000, 4000));
        const auto closed = relic::test::rms(std::span{ out }.subspan(start + 7000, 4000));
        INFO("step " << s << ": first half " << gated << ", second half " << closed);

        if (s % 2 == 0)
        {
            CHECK(gated > 0.02f);
            CHECK(closed < 1.0e-4f); // its gate closed at half the step, and 2 ms of release
        }
        else
        {
            CHECK(gated < 1.0e-4f); // a rest
            CHECK(closed < 1.0e-4f);
        }
    }

    // The key held throughout: the voice never ends between steps. Released, it ends.
    CHECK(rig.engine->soundingVoiceCount() == 1);
    rig.noteOff(1, 57);
    (void)rig.render(12000);
    CHECK(rig.engine->soundingVoiceCount() == 0);
}

TEST_CASE("Sixteen Steps sequencer rows are sources with slew", "[engine][sixteensteps]")
{
    const auto render = [](float slew)
    {
        Rig rig;
        probePatch(rig, Row::SeqB);
        freeClock(rig, 8.0f);
        rig.set(Param::SeqSlew, slew);
        rig.step(Lane::B, 0, 0.0f);
        rig.step(Lane::B, 1, 0.8f);
        rig.settle();
        rig.noteOn(1, 60);
        return rig.render(12000 * 2);
    };

    const auto gain = SixteenStepsEngine::kVoiceGain;
    const auto hard = render(0.0f);
    CHECK(hard[6000] == 0.0f);
    CHECK(hard[12000 + 10] == Approx(0.8f * gain));

    // Slew 100 %: an RC whose time constant is a quarter of the step, so at the step's end it has
    // covered 1 - e^-4 of the way, and a quarter of the way in, 1 - e^-1.
    const auto slewed = render(100.0f);
    const auto quarter = slewed[12000 + 3000] / (0.8f * gain);
    const auto end = slewed[12000 + 11999] / (0.8f * gain);
    WARN("slew 100 %: " << quarter << " at a quarter step (predicted 0.632), " << end
                        << " at its end (0.982)");
    CHECK(quarter == Approx(1.0f - std::exp(-1.0f)).margin(0.01f));
    CHECK(end == Approx(1.0f - std::exp(-4.0f)).margin(0.01f));
}

TEST_CASE("Sixteen Steps sample-and-hold on its own clock and on the sequencer's", "[engine][sixteensteps]")
{
    const auto changes = [](const std::vector<float>& signal)
    {
        int count = 0;
        for (std::size_t i = 1; i < signal.size(); ++i)
            if (signal[i] > signal[i - 1] || signal[i] < signal[i - 1])
                ++count;
        return count;
    };

    SECTION("Own clock, sampling its noise: 20 Hz is 20 new values a second")
    {
        Rig rig;
        probePatch(rig, Row::SampleHold);
        rig.set(Param::HoldRate, 20.0f);
        rig.settle();
        rig.noteOn(1, 60);
        const auto out = rig.render(96000);
        // The first value on the note's first sample, then one every 4800 samples.
        CHECK(changes(out) >= 19);
        CHECK(changes(out) <= 20);
        CHECK(relic::test::peakMagnitude(out) <= SixteenStepsEngine::kVoiceGain);
    }

    SECTION("Sequencer clock, sampling what is patched into it")
    {
        Rig rig;
        probePatch(rig, Row::SampleHold);
        rig.pin(Row::Osc3Triangle, Column::HoldInput, 1.0f);
        rig.set(Param::HoldClock, static_cast<float>(relic::sixteensteps::HoldClock::Sequencer));
        freeClock(rig, 8.0f);
        rig.settle();
        rig.noteOn(1, 60);
        const auto out = rig.render(96000);
        CHECK(changes(out) == 7); // the steps after the first, in one second at 8 a second
        CHECK(relic::test::peakMagnitude(out) > 0.0f);
    }
}

TEST_CASE("Sixteen Steps velocity scales the amplifier by the set amount", "[engine][sixteensteps]")
{
    const auto level = [](float velocity)
    {
        Rig rig;
        rig.set(Param::AmpVelocity, 100.0f);
        rig.settle();
        rig.noteOn(1, 57, velocity);
        const auto out = rig.render(24000);
        return relic::test::rms(std::span{ out }.subspan(4800, 9600));
    };

    CHECK(level(0.5f) / level(1.0f) == Approx(0.5f).margin(0.01f));
}

TEST_CASE("Sixteen Steps kill fades out in a few milliseconds without a step", "[engine][sixteensteps]")
{
    Rig rig;
    rig.noteOn(1, 45);
    const auto before = rig.render(9600);
    rig.engine->killVoice(0);
    const auto after = rig.render(9600);

    CHECK(relic::test::peakMagnitude(std::span{ after }.subspan(400)) == 0.0f); // 3 ms is 288 samples
    CHECK(rig.engine->soundingVoiceCount() == 0);
    CHECK(std::abs(after.front() - before.back()) < 0.05f);
}

TEST_CASE("Sixteen Steps stays bounded and finite with any patch and pattern", "[engine][sixteensteps]")
{
    relic::Rng rng(41);

    for (int trial = 0; trial < 24; ++trial)
    {
        Rig rig;
        rig.clearPins();

        for (int k = 0; k < 24; ++k)
            rig.engine->pinMatrix()->setPin(static_cast<int>(rng.nextBelow(relic::sixteensteps::kNumRows)),
                                            static_cast<int>(rng.nextBelow(relic::sixteensteps::kNumColumns)),
                                            rng.nextBipolar());

        for (int s = 0; s < relic::sixteensteps::kNumSteps; ++s)
            for (int lane = 0; lane < relic::sixteensteps::kNumLanes; ++lane)
                rig.engine->stepPattern()->setPin(lane, s, rng.nextBipolar());

        rig.pin(Row::Filter, Column::OutLeft, 1.0f);
        rig.pin(Row::Filter, Column::FilterInput, 1.0f); // the filter into itself
        rig.set(Param::FilterResonance, rng.nextBool(0.5f) ? 100.0f : 0.0f);
        rig.set(Param::FilterDrive, 100.0f);
        rig.set(Param::SeqGatesEnvelopes, rng.nextBool(0.5f) ? 1.0f : 0.0f);
        rig.set(Param::SeqDirection, static_cast<float>(rng.nextBelow(4)));
        rig.set(Param::AmpGain, 100.0f);
        freeClock(rig, 50.0f);
        rig.settle();
        rig.noteOn(1, 24 + static_cast<int>(rng.nextBelow(72)));
        rig.noteOn(2, 24 + static_cast<int>(rng.nextBelow(72)));
        const auto out = rig.render(48000, 97);

        INFO("trial " << trial);
        REQUIRE(relic::test::allFinite(out));
        // Each voice's outputs meet the rails at 4, times kVoiceGain: two voices reach 2.0 at most.
        CHECK(relic::test::peakMagnitude(out) <= 2.0f);
    }
}

TEST_CASE("Sixteen Steps output does not depend on the block size", "[engine][sixteensteps]")
{
    const auto render = [](int blockSize)
    {
        Rig rig;
        rig.set(relic::ids::kAge, 60.0f);
        rig.pin(Row::Osc3Triangle, Column::FilterCutoff, 0.3f); // a CV read every sample
        rig.pin(Row::SeqA, Column::Osc1Pitch, 1.0f);
        rig.pin(Row::SampleHold, Column::FilterResonance, 0.3f);
        rig.set(Param::SeqGatesEnvelopes, 1.0f);
        rig.set(Param::SeqSlew, 40.0f);
        freeClock(rig, 13.0f);
        for (int s = 0; s < relic::sixteensteps::kNumSteps; ++s)
        {
            rig.step(Lane::A, s, static_cast<float>((s * 5) % 12) / 48.0f);
            rig.step(Lane::Gate, s, s % 3 == 2 ? 0.0f : 1.0f);
        }
        rig.settle();
        rig.noteOn(1, 52);
        return rig.render(96000, blockSize);
    };

    const auto a = render(256);
    const auto b = render(37);

    for (std::size_t i = 0; i < a.size(); ++i)
        REQUIRE(a[i] == b[i]);
}

TEST_CASE("Sixteen Steps is deterministic for a unit seed, and the seed changes the unit",
          "[engine][sixteensteps]")
{
    const auto render = [](float seed)
    {
        Rig rig;
        rig.set(relic::ids::kAge, 80.0f);
        rig.set(relic::ids::kUnitSeed, seed);
        rig.settle();
        rig.noteOn(1, 60);
        return rig.render(24000);
    };

    CHECK(render(3.0f) == render(3.0f));
    CHECK(render(3.0f) != render(4.0f));
}

TEST_CASE("Sixteen Steps saves only a patch and pattern that differ from the defaults",
          "[engine][sixteensteps][state]")
{
    SixteenStepsEngine engine;
    CHECK(engine.getState().isVoid());

    const auto equal = [](relic::PinMatrix& a, relic::PinMatrix& b)
    {
        for (int r = 0; r < a.rows(); ++r)
            for (int c = 0; c < a.columns(); ++c)
                if (a.pin(r, c) > b.pin(r, c) || a.pin(r, c) < b.pin(r, c))
                    return false;
        return true;
    };

    SECTION("Pattern only")
    {
        engine.stepPattern()->setPin(static_cast<int>(Lane::B), 5, -0.25f);
        const auto saved = engine.getState();
        REQUIRE_FALSE(saved.isVoid());
        CHECK_FALSE(saved.getDynamicObject()->hasProperty("pins"));

        SixteenStepsEngine other;
        other.pinMatrix()->clear(); // loading a pattern alone restores the default patch too
        REQUIRE(other.setState(saved, 1));
        CHECK(equal(*engine.stepPattern(), *other.stepPattern()));
        CHECK(equal(*engine.pinMatrix(), *other.pinMatrix()));
    }

    SECTION("Both, and refusals change nothing")
    {
        engine.pinMatrix()->setPin(static_cast<int>(Row::Noise), static_cast<int>(Column::RingA), -0.5f);
        engine.stepPattern()->setPin(static_cast<int>(Lane::Gate), 3, 0.0f);
        const auto saved = engine.getState();

        SixteenStepsEngine other;
        REQUIRE(other.setState(saved, 1));
        CHECK(equal(*engine.stepPattern(), *other.stepPattern()));
        CHECK(equal(*engine.pinMatrix(), *other.pinMatrix()));

        // A bad pattern with a good patch: refused whole.
        auto* bad = new juce::DynamicObject(); // NOLINT(cppcoreguidelines-owning-memory): owned by the var
        bad->setProperty("pins", juce::var{});
        bad->setProperty("steps", juce::var("not a pattern"));
        CHECK_FALSE(other.setState(juce::var{ bad }, 1));
        CHECK_FALSE(other.setState(juce::var("not a state"), 1));
        CHECK(equal(*engine.stepPattern(), *other.stepPattern()));
        CHECK(equal(*engine.pinMatrix(), *other.pinMatrix()));

        REQUIRE(other.setState(juce::var{}, 1));
        CHECK(other.getState().isVoid());
    }
}

TEST_CASE("Sixteen Steps renders without allocating or locking, while pins and steps change",
          "[engine][sixteensteps][rt-safety]")
{
    Rig rig(8);
    rig.set(relic::ids::kAge, 50.0f);
    rig.set(Param::SeqGatesEnvelopes, 1.0f);
    rig.set(Param::SeqDirection, static_cast<float>(Direction::Random));
    rig.pin(Row::SeqA, Column::Osc1Pitch, 1.0f);
    rig.pin(Row::SampleHold, Column::FilterCutoff, 0.2f);
    rig.settle();

    std::vector<float> left(kMaxBlock);
    std::vector<float> right(kMaxBlock);
    relic::Rng rng(11);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    {
        const RtGuard::Scope scope;
        std::uint32_t id = 1;

        for (int block = 0; block < 1500; ++block)
        {
            if (rng.nextUnipolar() < 0.3f)
            {
                NoteOnEvent e;
                e.noteId = id++;
                e.note = static_cast<std::uint8_t>(36 + rng.nextBelow(48));
                e.velocity = rng.nextUnipolar();
                rig.allocator.noteOn(e);
            }

            if (rng.nextUnipolar() < 0.3f && id > 1)
            {
                NoteOffEvent e;
                e.noteId = 1 + rng.nextBelow(id - 1);
                rig.allocator.noteOff(e);
            }

            // The editor moves a pin or a step; the engine recompiles at the next block start.
            if (rng.nextUnipolar() < 0.2f)
                rig.engine->pinMatrix()->setPin(
                    static_cast<int>(rng.nextBelow(relic::sixteensteps::kNumRows)),
                    static_cast<int>(rng.nextBelow(relic::sixteensteps::kNumColumns)),
                    rng.nextBipolar());

            if (rng.nextUnipolar() < 0.2f)
                rig.engine->stepPattern()->setPin(
                    static_cast<int>(rng.nextBelow(relic::sixteensteps::kNumLanes)),
                    static_cast<int>(rng.nextBelow(relic::sixteensteps::kNumSteps)),
                    rng.nextBipolar());

            const auto n = 1 + static_cast<std::size_t>(rng.nextBelow(kMaxBlock - 1));
            rig.engine->beginBlock(rig.registry, rig.context);
            rig.engine->render(std::span{ left }.first(n), std::span{ right }.first(n));
        }
    }

    const auto violations = RtGuard::violationCount();
    RtGuard::setAbortOnViolation(previousAbort);
    CHECK(violations == 0);
}

TEST_CASE("Sixteen Steps voices are independent across filter groups", "[engine][sixteensteps]")
{
    // The ladders run four voices to a SIMD call, as Matrix VC's diode ladders do (RELIC-026): a
    // chord on slots in two groups and different lanes must be the sum of each note rendered alone
    // on the same slot, to the last bit or two where multiply-adds are fused (MatrixVCTests).
    constexpr std::array<int, 4> kSlots{ 0, 2, 5, 7 };
    constexpr std::array<int, 4> kNotes{ 48, 55, 60, 67 };
    constexpr int kSamples = 24000;

    const auto patch = [](Rig& rig)
    {
        rig.pin(Row::Osc3Triangle, Column::FilterCutoff, 0.2f);
        rig.set(Param::FilterResonance, 70.0f);
        rig.set(Param::FilterDrive, 50.0f);
        rig.set(Param::SeqRun, 0.0f);
        rig.settle();
    };

    const auto start = [](int note)
    {
        relic::VoiceStart s;
        s.noteId = static_cast<std::uint32_t>(note);
        s.note = static_cast<std::uint8_t>(note);
        s.velocity = 0.8f;
        return s;
    };

    Rig chord(8);
    patch(chord);
    for (std::size_t i = 0; i < kSlots.size(); ++i)
        chord.engine->startVoice(kSlots[i], start(kNotes[i]));
    const auto together = chord.render(kSamples, 97);

    std::vector<float> sum(static_cast<std::size_t>(kSamples), 0.0f);
    for (std::size_t i = 0; i < kSlots.size(); ++i)
    {
        Rig alone(8);
        patch(alone);
        alone.engine->startVoice(kSlots[i], start(kNotes[i]));
        const auto out = alone.render(kSamples, 97);
        for (std::size_t k = 0; k < sum.size(); ++k)
            sum[k] += out[k];
    }

    CHECK(relic::test::peakMagnitude(together) > 0.01f);
    auto worst = 0.0f;
    for (std::size_t k = 0; k < sum.size(); ++k)
        worst = std::max(worst, std::abs(together[k] - sum[k]));
    WARN("chord against the sum of its notes alone: worst difference " << worst);
    CHECK(worst < 1.0e-6f);
}

namespace
{

/** A patch in which every parameter is audible: every oscillator output, noise and the ring
    modulator into the filter, envelope 2 on the cutoff, the sample-and-hold on oscillator 2's pitch,
    the sequencer's three rows on pitch, cutoff and width, gating the envelopes of a key held then
    released. */
void audiblePatch(Rig& rig, bool freeRunning)
{
    rig.clearPins();

    for (const auto r : { Row::Osc1Saw,
                          Row::Osc1Pulse,
                          Row::Osc2Saw,
                          Row::Osc2Pulse,
                          Row::Osc3Triangle,
                          Row::Osc3Sine,
                          Row::Noise,
                          Row::Ring })
        rig.pin(r, Column::FilterInput, 0.3f);

    rig.pin(Row::Osc1Saw, Column::RingA, 1.0f);
    rig.pin(Row::Osc3Sine, Column::RingB, 1.0f);
    rig.pin(Row::Filter, Column::AmpInput, 1.0f);
    rig.pin(Row::Env1, Column::AmpLevel, 0.7f);
    rig.pin(Row::Amp, Column::OutLeft, 1.0f);
    rig.pin(Row::Amp, Column::OutRight, 1.0f);
    rig.pin(Row::Env2, Column::FilterCutoff, 0.3f);
    rig.pin(Row::SampleHold, Column::Osc2Pitch, 0.05f);
    rig.pin(Row::SeqA, Column::Osc1Pitch, 1.0f);
    rig.pin(Row::SeqB, Column::FilterCutoff, 0.2f);
    rig.pin(Row::SeqC, Column::Osc2Width, 0.5f);

    for (int s = 0; s < relic::sixteensteps::kNumSteps; ++s)
    {
        rig.step(Lane::A, s, (static_cast<float>((s * 7) % 13) + 0.4f) / 48.0f); // off the grid
        rig.step(Lane::B, s, static_cast<float>((s * 3) % 5) / 5.0f - 0.4f);
        rig.step(Lane::C, s, static_cast<float>(s % 4) / 4.0f - 0.3f);
        rig.step(Lane::Gate, s, s % 4 == 3 ? 0.0f : 1.0f);
    }

    rig.context.bpm = 240.0; // 16 steps a second at the default 1/16
    rig.set(Param::SeqGatesEnvelopes, 1.0f);
    rig.set(Param::Osc2Sync, 1.0f);
    rig.set(Param::Osc3Pitch, -24.0f); // audible, and fast enough to move the ring
    rig.set(Param::Osc3KeyTrack, 0.0f);
    rig.set(Param::AmpVelocity, 50.0f);

    if (freeRunning)
        freeClock(rig, 14.0f);

    rig.settle();
}

std::vector<float> playAudible(Rig& rig)
{
    // Blocks before the note, so a key reset has something to reset and the matrix has ticked.
    (void)rig.render(5000);
    rig.noteOn(1, 57, 0.6f);
    auto out = rig.render(36000);
    rig.noteOff(1, 57);
    const auto tail = rig.render(12000);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

double relativeDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    double difference = 0.0;
    double level = 0.0;

    for (std::size_t i = 0; i < a.size(); ++i)
    {
        difference += std::abs(static_cast<double>(a[i]) - b[i]);
        level += std::abs(static_cast<double>(b[i]));
    }

    return level > 0.0 ? difference / level : 0.0;
}

/** SEQ RATE is heard only when the sequencer runs free; every other parameter with it synced. */
bool needsFreeClock(const relic::ParamSpec& spec)
{
    return spec.id == idOf(Param::SeqRate);
}

} // namespace

TEST_CASE("Every Sixteen Steps parameter changes the sound", "[engine][sixteensteps]")
{
    // docs/ADDING_AN_ENGINE.md section 9: each parameter in turn moved to the far end of its range
    // from its default, in a patch where every one should be heard.
    int checked = 0;

    for (const auto& spec : relic::sixteensteps::params())
    {
        const auto free = needsFreeClock(spec);

        Rig reference;
        audiblePatch(reference, free);
        const auto base = playAudible(reference);

        Rig rig;
        audiblePatch(rig, free);
        const auto start = spec.range.toNormalised(rig.registry.plain(rig.registry.indexOf(spec.id)));
        rig.set(spec.id, spec.range.fromNormalised(start < 0.5f ? 1.0f : 0.0f));
        rig.settle();
        const auto moved = playAudible(rig);

        const auto relative = relativeDifference(moved, base);
        INFO(std::string{ spec.id } << ": relative difference " << relative);
        CHECK(relative > 1.0e-3);
        ++checked;
    }

    CHECK(checked == relic::sixteensteps::kNumParams);
}

TEST_CASE("Every Sixteen Steps parameter offered as a destination responds to modulation",
          "[engine][sixteensteps][modulation]")
{
    // ADR-026: each destination in turn gets a constant +/-50 % from Macro 1, and the note must
    // sound different from the same patch unrouted.
    int checked = 0;

    for (const auto& spec : relic::sixteensteps::params())
    {
        if (!spec.isModDestination)
            continue;

        const auto free = needsFreeClock(spec);

        Rig reference(4, true);
        audiblePatch(reference, free);
        reference.set(relic::macroId(0), 100.0f);
        reference.settle();
        const auto unrouted = playAudible(reference);

        for (const auto amount : { 50.0f, -50.0f })
        {
            const auto start = spec.range.toNormalised(spec.defaultPlain);

            if ((amount > 0.0f && start >= 1.0f) || (amount < 0.0f && start <= 0.0f))
                continue;

            Rig rig(4, true);
            audiblePatch(rig, free);
            rig.set(relic::macroId(0), 100.0f);
            rig.settle();
            rig.route(0, ModSource::Macro1, spec.id, amount);
            const auto routed = playAudible(rig);

            const auto relative = relativeDifference(routed, unrouted);
            INFO(std::string{ spec.id } << " at " << amount << " %: relative difference " << relative);
            CHECK(relative > 1.0e-3);
        }

        ++checked;
    }

    WARN(checked << " destinations checked");
    CHECK(checked > 30);
}
