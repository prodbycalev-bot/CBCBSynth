// The plugin as a host drives it: MIDI into processBlock, audio out. Links the plugin's own shared
// code, so this is the same processor the VST3, AU, CLAP and Standalone wrappers construct.

#include "plugin/HostModulationAccess.h"
#include "plugin/RelicProcessor.h"

#include "core/modulation/ModParams.h"
#include "core/params/GlobalParams.h"
#include "core/presets/StateStore.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>

using relic::RelicProcessor;
using relic::RtGuard;

namespace
{

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;

struct Host
{
    Host()
    {
        processor = std::make_unique<RelicProcessor>();
        processor->setPlayConfigDetails(0, 2, kRate, kBlock);
        processor->prepareToPlay(kRate, kBlock);
    }

    ~Host() { processor->releaseResources(); }

    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    /** Runs @p blocks blocks; @p midiAtStart goes into the first one. Returns the peak and RMS of
        every channel together, and whether every sample was finite. */
    struct Result
    {
        float peak = 0.0f;
        float rms = 0.0f;
        bool finite = true;
        float channelDifference = 0.0f;
    };

    // NOLINTNEXTLINE(readability-make-member-function-const): drives the processor it owns
    Result run(int blocks, const juce::MidiBuffer& midiAtStart = {})
    {
        Result r;
        double sum = 0.0;
        long count = 0;

        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buffer(2, kBlock);
            buffer.clear();
            juce::MidiBuffer midi;

            if (b == 0)
                midi = midiAtStart;

            processor->processBlock(buffer, midi);

            for (int i = 0; i < kBlock; ++i)
            {
                const auto l = buffer.getSample(0, i);
                const auto rr = buffer.getSample(1, i);
                r.finite = r.finite && std::isfinite(l) && std::isfinite(rr);
                r.peak = std::max({ r.peak, std::abs(l), std::abs(rr) });
                r.channelDifference = std::max(r.channelDifference, std::abs(l - rr));
                sum += static_cast<double>(l) * l + static_cast<double>(rr) * rr;
                count += 2;
            }
        }

        r.rms = static_cast<float>(std::sqrt(sum / static_cast<double>(std::max(1L, count))));
        return r;
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): drives the processor it owns
    void set(std::string_view id, float plain)
    {
        auto& registry = processor->parameters();
        const auto index = registry.indexOf(id);
        REQUIRE(index >= 0);
        registry.setPlain(index, plain);
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): drives the processor it owns
    float get(std::string_view id)
    {
        auto& registry = processor->parameters();
        const auto index = registry.indexOf(id);
        REQUIRE(index >= 0);
        return registry.plain(index);
    }

    std::unique_ptr<RelicProcessor> processor;
};

juce::MidiBuffer noteOn(int note, int position = 0)
{
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), position);
    return midi;
}

juce::MidiBuffer noteOff(int note)
{
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
    return midi;
}

} // namespace

TEST_CASE("Plugin is silent until a note arrives, then plays", "[plugin]")
{
    Host host;
    const auto quiet = host.run(40);
    CHECK(quiet.peak == 0.0f);

    const auto playing = host.run(40, noteOn(60));
    WARN("one note at the default patch: peak " << playing.peak << ", rms " << playing.rms);
    CHECK(playing.finite);
    CHECK(playing.rms > 0.01f);
    CHECK(playing.peak < 1.0f); // headroom at the default patch, one note
}

TEST_CASE("Plugin returns to silence after the release", "[plugin]")
{
    Host host;
    host.set("engine.dream80.amp.release", 0.1f);
    (void)host.run(20, noteOn(60));
    (void)host.run(40, noteOff(60)); // 0.2 s, twice the release

    const auto after = host.run(20);
    CHECK(after.peak < 1.0e-6f);
}

TEST_CASE("Plugin starts a note on its sample, not at the block start", "[plugin]")
{
    Host host;
    juce::AudioBuffer<float> buffer(2, kBlock);
    buffer.clear();
    auto midi = noteOn(60, 200);
    host.processor->processBlock(buffer, midi);

    float before = 0.0f;
    for (int i = 0; i < 190; ++i)
        before = std::max(before, std::abs(buffer.getSample(0, i)));

    float after = 0.0f;
    for (int i = 200; i < kBlock; ++i)
        after = std::max(after, std::abs(buffer.getSample(0, i)));

    // The downsampler's few samples of delay are allowed for by stopping at 190.
    CHECK(before < 1.0e-6f);
    CHECK(after > 0.0f);
}

TEST_CASE("Plugin unison spreads a note across both channels", "[plugin]")
{
    Host host;
    host.set(relic::ids::kUnison, 2.0f); // 4 voices
    const auto r = host.run(40, noteOn(60));
    CHECK(r.rms > 0.01f);
    CHECK(r.channelDifference > 1.0e-3f);
}

TEST_CASE("Plugin state round-trips engine parameters", "[plugin][state]")
{
    juce::MemoryBlock saved;

    {
        Host host;
        host.set("engine.dream80.filter.cutoff", 750.0f);
        host.set("engine.dream80.osc2.on", 1.0f);
        host.set(relic::ids::kGlide, 0.25f);
        host.processor->getStateInformation(saved);
    }

    Host restored;
    restored.processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(std::abs(restored.get("engine.dream80.filter.cutoff") - 750.0f) < 0.5f);
    CHECK(restored.get("engine.dream80.osc2.on") == 1.0f);
    CHECK(std::abs(restored.get(relic::ids::kGlide) - 0.25f) < 1.0e-3f);
}

TEST_CASE("Plugin processBlock does not allocate or lock under random MIDI and block sizes",
          "[plugin][rt-safety]")
{
    Host host;
    host.set(relic::ids::kAge, 60.0f);
    relic::Rng rng(11);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    bool finite = true;

    for (int block = 0; block < 600; ++block)
    {
        const auto n = 1 + static_cast<int>(rng.nextUnipolar() * (kBlock - 1));
        juce::AudioBuffer<float> buffer(2, n);
        buffer.clear();
        juce::MidiBuffer midi;

        for (int e = 0; e < 4; ++e)
        {
            const auto note = 36 + static_cast<int>(rng.nextUnipolar() * 48.0f);
            const auto at = static_cast<int>(rng.nextUnipolar() * static_cast<float>(n - 1));
            const auto pick = rng.nextUnipolar();

            if (pick < 0.3f)
                midi.addEvent(juce::MidiMessage::noteOn(1, note, rng.nextUnipolar()), at);
            else if (pick < 0.6f)
                midi.addEvent(juce::MidiMessage::noteOff(1, note), at);
            else if (pick < 0.7f)
                midi.addEvent(
                    juce::MidiMessage::pitchWheel(1, static_cast<int>(rng.nextUnipolar() * 16383.0f)), at);
            else if (pick < 0.8f)
                midi.addEvent(
                    juce::MidiMessage::controllerEvent(1, 1, static_cast<int>(rng.nextUnipolar() * 127.0f)),
                    at);
        }

        // processBlock marks itself as the audio thread (RtGuard::Scope); the buffers above are
        // the host's and are built outside it.
        host.processor->processBlock(buffer, midi);

        for (int i = 0; i < n; ++i)
            finite = finite && std::isfinite(buffer.getSample(0, i)) && std::isfinite(buffer.getSample(1, i));
    }

    const auto violations = RtGuard::violationCount();
    RtGuard::setAbortOnViolation(previousAbort);
    CHECK(violations == 0);
    CHECK(finite);
}

namespace
{

/** Macro 1 -> oscillator 1 level at -100 %: with the macro up, the default patch is silent. */
relic::ModRouting silencingRouting()
{
    relic::ModRouting routing;
    routing.slots[0].source = relic::ModSource::Macro1;
    routing.slots[0].destination = "engine.dream80.osc1.level";
    return routing;
}

} // namespace

TEST_CASE("Plugin mod routing reaches the sound through the published plan", "[plugin][modulation]")
{
    Host host;
    host.set(relic::modSlotAmountId(0), -100.0f);
    host.set(relic::macroId(0), 100.0f);

    // Unrouted, the macro does nothing.
    CHECK(host.run(40, noteOn(60)).rms > 0.01f);
    host.run(200, noteOff(60));

    // Routed, the same note is silent once the plan is picked up (the next block).
    host.processor->setModRouting(silencingRouting());
    CHECK(host.processor->modPlanStatus().status[0] == relic::ModSlotStatus::Active);
    host.run(1);
    CHECK(host.run(40, noteOn(60)).rms < 1.0e-5f);
}

TEST_CASE("Plugin state round-trips mod routing byte for byte", "[plugin][state][modulation]")
{
    auto routing = silencingRouting();
    routing.slots[4].source = relic::ModSource::Velocity;
    routing.slots[4].via = relic::ModSource::ModWheel;
    routing.slots[4].destination = "engine.dream80.filter.cutoff";
    routing.slots[4].curve = relic::ModCurve::SCurve;
    routing.slots[4].polarity = relic::ModPolarity::Bipolar;
    routing.slots[4].lagMs = 12.5f;
    routing.slots[4].clampMin = -0.25f;
    routing.slots[4].clampMax = 0.75f;
    routing.slots[31].source = relic::ModSource::Macro8;
    routing.slots[31].destination = "engine.notInThisBuild.cutoff"; // kept, reported as unavailable

    juce::MemoryBlock first;
    {
        Host host;
        host.processor->setModRouting(routing);
        host.processor->getStateInformation(first);
    }

    Host restored;
    restored.processor->setStateInformation(first.getData(), static_cast<int>(first.getSize()));
    CHECK(restored.processor->modRouting() == routing);
    CHECK(restored.processor->modPlanStatus().status[31] == relic::ModSlotStatus::UnknownDestination);

    juce::MemoryBlock second;
    restored.processor->getStateInformation(second);
    CHECK(first == second);
}

TEST_CASE("A state without a modulation section loads with an empty matrix", "[plugin][state][modulation]")
{
    Host host;
    host.processor->setModRouting(silencingRouting());

    // Written exactly as a build from before the matrix: parameters only.
    juce::MemoryBlock old;
    relic::StateStore::writeToBlock(relic::StateStore::save(host.processor->parameters()), old);
    CHECK_FALSE(relic::StateStore::save(host.processor->parameters()).contains("modulation"));

    host.processor->setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    CHECK(host.processor->modRouting() == relic::ModRouting{});

    // And an empty matrix writes no section, so such a state's bytes do not change.
    juce::MemoryBlock resaved;
    host.processor->getStateInformation(resaved);
    CHECK(resaved == old);
}

TEST_CASE("The editor's routing access reads and writes the processor's routing", "[plugin][modulation][gui]")
{
    Host host;
    relic::HostModulationAccess access{ *host.processor };

    const auto before = access.routingVersion();

    auto routing = relic::ModRouting{};
    routing.slots[0].source = relic::ModSource::Lfo1;
    routing.slots[0].destination = "engine.dream80.filter.cutoff";
    routing.slots[1].source = relic::ModSource::Env1;
    routing.slots[1].destination = "engine.notInThisBuild.cutoff";
    access.setRouting(routing);

    CHECK(host.processor->modRouting() == routing);
    CHECK(access.routing() == routing);
    CHECK(access.routingVersion() != before);
    CHECK(access.slotProblem(0).empty());
    CHECK_FALSE(access.slotProblem(1).empty());

    // A state load changes the version too, so an open editor redraws.
    juce::MemoryBlock state;
    host.processor->getStateInformation(state);
    const auto afterSet = access.routingVersion();
    host.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(access.routingVersion() != afterSet);

    // The destinations are exactly the registry's flagged parameters, and a slot's own amount
    // is a loop.
    std::size_t flagged = 0;
    const auto& registry = host.processor->parameters();
    for (int i = 0; i < registry.size(); ++i)
        flagged += registry.spec(i).isModDestination ? 1u : 0u;
    CHECK(access.destinations().size() == flagged);
    CHECK(access.wouldCreateCycle(routing, 0, relic::modSlotAmountId(0)));
    CHECK_FALSE(access.wouldCreateCycle(routing, 0, "engine.dream80.filter.resonance"));
}

TEST_CASE("Plugin picks up republished plans without allocating on the audio thread",
          "[plugin][modulation][rt-safety]")
{
    Host host;
    host.set(relic::macroId(0), 50.0f);
    host.run(1, noteOn(60));

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    // A new plan every few blocks, sometimes two in a row before a block runs: the superseded one
    // is freed by the message thread, the replaced one retired by the audio thread.
    for (int block = 0; block < 300; ++block)
    {
        if (block % 3 == 0)
        {
            auto routing = silencingRouting();
            routing.slots[1].source = relic::ModSource::Velocity;
            routing.slots[1].destination = "engine.dream80.filter.cutoff";
            routing.slots[1].lagMs = static_cast<float>(block % 7);
            host.processor->setModRouting(block % 2 == 0 ? routing : relic::ModRouting{});

            if (block % 9 == 0)
                host.processor->setModRouting(routing);
        }

        juce::AudioBuffer<float> buffer(2, kBlock);
        buffer.clear();
        juce::MidiBuffer midi;
        host.processor->processBlock(buffer, midi);
    }

    const auto violations = RtGuard::violationCount();
    RtGuard::setAbortOnViolation(previousAbort);
    CHECK(violations == 0);
}

// ---------------------------------------------------------------------------------------- FX rack

TEST_CASE("Plugin effects are bypassed by default and a turned-on delay leaves echoes", "[plugin][fx]")
{
    const auto tailAfterRelease = [](bool delayOn)
    {
        Host host;
        host.set("engine.dream80.amp.release", 0.1f);

        if (delayOn)
            host.set("fx.slot2.bypass", 0.0f);

        (void)host.run(20, noteOn(60));
        (void)host.run(40, noteOff(60)); // the voice has finished by the end of this
        return host.run(100);            // 0.53 s of tail
    };

    CHECK(tailAfterRelease(false).peak < 1.0e-6f);

    const auto echoes = tailAfterRelease(true);
    CHECK(echoes.finite);
    CHECK(echoes.rms > 1.0e-3f);
}

TEST_CASE("Plugin default effect layout writes no fx section", "[plugin][fx][state]")
{
    Host host;
    host.set("fx.slot1.bypass", 0.0f); // a parameter change is not a layout change
    juce::MemoryBlock block;
    host.processor->getStateInformation(block);
    const auto json = relic::StateStore::readFromBlock(block.getData(), static_cast<int>(block.getSize()));
    CHECK_FALSE(json.contains("\"fx\""));
    CHECK(json.contains("fx.slot1.bypass"));
}

TEST_CASE("Plugin effect slot types round-trip, and an unknown type empties its slot", "[plugin][fx][state]")
{
    juce::MemoryBlock first;
    {
        Host host;
        host.processor->setFxSlotType(0, "");
        host.processor->setFxSlotType(3, "plateReverb");
        host.processor->setFxSlotType(4, "noSuchEffect"); // ignored: not registered
        CHECK(host.processor->fxSlotType(4).empty());
        host.processor->getStateInformation(first);
    }

    Host restored;
    restored.processor->setStateInformation(first.getData(), static_cast<int>(first.getSize()));
    CHECK(restored.processor->fxSlotType(0).empty());
    CHECK(restored.processor->fxSlotType(1) == "tapeDelay");
    CHECK(restored.processor->fxSlotType(3) == "plateReverb");

    juce::MemoryBlock second;
    restored.processor->getStateInformation(second);
    CHECK(first == second);

    // A state from a build with an effect this one lacks: that slot comes up empty.
    relic::StateSaveOptions options;
    options.fxSlots = juce::StringArray{ "aFutureEffect", "tapeDelay", "plateReverb", "", "", "", "", "" };
    juce::MemoryBlock future;
    relic::StateStore::writeToBlock(relic::StateStore::save(restored.processor->parameters(), options),
                                    future);
    restored.processor->setStateInformation(future.getData(), static_cast<int>(future.getSize()));
    CHECK(restored.processor->fxSlotType(0).empty());
    CHECK(restored.processor->fxSlotType(1) == "tapeDelay");

    // And a state with no fx section restores the default layout.
    juce::MemoryBlock old;
    relic::StateStore::writeToBlock(relic::StateStore::save(restored.processor->parameters()), old);
    restored.processor->setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    CHECK(restored.processor->fxSlotType(0) == "bbdChorus");
    CHECK(restored.processor->fxSlotType(3).empty());
}

TEST_CASE("Plugin changes effects mid-stream without allocating or freeing on the audio thread",
          "[plugin][fx][rt-safety]")
{
    Host host;
    for (const auto* id : { "fx.slot1.bypass", "fx.slot2.bypass", "fx.slot3.bypass", "fx.slot4.bypass" })
        host.set(id, 0.0f);

    host.processor->setFxSlotType(3, "bbdChorus");
    const auto before = RtGuard::violationCount();
    auto finite = true;

    (void)host.run(1, noteOn(64));

    for (int round = 0; round < 6; ++round)
    {
        // Message thread, between blocks: swap two slots' effects, then let the fades run.
        host.processor->setFxSlotType(3, round % 2 == 0 ? "plateReverb" : "tapeDelay");
        host.processor->setFxSlotType(0, round % 3 == 0 ? "" : "bbdChorus");
        finite = finite && host.run(12).finite;
    }

    CHECK(finite);
    CHECK(RtGuard::violationCount() == before);
}

TEST_CASE("Plugin hands note-ons to the effects on their sample", "[plugin][fx]")
{
    // A ducker in slot 4, fully in: 48 dB down within 0.1 ms of each note-on, releasing over 2 s.
    Host host;
    host.processor->setFxSlotType(3, "ducker");
    host.set("fx.slot4.bypass", 0.0f);
    host.set("fx.slot4.mix", 100.0f);
    host.set("fx.slot4.p01", 100.0f); // Depth 48 dB
    host.set("fx.slot4.p02", 0.0f);   // Attack 0.1 ms
    host.set("fx.slot4.p03", 0.0f);   // Hold 0
    host.set("fx.slot4.p04", 100.0f); // Release 2 s

    // A held note, long enough for the swap to land and the first note's duck to release.
    (void)host.run(1, noteOn(60));
    (void)host.run(static_cast<int>(kRate * 3.0) / kBlock);

    juce::AudioBuffer<float> buffer(2, kBlock);
    buffer.clear();
    auto midi = noteOn(64, 128);
    host.processor->processBlock(buffer, midi);

    const auto level = [&buffer](int from, int to)
    {
        double sum = 0.0;
        for (int i = from; i < to; ++i)
            sum += static_cast<double>(buffer.getSample(0, i)) * buffer.getSample(0, i);
        return std::sqrt(sum / static_cast<double>(to - from));
    };

    const auto before = level(32, 128);
    const auto after = level(160, 256);
    INFO("before the note " << before << ", after " << after);
    REQUIRE(before > 1.0e-3);
    // 48 dB down, less what the new note's own attack adds: at least 30 dB.
    CHECK(after < before * 0.0316);
}
