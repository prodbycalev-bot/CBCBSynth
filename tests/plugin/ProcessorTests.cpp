// The plugin as a host drives it: MIDI into processBlock, audio out. Links the plugin's own shared
// code, so this is the same processor the VST3, AU, CLAP and Standalone wrappers construct.

#include "plugin/RelicProcessor.h"

#include "core/params/GlobalParams.h"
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
