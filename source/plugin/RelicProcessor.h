#pragma once

#include "OutputTap.h"
#include "core/params/GlobalParams.h"
#include "core/params/ParamFrame.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/ReleasePool.h"
#include "core/util/RtGuard.h"
#include "core/voice/MidiRouter.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <vector>

namespace relic
{

/** The plugin.

    Phase 1 scope: buses, parameters, state and the output stage. There is no engine yet, so the
    output is silence with the master gain applied to it — the output path is real, it simply has no
    source until Phase 4. Everything deferred is marked with a TODO carrying its phase and is listed
    in docs/ROADMAP.md.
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

    /** Where note events go until the voice allocator exists. It drops them, and says so: the
        router still runs, so pedal, RPN, MPE-zone and controller state are live and correct from
        the first block, and the allocator plugs in here without touching the MIDI path.
        TODO(phase-3): replace with the VoiceAllocator. Tracked as RELIC-006. */
    class UnconnectedNoteSink final : public NoteSink
    {
    public:
        void noteOn(const NoteOnEvent&) noexcept override {}

        void noteOff(const NoteOffEvent&) noexcept override {}

        void noteKill(std::uint32_t) noexcept override {}

        void noteExpression(std::uint32_t, const NoteExpression&) noexcept override {}
    };

    MidiRouter midiRouter;
    UnconnectedNoteSink noteSink;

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
