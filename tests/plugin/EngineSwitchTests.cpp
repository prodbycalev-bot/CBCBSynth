// Engine switching in the plugin (RELIC-028, ADR-033): every engine is built up front, the audio
// thread fades the old one out and swaps when silent, and the choice is saved state.

#include "plugin/HostEngineAccess.h"
#include "plugin/RelicProcessor.h"

#include "engines/EngineBase/PinMatrix.h"
#include "engines/MatrixVC/MatrixVCParams.h"

#include "core/presets/StateStore.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string_view>
#include <vector>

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

    /** Runs @p blocks blocks and returns the left channel; @p midiAtStart goes into the first. */
    // NOLINTNEXTLINE(readability-make-member-function-const): drives the processor it owns
    std::vector<float> run(int blocks, const juce::MidiBuffer& midiAtStart = {})
    {
        std::vector<float> out;
        out.reserve(static_cast<std::size_t>(blocks) * static_cast<std::size_t>(kBlock));

        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buffer(2, kBlock);
            buffer.clear();
            juce::MidiBuffer midi;

            if (b == 0)
                midi = midiAtStart;

            processor->processBlock(buffer, midi);

            for (int i = 0; i < kBlock; ++i)
                out.push_back(buffer.getSample(0, i));
        }

        return out;
    }

    std::unique_ptr<RelicProcessor> processor;
};

juce::MidiBuffer noteOn(int note)
{
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
    return midi;
}

float peakOf(std::span<const float> x)
{
    float peak = 0.0f;

    for (const auto v : x)
        peak = std::max(peak, std::abs(v));

    return peak;
}

void pinNoiseToRing(RelicProcessor& p)
{
    using relic::matrixvc::Column;
    using relic::matrixvc::Row;
    auto* pins = p.enginePins();
    REQUIRE(pins != nullptr);
    pins->setPin(static_cast<int>(Row::Noise), static_cast<int>(Column::RingA), -0.25f);
}

} // namespace

TEST_CASE("The plugin offers every registered engine and starts on Dream80", "[plugin][engine]")
{
    Host host;
    const auto ids = host.processor->engineIds();
    CHECK(ids.contains("dream80"));
    CHECK(ids.contains("matrixvc"));
    CHECK(host.processor->currentEngineId() == "dream80");
    CHECK(host.processor->engineDisplayName("matrixvc") == "Matrix VC");

    const auto before = host.processor->engineVersion();
    CHECK_FALSE(host.processor->selectEngine("noSuchEngine"));
    CHECK(host.processor->currentEngineId() == "dream80");
    CHECK(host.processor->selectEngine("matrixvc"));
    CHECK(host.processor->currentEngineId() == "matrixvc");
    CHECK(host.processor->engineVersion() > before);
}

TEST_CASE("Switching engines fades the old one out, then plays the new one", "[plugin][engine]")
{
    Host host;
    const auto playing = host.run(40, noteOn(57));
    const auto level = peakOf(std::span{ playing }.last(static_cast<std::size_t>(kBlock) * 4));
    REQUIRE(level > 0.01f);

    // Released as the switch starts, so the new engine has nothing to take over (a held note
    // would be: see the next test).
    host.processor->selectEngine("matrixvc");
    juce::MidiBuffer release;
    release.addEvent(juce::MidiMessage::noteOff(1, 57), 0);
    const auto across = host.run(8, release);

    // The fade is kEngineFadeMs (10 ms): 480 samples. After it the old engine is gone with its
    // notes and the new one has none, so what is left is the oversampler's and the effects' own
    // decay: 60 dB down within 2 ms of the fade's end.
    const auto fade = static_cast<std::size_t>(kRate * RelicProcessor::kEngineFadeMs / 1000.0);
    const auto settle = static_cast<std::size_t>(kRate * 0.002);
    const auto residual = peakOf(std::span{ across }.subspan(fade + settle));
    INFO("playing peak " << level << ", residual after the fade " << residual);
    CHECK(residual < 1.0e-3f * level);

    // Ramped, not cut: the sound carries on into the fade. From 1 to 6 ms the gain is still 0.9
    // to 0.4, and 5 ms holds a whole cycle of this note (A3). The first millisecond is left out:
    // a cut would still ring through the oversampler's filter there.
    const auto ms = static_cast<std::size_t>(kRate / 1000.0);
    CHECK(peakOf(std::span{ across }.subspan(ms, 5 * ms)) > 0.3f * level);

    // ... and the last millisecond of it is well below the playing level.
    const auto lastMs = static_cast<std::size_t>(kRate / 1000.0);
    CHECK(peakOf(std::span{ across }.subspan(fade - lastMs, lastMs)) < 0.2f * level);

    // The new engine plays.
    const auto next = host.run(40, noteOn(57));
    CHECK(peakOf(next) > 0.01f);
}

TEST_CASE("Notes held across an engine switch carry on on the new engine", "[plugin][engine]")
{
    const auto fade = static_cast<std::size_t>(kRate * RelicProcessor::kEngineFadeMs / 1000.0);

    SECTION("a chord held before the switch")
    {
        Host host;
        juce::MidiBuffer chord;
        for (const auto note : { 48, 55 })
            chord.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
        host.run(20, chord);
        REQUIRE(host.processor->soundingVoiceCount() == 2);

        host.processor->selectEngine("matrixvc");
        const auto after = host.run(20);
        CHECK(host.processor->currentEngineId() == "matrixvc");
        CHECK(host.processor->soundingVoiceCount() == 2);
        CHECK(peakOf(std::span{ after }.subspan(fade + 2 * static_cast<std::size_t>(kBlock))) > 0.01f);
    }

    SECTION("held on, not released, into an engine with more voices")
    {
        // Matrix VC has 2 voices and Dream80 8: the change of voice count must not release them.
        Host host;
        host.processor->selectEngine("matrixvc");
        host.run(4);

        juce::MidiBuffer chord;
        for (const auto note : { 48, 55 })
            chord.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
        host.run(4, chord);

        host.processor->selectEngine("dream80");
        const auto early = host.run(20);
        const auto late = host.run(100); // half a second on: a released note has gone by now
        CHECK(host.processor->currentEngineId() == "dream80");
        const auto earlyPeak = peakOf(std::span{ early }.last(static_cast<std::size_t>(kBlock) * 4));
        const auto latePeak = peakOf(std::span{ late }.last(static_cast<std::size_t>(kBlock) * 4));
        INFO("early " << earlyPeak << ", late " << latePeak);
        CHECK(earlyPeak > 0.01f);
        CHECK(latePeak > 0.5f * earlyPeak);
    }

    SECTION("a note that arrives in the same block as the switch")
    {
        Host host;
        host.run(4);
        host.processor->selectEngine("matrixvc");
        const auto after = host.run(20, noteOn(57));
        CHECK(host.processor->soundingVoiceCount() == 1);
        CHECK(peakOf(std::span{ after }.subspan(fade + 2 * static_cast<std::size_t>(kBlock))) > 0.01f);
    }

    SECTION("but not a note released before the swap")
    {
        Host host;
        host.run(4);
        host.processor->selectEngine("matrixvc");

        juce::MidiBuffer tap;
        tap.addEvent(juce::MidiMessage::noteOn(1, 57, 0.8f), 0);
        tap.addEvent(juce::MidiMessage::noteOff(1, 57), 16);
        host.run(20, tap);
        CHECK(host.processor->soundingVoiceCount() == 0);
    }
}

TEST_CASE("Switching engines on the audio thread neither allocates nor locks", "[plugin][engine][rt-safety]")
{
    Host host;
    host.run(4, noteOn(60));

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;

    for (int round = 0; round < 6; ++round)
    {
        host.processor->selectEngine(round % 2 == 0 ? "matrixvc" : "dream80");
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 48 + round, 0.8f), 3);

        for (int b = 0; b < 12; ++b)
        {
            buffer.clear();
            const RtGuard::Scope scope;
            host.processor->processBlock(buffer, midi);
        }
    }

    const auto violations = RtGuard::violationCount();
    RtGuard::setAbortOnViolation(previousAbort);
    CHECK(violations == 0);
}

TEST_CASE("The selected engine and its patch are saved with the project", "[plugin][engine][state]")
{
    juce::MemoryBlock saved;
    {
        Host host;
        host.processor->selectEngine("matrixvc");
        host.run(4);
        pinNoiseToRing(*host.processor);
        host.processor->getStateInformation(saved);
    }

    Host restored;
    restored.processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(restored.processor->currentEngineId() == "matrixvc");
    restored.run(4);

    using relic::matrixvc::Column;
    using relic::matrixvc::Row;
    const auto* pins = restored.processor->enginePins();
    REQUIRE(pins != nullptr);
    CHECK(pins->pin(static_cast<int>(Row::Noise), static_cast<int>(Column::RingA)) == -0.25f);

    // And it resaves to the same bytes.
    juce::MemoryBlock again;
    restored.processor->getStateInformation(again);
    CHECK(again == saved);

    // A Dream80 project names no engine, so its bytes are what they were before engines could be
    // switched; loading it from Matrix VC goes back to Dream80.
    Host dream;
    juce::MemoryBlock dreamState;
    dream.processor->getStateInformation(dreamState);
    const auto dreamJson =
        relic::StateStore::readFromBlock(dreamState.getData(), static_cast<int>(dreamState.getSize()));
    REQUIRE(dreamJson.isNotEmpty());
    CHECK_FALSE(dreamJson.contains("activeEngine"));
    CHECK_FALSE(dreamJson.contains("engineState"));
    CHECK(relic::StateStore::readFromBlock(saved.getData(), static_cast<int>(saved.getSize()))
              .contains("\"activeEngine\""));
    restored.processor->setStateInformation(dreamState.getData(), static_cast<int>(dreamState.getSize()));
    CHECK(restored.processor->currentEngineId() == "dream80");
}

TEST_CASE("A preset names its engine, and Init keeps the engine in use", "[plugin][engine][presets]")
{
    Host host;
    host.processor->selectEngine("matrixvc");
    host.run(4);
    pinNoiseToRing(*host.processor);

    const auto document = host.processor->presetDocument({});
    CHECK(document.contains("\"activeEngine\""));
    CHECK(document.contains("matrixvc"));

    host.processor->loadInitPreset();
    CHECK(host.processor->currentEngineId() == "matrixvc");
    host.run(4);

    // Init restores the engine's default patch.
    using relic::matrixvc::Column;
    using relic::matrixvc::Row;
    CHECK(host.processor->enginePins()->pin(static_cast<int>(Row::Noise), static_cast<int>(Column::RingA)) ==
          0.0f);
}

TEST_CASE("Each engine plays its own polyphony, and Extended Voices raises it", "[plugin][engine][voices]")
{
    const auto chord = [](Host& host, int notes)
    {
        juce::MidiBuffer midi;

        for (int n = 0; n < notes; ++n)
            midi.addEvent(juce::MidiMessage::noteOn(1, 48 + 3 * n, 0.8f), 0);

        host.run(8, midi);
        return host.processor->soundingVoiceCount();
    };

    const auto set = [](Host& host, std::string_view id, float plain)
    {
        auto& registry = host.processor->parameters();
        registry.setPlain(registry.indexOf(id), plain);
    };

    // Dream80: 8 of its own; asking for 12 gives 8 until Extended Voices is on.
    {
        Host host;
        set(host, "global.voices", 12.0f);
        CHECK(chord(host, 12) == 8);
    }
    {
        Host host;
        set(host, "global.voices", 12.0f);
        set(host, "global.extendedVoices", 1.0f);
        CHECK(chord(host, 12) == 12);
    }

    // Matrix VC: 2 of its own, at the default Voices setting of 8.
    {
        Host host;
        host.processor->selectEngine("matrixvc");
        host.run(4);
        CHECK(chord(host, 4) == 2);
    }
    {
        Host host;
        host.processor->selectEngine("matrixvc");
        set(host, "global.extendedVoices", 1.0f);
        host.run(4);
        CHECK(chord(host, 4) == 4);
    }
}

TEST_CASE("The editor reaches each engine's pins and step pattern through the host", "[plugin][engines]")
{
    // HostEngineAccess is what the editor is given (ADR-034, ADR-035): an engine offers pins and
    // a pattern only if it has them, and an edit through it is an edit to the engine itself.
    Host h;
    relic::HostEngineAccess access{ *h.processor };

    CHECK(access.pins("dream80") == nullptr);
    CHECK(access.steps("dream80") == nullptr);
    CHECK(access.pins("matrixvc") != nullptr);
    CHECK(access.steps("matrixvc") == nullptr);
    REQUIRE(access.pins("sixteensteps") != nullptr);
    CHECK(access.steps("nosuchengine") == nullptr);

    auto* steps = access.steps("sixteensteps");
    REQUIRE(steps != nullptr);
    CHECK(steps->rows() == 4);
    CHECK(steps->columns() == 16);
    CHECK(steps->rowName(0) == "Row A");
    CHECK(steps->rowName(3) == "Gate");
    CHECK(steps->columnName(0) == "1");

    auto* pattern = h.processor->engineSteps("sixteensteps");
    REQUIRE(pattern != nullptr);
    const auto before = steps->version();
    steps->setPin(0, 5, 0.25f);
    CHECK(pattern->pin(0, 5) == 0.25f);
    CHECK(steps->version() != before);
    CHECK(steps != access.pins("sixteensteps")); // two tables, not one
}
