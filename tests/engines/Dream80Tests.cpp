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
#include <string_view>
#include <vector>

using Catch::Approx;
using relic::AllocatorSettings;
using relic::Dream80Engine;
using relic::EngineBlockContext;
using relic::EngineFactory;
using relic::EnginePrepare;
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
    EngineBlockContext context{};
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
