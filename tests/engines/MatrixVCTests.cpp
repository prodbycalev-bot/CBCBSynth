// Matrix VC: the engine end to end, driven through the voice allocator as the plugin drives it.

#include "engines/EngineBase/EngineFactory.h"
#include "engines/MatrixVC/MatrixVCEngine.h"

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
using relic::MatrixVCEngine;
using relic::ModulationContext;
using relic::NoteOffEvent;
using relic::NoteOnEvent;
using relic::ParameterRegistry;
using relic::RtGuard;
using relic::VoiceAllocator;
using relic::VoiceModeSetting;
using relic::matrixvc::Column;
using relic::matrixvc::EnvMode;
using relic::matrixvc::Param;
using relic::matrixvc::Row;

namespace
{

/** The engine's own rate: 48 kHz at 2x, as the plugin runs it. */
constexpr double kRate = 96000.0;
constexpr int kMaxBlock = 1024;

struct Rig
{
    explicit Rig(int voices = 2)
    {
        registry.add(relic::globalParams());
        registry.add(relic::matrixvc::params());
        const auto error = registry.finalise();
        REQUIRE(error.empty());

        // Deterministic and in tune unless a test asks otherwise.
        set(relic::ids::kAge, 0.0f);

        engine = std::make_unique<MatrixVCEngine>();
        engine->prepare(EnginePrepare{ kRate, kMaxBlock, 32, 0 }, registry);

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

    void set(Param p, float plain)
    {
        set(relic::matrixvc::params()[static_cast<std::size_t>(relic::matrixvc::index(p))].id, plain);
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): changes the engine it owns
    void pin(Row r, Column c, float level)
    {
        engine->pinMatrix()->setPin(static_cast<int>(r), static_cast<int>(c), level);
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): changes the engine it owns
    void clearPins() { engine->pinMatrix()->clear(); }

    /** Snaps every smoother to the current values, as a preset load does. */
    void settle() { engine->prepare(EnginePrepare{ kRate, kMaxBlock, 32, 0 }, registry); }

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
            engine->beginBlock(registry, context);
            engine->render(std::span{ left }.subspan(static_cast<std::size_t>(start), n),
                           std::span{ right }.subspan(static_cast<std::size_t>(start), n));
        }

        if (rightOut != nullptr)
            *rightOut = std::move(right);

        return left;
    }

    ParameterRegistry registry;
    std::unique_ptr<MatrixVCEngine> engine;
    VoiceAllocator allocator;
    ModulationContext context{};
};

/** Oscillator 1's sine straight into the amplifier, held open while the key is down, to both
    outputs: the plainest patch, whose spectrum peak is the oscillator's pitch. */
void sinePatch(Rig& rig)
{
    rig.clearPins();
    rig.pin(Row::Osc1Sine, Column::EnvInput, 1.0f);
    rig.pin(Row::EnvSignal, Column::OutLeft, 1.0f);
    rig.pin(Row::EnvSignal, Column::OutRight, 1.0f);
    rig.set(Param::Osc1SineLevel, 100.0f);
    rig.set(Param::EnvMode, static_cast<float>(EnvMode::Gated));
    rig.set(Param::EnvAttack, 0.002f);
    rig.settle();
}

double pitchOf(const std::vector<float>& signal)
{
    const auto tail = std::span{ signal }.subspan(signal.size() / 4);
    return relic::test::peakFrequencyHz(relic::test::analyse(tail, kRate, 16), 20.0);
}

float cents(double measured, double expected)
{
    return static_cast<float>(1200.0 * std::log2(measured / expected));
}

double hzOf(double note)
{
    return 440.0 * std::exp2((note - 69.0) / 12.0);
}

float tailRms(const std::vector<float>& signal)
{
    return relic::test::rms(std::span{ signal }.subspan(signal.size() / 2));
}

float db(float ratio)
{
    return 20.0f * std::log10(ratio);
}

} // namespace

TEST_CASE("Matrix VC registers itself and describes its parameters", "[engine][matrixvc]")
{
    relic::registerAllEngines();
    const auto created = EngineFactory::create("matrixvc");
    REQUIRE(created != nullptr);
    CHECK(created->describe().id == "matrixvc");

    const auto& d = MatrixVCEngine::descriptor();
    CHECK(d.id == "matrixvc");
    CHECK(d.displayName == "Matrix VC");
    CHECK(d.params.size() == static_cast<std::size_t>(relic::matrixvc::kNumParams));

    std::set<std::string> ids;

    for (const auto& spec : d.params)
    {
        CHECK(std::string_view{ spec.id }.starts_with("engine.matrixvc."));
        CHECK(ids.insert(std::string{ spec.id }).second);
        CHECK(spec.range.minValue <= spec.defaultPlain);
        CHECK(spec.defaultPlain <= spec.range.maxValue);
    }

    // The pin matrix's labels: one per row and column, none empty.
    CHECK(relic::matrixvc::rowNames().size() == static_cast<std::size_t>(relic::matrixvc::kNumRows));
    CHECK(relic::matrixvc::columnNames().size() == static_cast<std::size_t>(relic::matrixvc::kNumColumns));
}

TEST_CASE("Matrix VC is silent with no notes, and with no pins", "[engine][matrixvc]")
{
    Rig rig;
    CHECK(relic::test::peakMagnitude(rig.render(4096)) == 0.0f);

    rig.clearPins();
    rig.noteOn(1, 60);
    CHECK(relic::test::peakMagnitude(rig.render(8192)) == 0.0f);
}

TEST_CASE("Matrix VC default patch plays a note and releases to silence", "[engine][matrixvc]")
{
    Rig rig;
    rig.noteOn(1, 57);
    const auto held = rig.render(48000);
    const auto level = relic::test::rms(std::span{ held }.subspan(4800, 9600));
    WARN("default patch, 0.05-0.15 s, RMS " << db(level) << " dBFS");
    CHECK(level > 0.02f);
    CHECK(relic::test::peakMagnitude(held) < 1.0f);
    CHECK(relic::test::allFinite(held));

    // Single mode ignores the release; the trapezoid ends on its own after attack, on and
    // decay (0.005 + 0.3 + 0.4 s at the defaults) and the voice frees.
    rig.noteOff(1, 57);
    const auto after = rig.render(96000 * 2);
    CHECK(relic::test::peakMagnitude(std::span{ after }.subspan(after.size() / 2)) == 0.0f);
    CHECK(rig.engine->soundingVoiceCount() == 0);
}

TEST_CASE("Matrix VC oscillators play in tune, follow PITCH, and key tracking switches off",
          "[engine][matrixvc]")
{
    Rig rig;
    sinePatch(rig);

    rig.noteOn(1, 69);
    CHECK(std::abs(cents(pitchOf(rig.render(96000)), 440.0)) < 2.0f);
    rig.noteOff(1, 69);
    rig.render(9600);

    rig.set(Param::Osc1Pitch, 7.0f);
    rig.settle();
    rig.noteOn(2, 69);
    CHECK(std::abs(cents(pitchOf(rig.render(96000)), hzOf(76.0))) < 2.0f);
    rig.noteOff(2, 69);
    rig.render(9600);

    // Without key tracking PITCH alone sets it, measured from middle C, whatever the key.
    rig.set(Param::Osc1KeyTrack, 0.0f);
    rig.set(Param::Osc1Pitch, 12.0f);
    rig.settle();
    rig.noteOn(3, 40);
    CHECK(std::abs(cents(pitchOf(rig.render(96000)), hzOf(72.0))) < 2.0f);
}

TEST_CASE("Matrix VC pin level scales the signal it carries", "[engine][matrixvc]")
{
    Rig full;
    sinePatch(full);
    full.noteOn(1, 69);
    const auto a = tailRms(full.render(48000));

    Rig half;
    sinePatch(half);
    half.pin(Row::Osc1Sine, Column::EnvInput, 0.5f);
    half.noteOn(1, 69);
    const auto b = tailRms(half.render(48000));

    // Same unit seed and phases, so the ratio is the pin's alone: -6.02 dB.
    CHECK(db(b / a) == Approx(-6.0206f).margin(0.01f));

    // A negative pin inverts.
    Rig inverted;
    sinePatch(inverted);
    inverted.pin(Row::Osc1Sine, Column::EnvInput, -1.0f);
    inverted.noteOn(1, 69);
    Rig reference;
    sinePatch(reference);
    reference.noteOn(1, 69);
    const auto positive = reference.render(9600);
    const auto negative = inverted.render(9600);

    for (std::size_t i = 0; i < positive.size(); ++i)
        REQUIRE(negative[i] == -positive[i]);
}

TEST_CASE("Matrix VC ring modulator multiplies its two inputs", "[engine][matrixvc]")
{
    // A constant 0.5 (stick X) into ring B: the ring output is the sine at half level.
    Rig rig;
    sinePatch(rig);
    rig.clearPins();
    rig.pin(Row::Osc1Sine, Column::RingA, 1.0f);
    rig.pin(Row::StickX, Column::RingB, 1.0f);
    rig.pin(Row::Ring, Column::EnvInput, 1.0f);
    rig.pin(Row::EnvSignal, Column::OutLeft, 1.0f);
    rig.set(Param::StickX, 50.0f);
    rig.set(Param::RingLevel, 100.0f);
    rig.settle();
    rig.noteOn(1, 69);
    const auto ring = tailRms(rig.render(48000));

    Rig direct;
    sinePatch(direct);
    direct.noteOn(1, 69);
    const auto sine = tailRms(direct.render(48000));
    CHECK(db(ring / sine) == Approx(-6.0206f).margin(0.01f));

    // The sine times itself is (1 - cos 2x) / 2: all of it at twice the pitch, none at the pitch.
    Rig squared;
    sinePatch(squared);
    squared.clearPins();
    squared.pin(Row::Osc1Sine, Column::RingA, 1.0f);
    squared.pin(Row::Osc1Sine, Column::RingB, 1.0f);
    squared.pin(Row::Ring, Column::EnvInput, 1.0f);
    squared.pin(Row::EnvSignal, Column::OutLeft, 1.0f);
    squared.set(Param::RingLevel, 100.0f);
    squared.settle();
    squared.noteOn(1, 69);
    const auto out = squared.render(96000);
    const auto spectrum = relic::test::analyse(std::span{ out }.subspan(out.size() / 4), kRate, 16);
    const auto atDouble = spectrum.levelDbAt(880.0);
    const auto atPitch = spectrum.levelDbAt(440.0);
    WARN("sine squared: " << atDouble << " dB at 2f, " << atPitch << " dB at f");
    CHECK(atDouble - atPitch > 80.0f);
}

TEST_CASE("Matrix VC filter self-oscillates at its cutoff and tracks the keyboard", "[engine][matrixvc]")
{
    // A whisper of noise starts it; full resonance sustains it.
    const auto selfOscillation = [](int note)
    {
        Rig rig;
        rig.clearPins();
        rig.pin(Row::Noise, Column::FilterInput, 1.0f);
        rig.pin(Row::Filter, Column::EnvInput, 1.0f);
        rig.pin(Row::EnvSignal, Column::OutLeft, 1.0f);
        rig.set(Param::NoiseLevel, 0.1f);
        rig.set(Param::FilterResonance, 100.0f);
        rig.set(Param::FilterCutoff, 1000.0f);
        rig.set(Param::FilterKeyTrack, 100.0f);
        rig.set(Param::FilterDrive, 0.0f);
        rig.set(Param::EnvMode, static_cast<float>(EnvMode::Gated));
        rig.settle();
        rig.noteOn(1, note);
        return rig.render(96000 * 2);
    };

    const auto atC = selfOscillation(60);
    const auto atC5 = selfOscillation(72);
    const auto f1 = pitchOf(atC);
    const auto f2 = pitchOf(atC5);
    WARN("self-oscillation: " << f1 << " Hz at middle C (cutoff 1000 Hz), " << f2 << " Hz an octave up");

    // DiodeLadderFilter at full resonance runs 1.6 semitones flat of its cutoff (ADR-024).
    CHECK(std::abs(cents(f1, 1000.0) + 160.0f) < 25.0f);
    CHECK(std::abs(cents(f2, 2.0 * f1)) < 10.0f);
    CHECK(relic::test::peakMagnitude(atC) < 1.0f);
}

TEST_CASE("Matrix VC control voltages: stick, keyboard and oscillator into pitch", "[engine][matrixvc]")
{
    // Stick X at 25 % through a full pin: a quarter of kCvOctaves, one octave.
    Rig stick;
    sinePatch(stick);
    stick.pin(Row::StickX, Column::Osc1Pitch, 1.0f);
    stick.set(Param::StickX, 25.0f);
    stick.settle();
    stick.noteOn(1, 69);
    CHECK(std::abs(cents(pitchOf(stick.render(96000)), 880.0)) < 2.0f);

    // The keyboard source through a full pin tracks exactly, on an oscillator that does not.
    Rig keys;
    sinePatch(keys);
    keys.set(Param::Osc1KeyTrack, 0.0f);
    keys.pin(Row::Keyboard, Column::Osc1Pitch, 1.0f);
    keys.settle();
    keys.noteOn(1, 72);
    CHECK(std::abs(cents(pitchOf(keys.render(96000)), hzOf(72.0))) < 2.0f);
}

TEST_CASE("Matrix VC trapezoid modes: single ignores the key, repeat cycles, gated holds",
          "[engine][matrixvc]")
{
    const auto run = [](EnvMode mode, int heldSamples, int totalSamples)
    {
        Rig rig;
        sinePatch(rig);
        rig.set(Param::EnvMode, static_cast<float>(mode));
        rig.set(Param::EnvAttack, 0.01f);
        rig.set(Param::EnvOn, 0.1f);
        rig.set(Param::EnvDecay, 0.05f);
        rig.set(Param::EnvOff, 0.1f);
        rig.settle();
        rig.noteOn(1, 69);
        auto out = rig.render(heldSamples);
        rig.noteOff(1, 69);
        const auto rest = rig.render(totalSamples - heldSamples);
        out.insert(out.end(), rest.begin(), rest.end());
        return out;
    };

    const auto window = [](const std::vector<float>& x, double fromSeconds, double toSeconds)
    {
        const auto from = static_cast<std::size_t>(fromSeconds * kRate);
        const auto to = static_cast<std::size_t>(toSeconds * kRate);
        return relic::test::rms(std::span{ x }.subspan(from, to - from));
    };

    // Single: one trapezoid of 0.16 s while the key is held for a second. The envelope is the
    // amplifier, so with the key still down the voice is silent after it.
    const auto single = run(EnvMode::Single, 96000, 96000 + 9600);
    CHECK(window(single, 0.03, 0.1) > 0.1f);
    CHECK(window(single, 0.2, 0.9) == 0.0f);

    // Repeat: a cycle every 0.26 s (attack, on, decay, off) for as long as the key is held.
    const auto repeat = run(EnvMode::Repeat, 96000, 96000 * 2);
    CHECK(window(repeat, 0.03, 0.1) > 0.1f);
    CHECK(window(repeat, 0.18, 0.25) == 0.0f);
    CHECK(window(repeat, 0.29, 0.36) > 0.1f);
    CHECK(window(repeat, 0.55, 0.62) > 0.1f);
    CHECK(window(repeat, 1.5, 2.0) == 0.0f); // the last cycle finished after the release

    // Gated: open while the key is down, then the decay.
    const auto gated = run(EnvMode::Gated, 96000, 96000 + 48000);
    CHECK(window(gated, 0.5, 0.99) > 0.1f);
    CHECK(window(gated, 1.3, 1.5) == 0.0f);
}

TEST_CASE("Matrix VC stays bounded and finite with any patch", "[engine][matrixvc]")
{
    // Random patches, feedback loops included, at extreme settings.
    relic::Rng rng(31);

    for (int trial = 0; trial < 24; ++trial)
    {
        Rig rig;
        rig.clearPins();

        for (int k = 0; k < 24; ++k)
        {
            const auto r = static_cast<int>(rng.nextBelow(relic::matrixvc::kNumRows));
            const auto c = static_cast<int>(rng.nextBelow(relic::matrixvc::kNumColumns));
            rig.engine->pinMatrix()->setPin(r, c, rng.nextBipolar());
        }

        rig.pin(Row::Filter, Column::OutLeft, 1.0f);
        rig.pin(Row::Filter, Column::FilterInput, 1.0f); // the filter into itself
        rig.set(Param::FilterResonance, rng.nextBool(0.5f) ? 100.0f : 0.0f);
        rig.set(Param::FilterDrive, 100.0f);
        rig.set(Param::StickX, 100.0f);
        rig.set(Param::StickY, -100.0f);
        rig.set(Param::EnvMode, static_cast<float>(EnvMode::Gated));
        rig.settle();
        rig.noteOn(1, 24 + static_cast<int>(rng.nextBelow(72)));
        rig.noteOn(2, 24 + static_cast<int>(rng.nextBelow(72)));
        const auto out = rig.render(48000, 97);

        INFO("trial " << trial);
        REQUIRE(relic::test::allFinite(out));
        // Each voice's outputs meet the rails at 4, times kVoiceGain: two voices together can
        // reach 2.0 and no further, whatever the patch.
        CHECK(relic::test::peakMagnitude(out) <= 2.0f);
    }
}

TEST_CASE("Matrix VC output does not depend on the block size", "[engine][matrixvc]")
{
    const auto render = [](int blockSize)
    {
        Rig rig;
        rig.set(relic::ids::kAge, 60.0f);
        rig.pin(Row::Osc3Triangle, Column::FilterCutoff, 0.3f); // a CV read every sample
        rig.settle();
        rig.noteOn(1, 52);
        return rig.render(48000, blockSize);
    };

    const auto a = render(256);
    const auto b = render(37);

    for (std::size_t i = 0; i < a.size(); ++i)
        REQUIRE(a[i] == b[i]);
}

TEST_CASE("Matrix VC is deterministic for a unit seed, and the seed changes the unit", "[engine][matrixvc]")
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

TEST_CASE("Matrix VC saves only a patch that differs from the default, and loads it back",
          "[engine][matrixvc][state]")
{
    MatrixVCEngine engine;
    CHECK(engine.getState().isVoid());

    engine.pinMatrix()->setPin(static_cast<int>(Row::Noise), static_cast<int>(Column::RingA), -0.25f);
    const auto saved = engine.getState();
    REQUIRE_FALSE(saved.isVoid());

    MatrixVCEngine other;
    REQUIRE(other.setState(saved, 1));
    auto* a = engine.pinMatrix();
    auto* b = other.pinMatrix();

    for (int r = 0; r < a->rows(); ++r)
        for (int c = 0; c < a->columns(); ++c)
            CHECK_FALSE((a->pin(r, c) > b->pin(r, c) || a->pin(r, c) < b->pin(r, c)));

    // Malformed state is refused and changes nothing; no state is the default patch.
    CHECK_FALSE(other.setState(juce::var("not a patch"), 1));
    CHECK(other.pinMatrix()->pin(static_cast<int>(Row::Noise), static_cast<int>(Column::RingA)) ==
          Approx(-0.25f));
    REQUIRE(other.setState(juce::var{}, 1));
    CHECK(other.getState().isVoid());
}

TEST_CASE("Matrix VC renders without allocating or locking, while pins change",
          "[engine][matrixvc][rt-safety]")
{
    Rig rig(8);
    rig.set(relic::ids::kAge, 50.0f);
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

            // The editor moves a pin; the engine recompiles at the next block start.
            if (rng.nextUnipolar() < 0.2f)
                rig.engine->pinMatrix()->setPin(static_cast<int>(rng.nextBelow(relic::matrixvc::kNumRows)),
                                                static_cast<int>(rng.nextBelow(relic::matrixvc::kNumColumns)),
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

TEST_CASE("Matrix VC takes a pin moved while it plays at the next block", "[engine][matrixvc]")
{
    Rig rig;
    sinePatch(rig);
    rig.noteOn(1, 69);
    const auto before = rig.render(9600);
    CHECK(tailRms(before) > 0.05f);

    // Pull the pin into the amplifier: silent from the next block on, with the voice still held.
    rig.pin(Row::Osc1Sine, Column::EnvInput, 0.0f);
    const auto after = rig.render(9600);
    CHECK(relic::test::peakMagnitude(after) == 0.0f);

    // And back, at a quarter: -12.04 dB against the first.
    rig.pin(Row::Osc1Sine, Column::EnvInput, 0.25f);
    const auto again = rig.render(9600);
    CHECK(db(tailRms(again) / tailRms(before)) == Approx(-12.0412f).margin(0.02f));
}

namespace
{
/** A filter-heavy patch: oscillator 1's ramp through a resonant, driven diode ladder and the
    amplifier, held while the key is down. */
void filteredRampPatch(Rig& rig)
{
    rig.clearPins();
    rig.pin(Row::Osc1Ramp, Column::FilterInput, 1.0f);
    rig.pin(Row::Filter, Column::EnvInput, 1.0f);
    rig.pin(Row::EnvSignal, Column::OutLeft, 1.0f);
    rig.set(Param::FilterResonance, 70.0f);
    rig.set(Param::FilterDrive, 50.0f);
    rig.set(Param::FilterCutoff, 1500.0f);
    rig.set(Param::EnvMode, static_cast<float>(EnvMode::Gated));
    rig.settle();
}

relic::VoiceStart voiceStart(int note)
{
    relic::VoiceStart start;
    start.noteId = static_cast<std::uint32_t>(note);
    start.note = static_cast<std::uint8_t>(note);
    start.velocity = 0.8f;
    return start;
}
} // namespace

TEST_CASE("Matrix VC voices are independent across filter groups", "[engine][matrixvc]")
{
    // The filters run four voices to a SIMD call (RELIC-026). A voice must still hear only its own
    // filter: a chord on slots in two different groups and different lanes is the sum of each note
    // rendered alone on the same slot. Bit for bit where multiply-adds are not fused; to the last
    // bit or two where they are, since the engine adds each voice as one fused l * gain + sum and
    // this sum adds already-rounded renders (Apple clang, CI run 52989656614).
    constexpr std::array<int, 4> kSlots{ 0, 2, 5, 7 };
    constexpr std::array<int, 4> kNotes{ 48, 55, 60, 67 };
    constexpr int kSamples = 24000;

    Rig chord;
    filteredRampPatch(chord);
    for (std::size_t i = 0; i < kSlots.size(); ++i)
        chord.engine->startVoice(kSlots[i], voiceStart(kNotes[i]));
    const auto together = chord.render(kSamples, 97);

    std::vector<float> sum(static_cast<std::size_t>(kSamples), 0.0f);
    for (std::size_t i = 0; i < kSlots.size(); ++i)
    {
        Rig alone;
        filteredRampPatch(alone);
        alone.engine->startVoice(kSlots[i], voiceStart(kNotes[i]));
        const auto out = alone.render(kSamples, 97);
        for (std::size_t s = 0; s < sum.size(); ++s)
            sum[s] += out[s];
    }

    CHECK(relic::test::peakMagnitude(together) > 0.01f);
    // A voice given another voice's filter output differs by the signal's own size, not 1e-6.
    constexpr float kRounding = 1.0e-6f;
    auto worst = 0.0f;
    for (std::size_t s = 0; s < sum.size(); ++s)
        worst = std::max(worst, std::abs(together[s] - sum[s]));
    WARN("chord against the sum of its notes alone: worst difference " << worst);
    CHECK(worst < kRounding);
}

TEST_CASE("Matrix VC clears a voice's filter when the voice starts again", "[engine][matrixvc]")
{
    // A filter left self-oscillating when its voice ended must not carry into the voice's next
    // note: a voice at rest starts clean (startVoice), and with four voices sharing one SIMD
    // filter that means clearing that voice's lane.
    Rig rig;
    rig.clearPins();
    rig.pin(Row::Osc1Sine, Column::EnvInput, 1.0f);
    rig.pin(Row::EnvSignal, Column::FilterInput, 1.0f);
    rig.pin(Row::Filter, Column::OutLeft, 1.0f);
    rig.set(Param::FilterResonance, 100.0f);
    rig.set(Param::FilterCutoff, 1000.0f);
    rig.set(Param::EnvMode, static_cast<float>(EnvMode::Gated));
    rig.settle();

    constexpr int kSlot = 1;
    rig.engine->startVoice(kSlot, voiceStart(60));
    (void)rig.render(48000);
    rig.engine->releaseVoice(kSlot, 0.0f);

    // Its trapezoid closes and the voice ends, with the filter still ringing on its own.
    auto ended = false;
    std::vector<float> ringing;
    for (int i = 0; i < 40 && !ended; ++i)
    {
        ringing = rig.render(9600);
        ended = !rig.engine->isVoiceSounding(kSlot);
    }
    REQUIRE(ended);

    rig.engine->startVoice(kSlot, voiceStart(60));
    const auto restart = rig.render(64);

    const auto oscillating =
        relic::test::peakMagnitude(std::vector<float>(ringing.begin(), ringing.begin() + 2400));
    WARN("filter peak as the voice ended " << oscillating << ", first 64 samples of its next note "
                                           << relic::test::peakMagnitude(restart));
    CHECK(oscillating > 0.05f);
    CHECK(relic::test::peakMagnitude(restart) < 1.0e-3f);
}
