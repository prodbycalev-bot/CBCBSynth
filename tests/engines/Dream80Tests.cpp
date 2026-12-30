// Dream80: the engine end to end, driven through the voice allocator as the plugin drives it.

#include "engines/Dream80/Dream80Engine.h"
#include "engines/EngineBase/EngineFactory.h"

#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/RtGuard.h"
#include "core/voice/VoiceAllocator.h"
#include "dsp/DspTestUtils.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <string_view>
#include <vector>

using Catch::Approx;
using relic::AllocatorSettings;
using relic::Dream80Engine;
using relic::EngineFactory;
using relic::EnginePrepare;
using relic::ModulationContext;
using relic::NoteOffEvent;
using relic::NoteOnEvent;
using relic::ParameterRegistry;
using relic::RtGuard;
using relic::VoiceAllocator;
using relic::VoiceModeSetting;
using relic::dream80::Param;

namespace
{

/** The engine's own rate: 48 kHz at 2x, as the plugin runs it. */
constexpr double kRate = 96000.0;
constexpr int kMaxBlock = 1024;

struct Rig
{
    explicit Rig(int voices = 8, int unison = 1, VoiceModeSetting mode = VoiceModeSetting::Poly)
    {
        registry.add(relic::globalParams());
        registry.add(relic::dream80::params());
        const auto error = registry.finalise();
        REQUIRE(error.empty());

        // Deterministic and in tune unless a test asks otherwise.
        set(relic::ids::kAge, 0.0f);

        engine = std::make_unique<Dream80Engine>();
        engine->prepare(EnginePrepare{ kRate, kMaxBlock, 32, 0 }, registry);

        allocator.setTarget(engine.get());
        AllocatorSettings s;
        s.mode = mode;
        s.voices = voices;
        s.unison = unison;
        s.unisonDetuneCents = 20.0f;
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
        set(relic::dream80::params()[static_cast<std::size_t>(relic::dream80::index(p))].id, plain);
    }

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
    std::unique_ptr<Dream80Engine> engine;
    VoiceAllocator allocator;
    ModulationContext context{};
};

/** A plain sine through an open filter, so the spectrum peak is the oscillator's pitch. */
void makeSine(Rig& rig)
{
    rig.set(Param::Osc1Wave, 2.0f);   // sine
    rig.set(Param::FilterType, 2.0f); // state-variable, the cleanest at full cutoff
    rig.set(Param::Cutoff, 20000.0f);
    rig.set(Param::Resonance, 0.0f);
    rig.set(Param::FilterEnvAmount, 0.0f);
    rig.set(Param::KeyTrack, 0.0f);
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

} // namespace

TEST_CASE("Dream80 registers itself and describes its parameters", "[engine][dream80]")
{
    relic::registerAllEngines();
    relic::registerAllEngines(); // idempotent
    CHECK(EngineFactory::count() == 1);

    const auto entries = EngineFactory::entries();
    REQUIRE_FALSE(entries.empty());

    const auto found =
        std::find_if(entries.begin(),
                     entries.end(),
                     [](const EngineFactory::Entry& e) { return e.describe().id == "dream80"; });
    REQUIRE(found != entries.end());

    const auto& d = found->describe();
    CHECK(d.displayName == "Dream80");
    CHECK(d.nativeVoices == 8);
    CHECK(d.params.size() == static_cast<std::size_t>(relic::dream80::kNumParams));

    for (const auto& spec : d.params)
        CHECK(spec.id.starts_with("engine.dream80."));

    CHECK(EngineFactory::create("dream80") != nullptr);
    CHECK(EngineFactory::create("no-such-engine") == nullptr);
}

TEST_CASE("Dream80 is silent with no notes", "[engine][dream80]")
{
    Rig rig;
    const auto out = rig.render(4096);
    CHECK(relic::test::peakMagnitude(out) == 0.0f);
    CHECK(rig.engine->soundingVoiceCount() == 0);
}

TEST_CASE("Dream80 plays in tune, and its range and fine controls move the pitch", "[engine][dream80]")
{
    Rig rig;
    makeSine(rig);

    rig.noteOn(1, 69);
    const auto a4 = rig.render(1 << 17);
    const auto measured = pitchOf(a4);
    WARN("A4: " << measured << " Hz (" << cents(measured, 440.0) << " cents)");
    CHECK(std::abs(cents(measured, 440.0)) < 1.0f);

    rig.noteOff(1, 69);
    rig.set(Param::Osc1Range, 3.0f); // 4'
    rig.set(Param::Osc1Fine, 50.0f);
    rig.settle();
    rig.noteOn(2, 57);
    const auto up = pitchOf(rig.render(1 << 17));
    const auto expected = 220.0 * 2.0 * std::exp2(50.0 / 1200.0);
    WARN("A3 at 4' + 50 cents: " << up << " Hz, expected " << expected);
    CHECK(std::abs(cents(up, expected)) < 1.0f);
}

TEST_CASE("Dream80 pitch bend from the note's expression", "[engine][dream80]")
{
    Rig rig;
    makeSine(rig);

    rig.noteOn(1, 69);
    relic::NoteExpression bend;
    bend.bendSemitones = 2.0f;
    rig.allocator.noteExpression(1, bend);

    const auto measured = pitchOf(rig.render(1 << 17));
    CHECK(std::abs(cents(measured, 440.0 * std::exp2(2.0 / 12.0))) < 1.0f);
}

TEST_CASE("Dream80 releases to silence and frees its voices", "[engine][dream80]")
{
    Rig rig;
    rig.set(Param::AmpRelease, 0.1f);
    rig.settle();

    rig.noteOn(1, 60);
    rig.noteOn(2, 64);
    const auto held = rig.render(static_cast<int>(kRate * 0.3));
    CHECK(relic::test::rms(held) > 0.01f);
    CHECK(rig.engine->soundingVoiceCount() == 2);

    rig.noteOff(1, 60);
    rig.noteOff(2, 64);
    (void)rig.render(static_cast<int>(kRate * 0.5));
    CHECK(rig.engine->soundingVoiceCount() == 0);

    const auto after = rig.render(4096);
    CHECK(relic::test::peakMagnitude(after) == 0.0f);
}

TEST_CASE("Dream80 kill fades out in a few milliseconds without a step", "[engine][dream80]")
{
    Rig rig;
    rig.set(Param::AmpRelease, 5.0f);
    rig.settle();

    rig.noteOn(1, 48);
    auto before = rig.render(static_cast<int>(kRate * 0.2));
    rig.allocator.noteKill(1);
    const auto fade = rig.render(static_cast<int>(kRate * 0.01));

    CHECK(rig.engine->soundingVoiceCount() == 0);
    const auto killSamples = static_cast<std::size_t>(Dream80Engine::kKillSeconds * kRate) + 2;
    const auto tail = std::span{ fade }.subspan(killSamples);
    CHECK(relic::test::peakMagnitude(tail) == 0.0f);

    // The fade is no steeper than the signal itself was.
    before.insert(before.end(), fade.begin(), fade.end());
    const auto step =
        relic::test::largestSampleStep(std::span{ before }.subspan(before.size() - fade.size() - 100));
    const auto ownStep =
        relic::test::largestSampleStep(std::span{ before }.first(before.size() - fade.size()));
    CHECK(step <= ownStep * 1.05f);
}

TEST_CASE("Dream80 velocity scales the level by the set amount", "[engine][dream80]")
{
    const auto levelAt = [](float velocity)
    {
        Rig rig;
        rig.set(Param::VelocityToAmp, 50.0f);
        rig.settle();
        rig.noteOn(1, 60, velocity);
        const auto out = rig.render(static_cast<int>(kRate * 0.5));
        return relic::test::rms(std::span{ out }.subspan(out.size() / 2));
    };

    const auto full = levelAt(1.0f);
    const auto half = levelAt(0.5f);
    WARN("level ratio at velocity 0.5: " << half / full);
    CHECK(half / full == Approx(0.75f).margin(0.01f));
}

TEST_CASE("Dream80 output does not depend on the block size", "[engine][dream80]")
{
    const auto run = [](int blockSize)
    {
        Rig rig;
        rig.set(relic::ids::kAge, 60.0f); // drift and tolerances on
        rig.set(Param::LfoAmount, 40.0f);
        rig.settle();
        rig.noteOn(1, 60);
        rig.noteOn(2, 67);
        return rig.render(static_cast<int>(kRate * 0.5), blockSize);
    };

    const auto a = run(1024);
    const auto b = run(37);
    const auto c = run(1);

    float worst = 0.0f;
    for (std::size_t i = 0; i < a.size(); ++i)
        worst = std::max({ worst, std::abs(a[i] - b[i]), std::abs(a[i] - c[i]) });

    WARN("largest difference between block sizes 1024, 37 and 1: " << worst);
    CHECK(worst == 0.0f);
}

TEST_CASE("Dream80 is deterministic for a unit seed, and the seed changes the unit", "[engine][dream80]")
{
    const auto run = [](float unit)
    {
        Rig rig;
        rig.set(relic::ids::kAge, 100.0f);
        rig.set(relic::ids::kUnitSeed, unit);
        rig.settle();
        rig.noteOn(1, 60);
        return rig.render(static_cast<int>(kRate * 0.3));
    };

    CHECK(run(3.0f) == run(3.0f));
    CHECK(run(3.0f) != run(4.0f));
}

TEST_CASE("Every Dream80 filter model plays, stays bounded and finite at extreme settings",
          "[engine][dream80]")
{
    for (int model = 0; model < 4; ++model)
    {
        Rig rig;
        rig.set(Param::FilterType, static_cast<float>(model));
        rig.set(Param::Osc2On, 1.0f);
        rig.set(Param::Osc3On, 1.0f);
        rig.set(Param::NoiseLevel, 100.0f);
        rig.set(Param::Resonance, 100.0f);
        rig.set(Param::Drive, 100.0f);
        rig.set(Param::HighPass, 300.0f);
        rig.set(Param::FilterEnvAmount, 100.0f);
        rig.set(Param::LfoAmount, 100.0f);
        rig.set(Param::LfoRate, 40.0f);
        rig.settle();

        for (std::uint32_t i = 0; i < 8; ++i)
            rig.noteOn(i + 1, 36 + 7 * static_cast<int>(i));

        const auto out = rig.render(static_cast<int>(kRate * 0.5));
        const auto peak = relic::test::peakMagnitude(out);
        WARN("model " << model << ": peak " << peak << ", rms " << relic::test::rms(out));
        CHECK(relic::test::allFinite(out));
        CHECK(relic::test::rms(out) > 1.0e-3f);
        CHECK(peak < 4.0f);
    }
}

TEST_CASE("Dream80 pressure opens the filter", "[engine][dream80]")
{
    const auto brightness = [](float pressure)
    {
        Rig rig;
        rig.set(Param::Cutoff, 300.0f);
        rig.set(Param::FilterEnvAmount, 0.0f);
        rig.set(Param::KeyTrack, 0.0f);
        rig.set(Param::PressureToCutoff, 100.0f);
        rig.settle();
        rig.noteOn(1, 48);
        relic::NoteExpression e;
        e.pressure = pressure;
        rig.allocator.noteExpression(1, e);
        const auto out = rig.render(1 << 16);
        const auto spectrum = relic::test::analyse(std::span{ out }.subspan(out.size() / 2), kRate, 15);

        // Energy above 2 kHz, relative to the total.
        double high = 0.0;
        double total = 0.0;
        for (int bin = 1; bin < static_cast<int>(spectrum.magnitudeDb.size()); ++bin)
        {
            const auto power = std::pow(10.0, spectrum.magnitudeDb[static_cast<std::size_t>(bin)] / 10.0);
            total += power;
            if (spectrum.hzFor(bin) > 2000.0)
                high += power;
        }
        return high / total;
    };

    const auto closed = brightness(0.0f);
    const auto open = brightness(1.0f);
    WARN("share of energy above 2 kHz: " << closed << " without pressure, " << open << " with");
    CHECK(open > closed * 10.0);
}

TEST_CASE("Dream80 unison spreads one note over several voices and both channels", "[engine][dream80]")
{
    Rig rig(8, 4);
    rig.noteOn(1, 60);
    std::vector<float> right;
    const auto left = rig.render(static_cast<int>(kRate * 0.2), 256, &right);

    CHECK(rig.engine->soundingVoiceCount() == 4);
    CHECK(left != right); // panned apart
}

TEST_CASE("Dream80 renders without allocating or locking", "[engine][dream80][rt-safety]")
{
    Rig rig(8);
    rig.set(relic::ids::kAge, 50.0f);
    rig.settle();

    std::vector<float> left(kMaxBlock);
    std::vector<float> right(kMaxBlock);
    relic::Rng rng(7);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    {
        const RtGuard::Scope scope;
        std::uint32_t id = 1;

        for (int block = 0; block < 2000; ++block)
        {
            if (rng.nextUnipolar() < 0.3f)
            {
                NoteOnEvent e;
                e.noteId = id++;
                e.note = static_cast<std::uint8_t>(36 + static_cast<int>(rng.nextUnipolar() * 48.0f));
                e.velocity = rng.nextUnipolar();
                rig.allocator.noteOn(e);
            }

            if (rng.nextUnipolar() < 0.3f && id > 1)
            {
                NoteOffEvent e;
                e.noteId = 1 + static_cast<std::uint32_t>(rng.nextUnipolar() * static_cast<float>(id - 1));
                rig.allocator.noteOff(e);
            }

            const auto n =
                1 + static_cast<std::size_t>(rng.nextUnipolar() * static_cast<float>(kMaxBlock - 1));
            rig.engine->beginBlock(rig.registry, rig.context);
            rig.engine->render(std::span{ left }.first(n), std::span{ right }.first(n));
        }
    }

    const auto violations = RtGuard::violationCount();
    RtGuard::setAbortOnViolation(previousAbort);
    CHECK(violations == 0);
}

TEST_CASE("Dream80 filter models play at comparable levels", "[engine][dream80]")
{
    // Switching the filter model must not jump the level by more than a few dB at the default
    // settings: a user comparing models would otherwise hear loudness, not character.
    float levels[4]{};

    for (int model = 0; model < 4; ++model)
    {
        for (const auto resonance : { 15.0f, 70.0f })
        {
            Rig rig;
            rig.set(Param::FilterType, static_cast<float>(model));
            rig.set(Param::Resonance, resonance);
            rig.settle();
            rig.noteOn(1, 48);
            rig.noteOn(2, 55);
            rig.noteOn(3, 60);
            const auto out = rig.render(static_cast<int>(kRate * 0.5));
            const auto level = 20.0f * std::log10(relic::test::rms(std::span{ out }.subspan(out.size() / 2)));
            WARN("model " << model << " resonance " << resonance << ": " << level << " dBFS");

            if (resonance < 20.0f)
                levels[model] = level;
        }
    }

    const auto [lo, hi] = std::minmax_element(std::begin(levels), std::end(levels));
    CHECK(*hi - *lo < 1.5f);
}

// ------------------------------------------------------------------------------------------------
// RELIC-029, stage A: high-pass resonance, the filter envelope's initial and attack levels,
// pressure to level and pitch, glissando and the ribbon.

namespace
{

/** Per-cycle pitch, in semitones relative to MIDI note 0, from upward zero crossings
    interpolated between samples. A sine through an open filter gives one value per cycle. */
std::vector<double> cyclePitches(std::span<const float> signal)
{
    std::vector<double> crossings;

    for (std::size_t i = 1; i < signal.size(); ++i)
    {
        if (signal[i - 1] < 0.0f && signal[i] >= 0.0f)
        {
            const auto fraction = signal[i - 1] / (signal[i - 1] - signal[i]);
            crossings.push_back(static_cast<double>(i - 1) + static_cast<double>(fraction));
        }
    }

    std::vector<double> pitches;

    for (std::size_t c = 1; c < crossings.size(); ++c)
    {
        const auto hz = kRate / (crossings[c] - crossings[c - 1]);
        pitches.push_back(69.0 + 12.0 * std::log2(hz / 440.0));
    }

    return pitches;
}

/** Share of energy above @p hz in @p signal. */
double shareAbove(std::span<const float> signal, double hz, int fftOrder = 13)
{
    const auto spectrum = relic::test::analyse(signal, kRate, fftOrder);
    double high = 0.0;
    double total = 0.0;

    for (int bin = 1; bin < static_cast<int>(spectrum.magnitudeDb.size()); ++bin)
    {
        const auto power = std::pow(10.0, spectrum.magnitudeDb[static_cast<std::size_t>(bin)] / 10.0);
        total += power;
        if (spectrum.hzFor(bin) > hz)
            high += power;
    }

    return high / total;
}

/** Level in dB of the strongest bin within +-3 Hz of @p hz. */
double levelNear(const relic::test::Spectrum& spectrum, double hz)
{
    double best = -400.0;

    for (int bin = 1; bin < static_cast<int>(spectrum.magnitudeDb.size()); ++bin)
    {
        if (std::abs(spectrum.hzFor(bin) - hz) <= 3.0)
            best = std::max(best, static_cast<double>(spectrum.magnitudeDb[static_cast<std::size_t>(bin)]));
    }

    return best;
}

} // namespace

TEST_CASE("Dream80 high-pass resonance peaks at the cutoff by the predicted amount", "[engine][dream80]")
{
    // A 50 Hz saw through a 1 kHz high-pass, the low-pass open. The 20th harmonic sits on the
    // cutoff, the 80th two octaves above. A 12 dB state-variable high-pass has gain Q at its
    // cutoff and w^2 / sqrt((1 - w^2)^2 + (w / Q)^2) at w = f / fc, so raising Q from 0.7071 to 8
    // lifts the cutoff harmonic by 20 log10(8 / 0.7071) = 21.07 dB and the 4 kHz one by 0.57 dB.
    const auto spectrumAt = [](float resonancePercent)
    {
        Rig rig;
        rig.set(Param::FilterType, 2.0f);
        rig.set(Param::Cutoff, 20000.0f);
        rig.set(Param::Resonance, 0.0f);
        rig.set(Param::FilterEnvAmount, 0.0f);
        rig.set(Param::KeyTrack, 0.0f);
        rig.set(Param::HighPass, 1000.0f);
        rig.set(Param::HighPassResonance, resonancePercent);
        rig.settle();
        // MIDI note for 50 Hz: 69 + 12 log2(50 / 440) = 31.35; the fine tune makes up the rest.
        const auto note = 31;
        rig.set(Param::Osc1Fine, 100.0f * static_cast<float>(12.0 * std::log2(50.0 / 440.0) + 69.0 - note));
        rig.settle();
        rig.noteOn(1, note);
        const auto out = rig.render(1 << 17);
        return relic::test::analyse(std::span{ out }.subspan(out.size() / 2), kRate, 16);
    };

    const auto flat = spectrumAt(0.0f);
    const auto peaked = spectrumAt(100.0f);
    const auto atCutoff = levelNear(peaked, 1000.0) - levelNear(flat, 1000.0);
    const auto above = levelNear(peaked, 4000.0) - levelNear(flat, 4000.0);
    WARN("high-pass resonance 0 -> 100 %: " << atCutoff << " dB at the cutoff (predicted 21.07), " << above
                                            << " dB two octaves up (predicted 0.57)");
    CHECK(atCutoff == Approx(21.07).margin(0.3));
    CHECK(above == Approx(0.57).margin(0.3));
}

TEST_CASE("Dream80 filter envelope starts at its initial level and rises to its attack level",
          "[engine][dream80]")
{
    // Envelope fully onto the cutoff (6 octaves above 100 Hz). With a 2 s attack the first 85 ms
    // show where the envelope starts (it moves less than a tenth of the way); after a 2 ms attack
    // into a 20 s decay, the next 85 ms show the attack level. 8192-sample windows: shorter ones
    // of a 110 Hz saw read the brightness unreliably.
    const auto brightness = [](float initial, float attackLevel, float attackSeconds, int from, int to)
    {
        Rig rig;
        rig.set(Param::Cutoff, 100.0f);
        rig.set(Param::Resonance, 0.0f);
        rig.set(Param::KeyTrack, 0.0f);
        rig.set(Param::FilterEnvAmount, 100.0f);
        rig.set(Param::FilterAttack, attackSeconds);
        rig.set(Param::FilterDecay, 20.0f);
        rig.set(Param::FilterSustain, 0.0f);
        rig.set(Param::FilterInitialLevel, initial);
        rig.set(Param::FilterAttackLevel, attackLevel);
        rig.settle();
        (void)rig.render(256); // as in a host: a block has run, so the envelopes hold the settings
        rig.noteOn(1, 45);
        const auto out = rig.render(to);
        return shareAbove(std::span{ out }.subspan(static_cast<std::size_t>(from)), 1500.0, 13);
    };

    // Initial level: 0 starts closed, 100 % starts open.
    const auto closedStart = brightness(0.0f, 100.0f, 2.0f, 0, 8192);
    const auto openStart = brightness(100.0f, 100.0f, 2.0f, 0, 8192);
    WARN("energy above 1.5 kHz in the first 85 ms: initial 0 %: " << closedStart
                                                                  << ", initial 100 %: " << openStart);
    CHECK(openStart > closedStart * 100.0);

    // Attack level: 100 % opens fully, 25 % only a quarter of the way (1.5 octaves above 100 Hz).
    const auto fullAttack = brightness(0.0f, 100.0f, 0.002f, 960, 960 + 8192);
    const auto quarterAttack = brightness(0.0f, 25.0f, 0.002f, 960, 960 + 8192);
    WARN("energy above 1.5 kHz from 10 to 95 ms: attack level 100 %: " << fullAttack
                                                                       << ", 25 %: " << quarterAttack);
    CHECK(fullAttack > quarterAttack * 100.0);
}

TEST_CASE("Dream80 pressure raises the level by the set amount, without a click", "[engine][dream80]")
{
    const auto levelAt = [](float amountPercent, float pressure)
    {
        Rig rig;
        makeSine(rig);
        rig.set(Param::PressureToCutoff, 0.0f);
        rig.set(Param::PressureToLevel, amountPercent);
        rig.settle();
        rig.noteOn(1, 57);
        relic::NoteExpression e;
        e.pressure = pressure;
        rig.allocator.noteExpression(1, e);
        const auto out = rig.render(1 << 16);
        return relic::test::rms(std::span{ out }.subspan(out.size() / 2));
    };

    const auto plain = levelAt(0.0f, 1.0f);
    CHECK(levelAt(100.0f, 0.0f) == Approx(plain).epsilon(1.0e-6)); // no pressure, no change
    CHECK(levelAt(100.0f, 1.0f) / plain == Approx(2.0).epsilon(1.0e-4));
    CHECK(levelAt(50.0f, 0.5f) / plain == Approx(1.25).epsilon(1.0e-4));

    // A sudden full press, mid-note: the smoothing spreads it, so the largest step in the output
    // is close to the sine's own largest step at the swelled level, not a jump.
    Rig rig;
    makeSine(rig);
    rig.set(Param::PressureToCutoff, 0.0f);
    rig.set(Param::PressureToLevel, 100.0f);
    rig.settle();
    rig.noteOn(1, 57);
    const auto before = rig.render(1 << 14);
    relic::NoteExpression e;
    e.pressure = 1.0f;
    rig.allocator.noteExpression(1, e);
    // Measured across the block boundary: the press acts at the next control tick, which here is
    // the first sample of the next block.
    auto swell = rig.render(1 << 14);
    swell.insert(swell.begin(), before.back());
    const auto peak = *std::max_element(swell.begin(), swell.end());
    const auto sineStep = static_cast<float>(2.0 * std::numbers::pi * 220.0 / kRate) * peak;
    const auto step = relic::test::largestSampleStep(swell);
    WARN("largest step at a sudden press: " << step << ", a sine's own at the peak level: " << sineStep);
    CHECK(step < 1.1f * sineStep);
}

TEST_CASE("Dream80 pressure and the ribbon move the pitch by their set ranges", "[engine][dream80]")
{
    const auto pitchWith = [](float pressureSemis, float pressure, float ribbonPercent, float ribbonRange)
    {
        Rig rig;
        makeSine(rig);
        rig.set(Param::PressureToCutoff, 0.0f);
        rig.set(Param::PressureToPitch, pressureSemis);
        rig.set(Param::Ribbon, ribbonPercent);
        rig.set(Param::RibbonRange, ribbonRange);
        rig.settle();
        rig.noteOn(1, 69);
        relic::NoteExpression e;
        e.pressure = pressure;
        rig.allocator.noteExpression(1, e);
        return pitchOf(rig.render(1 << 17));
    };

    CHECK(std::abs(cents(pitchWith(1.0f, 1.0f, 0.0f, 2.0f), 440.0 * std::exp2(1.0 / 12.0))) < 1.0f);
    CHECK(std::abs(cents(pitchWith(-2.0f, 0.5f, 0.0f, 2.0f), 440.0 * std::exp2(-1.0 / 12.0))) < 1.0f);
    CHECK(std::abs(cents(pitchWith(0.0f, 1.0f, 50.0f, 4.0f), 440.0 * std::exp2(2.0 / 12.0))) < 1.0f);
    CHECK(std::abs(cents(pitchWith(0.0f, 0.0f, -100.0f, 12.0f), 220.0)) < 1.0f);
}

TEST_CASE("Dream80 glissando glides in semitone steps", "[engine][dream80]")
{
    // A legato octave glide, 60 to 72, over 0.3 s. Continuous, the pitch passes through every
    // value; in glissando it holds each semitone.
    const auto nearSemitones = [](bool glissando)
    {
        Rig rig{ 8, 1, VoiceModeSetting::Legato };
        makeSine(rig);
        rig.set(relic::ids::kGlide, 0.3f);
        rig.set(Param::Glissando, glissando ? 1.0f : 0.0f);
        rig.settle();
        rig.noteOn(1, 60);
        (void)rig.render(9600);
        rig.noteOn(2, 72);
        const auto glide = rig.render(24000); // 0.25 s, the glide's moving part
        const auto pitches = cyclePitches(glide);

        int near = 0;
        double highest = 0.0;
        for (const auto p : pitches)
        {
            near += std::abs(p - std::round(p)) < 0.1 ? 1 : 0;
            highest = std::max(highest, p);
        }

        CHECK(highest < 72.1);
        return static_cast<double>(near) / static_cast<double>(pitches.size());
    };

    const auto continuous = nearSemitones(false);
    const auto stepped = nearSemitones(true);
    WARN("cycles within 10 cents of a semitone while gliding: continuous " << continuous << ", glissando "
                                                                           << stepped);
    CHECK(stepped > 0.9);
    CHECK(continuous < 0.5);
}
