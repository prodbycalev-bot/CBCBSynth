#pragma once

#include "OutputTap.h"
#include "core/dsp/Oversampler.h"
#include "core/params/GlobalParams.h"
#include "core/params/ParamFrame.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/ReleasePool.h"
#include "core/util/RtGuard.h"
#include "core/voice/MidiRouter.h"
#include "core/voice/VoiceAllocator.h"
#include "engines/EngineBase/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <vector>

namespace relic
{

/** The plugin: buses, parameters, state, MIDI, the active engine and the output stage.

    MIDI goes through the MidiRouter to the VoiceAllocator, which drives the active engine's
    voices; the engine renders at its oversampled rate, and the output stage applies the master
    gain. Everything deferred is marked with a TODO carrying its phase and is listed in
    docs/ROADMAP.md.
*/
class RelicProcessor final : public juce::AudioProcessor
{
public:
    RelicProcessor();
    ~RelicProcessor() override;

    // ------------------------------------------------------------------------------------- audio

    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    /** Un-hides the double-precision overload. We do not support double processing
        (supportsDoublePrecisionProcessing() is false by default), so the base implementation is
        correct; without this the float override hides it and -Woverloaded-virtual flags it. */
    using juce::AudioProcessor::processBlock;

    // ------------------------------------------------------------------------------------ editor

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    // -------------------------------------------------------------------------------- properties

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;

    /** True: Relic handles MPE zones itself (MidiRouter). Hosts that ask (AU, CLAP's MIDI-MPE
        dialect) then send per-note channels rather than folding everything onto one. */
    bool supportsMPE() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    // ------------------------------------------------------------------------------------- state

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ----------------------------------------------------------------------------- relic-specific

    [[nodiscard]] ParameterRegistry& parameters() noexcept { return registry; }

    [[nodiscard]] const ParameterRegistry& parameters() const noexcept { return registry; }

    /** The active engine's display name: the engine that prepareToPlay creates, named even before
        it has been created, so an editor opened before playback shows the right one. */
    [[nodiscard]] juce::String engineDisplayName() const;

    /** A lossy copy of the output, for the editor's scope and analyser. The editor attaches to it
        when it opens and detaches when it closes. */
    [[nodiscard]] OutputTap& outputTap() noexcept { return tap; }

private:
    void buildParameters();

    /** Declared first: HostParameter objects and ParamFrame hold pointers into it, so it must
        outlive them and therefore be destroyed last. */
    ParameterRegistry registry;

    /** The subset of parameters the output stage needs every block. Engines will add their own
        frames in Phase 4; this one covers the globals. */
    ParamFrame globalFrame;

    int masterGainSlot = -1;
    int mpeSlot = -1;
    int bendRangeSlot = -1;
    int mpeBendRangeSlot = -1;
    int voiceModeSlot = -1;
    int voicesSlot = -1;
    int unisonSlot = -1;
    int unisonDetuneSlot = -1;

    /** Reads the voice settings from the frame and hands them to the allocator. A change of
        layout (mode, voice count, unison) releases every note; see VoiceAllocator::setSettings. */
    void updateVoiceSettings() noexcept;

    /** Renders the engine into the oversampled block between two host-sample positions. */
    void renderEngine(std::span<float> left, std::span<float> right, int fromHost, int toHost) noexcept;

    MidiRouter midiRouter;
    VoiceAllocator allocator;

    /** The active engine. Built in prepareToPlay, never on the audio thread. There is one engine
        so far; switching engines (an atomic swap with the old one retired through the
        ReleasePool, ARCHITECTURE.md §8) arrives with the second. TODO(phase-8): engine switch,
        tracked as RELIC-028. */
    std::unique_ptr<Engine> engine;

    /** The engine renders at the oversampled rate into this, which brings it back down. */
    std::unique_ptr<dsp::Oversampler> oversampler;

    /** Retires objects swapped out by the audio thread. Drained from the editor's timer and on
        state load; see docs/ARCHITECTURE.md §8.
        TODO(phase-3): nothing is retired yet — the first users are the modulation plan and the
        engine swap. Tracked as RELIC-003. */
    ReleasePool releasePool{ 64 };

    OutputTap tap;

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RelicProcessor)
};

} // namespace relic
