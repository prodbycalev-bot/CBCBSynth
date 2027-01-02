#pragma once

#include "HeldNotes.h"
#include "OutputTap.h"
#include "core/dsp/Oversampler.h"
#include "core/fx/FxRack.h"
#include "core/modulation/ModMatrix.h"
#include "core/modulation/ModPlan.h"
#include "core/modulation/ModRouting.h"
#include "core/params/GlobalParams.h"
#include "core/params/ParamFrame.h"
#include "core/params/ParameterRegistry.h"
#include "core/presets/PresetLibrary.h"
#include "core/presets/StateStore.h"
#include "core/util/ReleasePool.h"
#include "core/util/RtGuard.h"
#include "core/voice/MidiRouter.h"
#include "core/voice/VoiceAllocator.h"
#include "engines/EngineBase/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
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

    /** The selected engine's display name. The selection is the message thread's: the audio thread
        follows it at its next block, after a short fade (ADR-033). */
    [[nodiscard]] juce::String engineDisplayName() const;

    /** The selected engine's id (`dream80`). */
    [[nodiscard]] juce::String currentEngineId() const;

    /** Every registered engine's id, in EngineFactory order. */
    [[nodiscard]] juce::StringArray engineIds() const;

    /** The display name of the engine with @p id, or empty. */
    [[nodiscard]] juce::String engineDisplayName(const juce::String& id) const;

    /** Selects the engine the plugin plays. Message thread. Notes held at the switch are dropped,
        and the old engine fades out and the new one in over kEngineFadeMs. False for an unknown id. */
    bool selectEngine(const juce::String& id);

    /** Changes whenever the selected engine changes, by the editor, a preset or a state load. */
    [[nodiscard]] std::uint64_t engineVersion() const noexcept { return engineChanges; }

    /** The selected engine's patch pins, or null when it has none. Message thread. */
    [[nodiscard]] PinMatrix* enginePins() noexcept;

    /** The patch pins of the engine with @p id, selected or not, or null when it has none or the
        id is unknown. The matrix lives as long as the processor. Message thread. */
    [[nodiscard]] PinMatrix* enginePins(const juce::String& id) noexcept;

    /** The step pattern of the engine with @p id (ADR-035), or null when it has none or the id is
        unknown. Lives as long as the processor. Message thread. */
    [[nodiscard]] PinMatrix* engineSteps(const juce::String& id) noexcept;

    /** Tells the host the project changed in a way no parameter shows: the editor calls it after
        a pin edit. Message thread. */
    void notifyEngineStateEdited();

    /** Voices the active engine was sounding at the end of the last block. Published by the audio
        thread; safe to read from any thread (a voice meter, tests). */
    [[nodiscard]] int soundingVoiceCount() const noexcept
    {
        return soundingVoices.load(std::memory_order_relaxed);
    }

    /** How long the switch fades the old engine out, and then the new one in. */
    static constexpr double kEngineFadeMs = 10.0;

    /** A lossy copy of the output, for the editor's scope and analyser. The editor attaches to it
        when it opens and detaches when it closes. */
    [[nodiscard]] OutputTap& outputTap() noexcept { return tap; }

    // ---------------------------------------------------------------------------- mod matrix

    /** The mod matrix's routing (ADR-026). Message thread only, like everything below. */
    [[nodiscard]] const ModRouting& modRouting() const noexcept { return routing; }

    /** Replaces the routing, compiles it and publishes the plan to the audio thread, which picks it
        up at its next block. Allocates; never call it from the audio thread. */
    void setModRouting(const ModRouting& newRouting);

    /** The routing as last compiled, for the editor: each slot's status and the reason a slot is
        disabled. */
    [[nodiscard]] const ModPlan& modPlanStatus() const noexcept { return *statusPlan; }

    /** Changes each time the routing is replaced, by the editor or by a state load, so an open
        editor can tell that it must redraw. */
    [[nodiscard]] std::uint64_t modRoutingVersion() const noexcept { return routingVersion; }

    // ---------------------------------------------------------------------------- FX rack

    /** The effect type in an FX slot (0-based), "" for an empty one. Message thread. */
    [[nodiscard]] std::string_view fxSlotType(int slot) const noexcept;

    /** Puts a new effect of type @p effectId ("" to empty the slot) in @p slot. Built and prepared
        here, then handed to the audio thread, which fades over to it (ARCHITECTURE.md §8). An id
        that is not registered is ignored. Allocates; message thread only. */
    void setFxSlotType(int slot, std::string_view effectId);

    /** Changes whenever a slot's effect type changes, so an open editor can tell. */
    [[nodiscard]] std::uint64_t fxLayoutVersion() const noexcept { return fxVersion; }

    // ---------------------------------------------------------------------------- presets

    /** The factory bank and the user's preset folder, read on first use. Message thread. */
    [[nodiscard]] PresetLibrary& presetLibrary();

    /** The preset the current state came from, or empty metadata for none (Init, or a project
        saved before presets existed). */
    [[nodiscard]] const PresetMetadata& currentPreset() const noexcept { return presetMetadata; }

    /** The library key of the current preset, or empty when it is not in the library. */
    [[nodiscard]] const juce::String& currentPresetKey() const noexcept { return presetKey; }

    /** Changes whenever the current preset, the library or a favourite changes, so an open editor
        can tell. */
    [[nodiscard]] std::uint64_t presetVersion() const noexcept { return presetChanges; }

    /** Loads the library's preset @p key, exactly as a host state load would: parameters, routing
        and effect types together, then tells the host its parameters moved. On failure nothing
        changes and @p error says why. */
    bool loadPreset(const juce::String& key, juce::String& error);

    /** Every parameter at its default, no routing, the default effects: the Init patch. */
    void loadInitPreset();

    /** The current state as a preset document carrying @p metadata. */
    [[nodiscard]] juce::String presetDocument(const PresetMetadata& metadata) const;

    /** Saves the current state as a user preset and makes it the current one. Fails, changing
        nothing, if a user preset of that name exists and @p overwrite is false. */
    bool saveUserPreset(const PresetMetadata& metadata, bool overwrite, juce::String& error);

    /** Deletes a user preset. The current state is kept; it just no longer names a file. */
    bool removeUserPreset(const juce::String& key, juce::String& error);

    void setPresetFavourite(const juce::String& key, bool favourite);

    /** Where user presets live, per platform (see the .cpp). */
    [[nodiscard]] static juce::File defaultUserPresetFolder();

    /** Replaces the user folder, for tests and the snapshot tool. Rescans. */
    void setUserPresetFolder(const juce::File& folder);

private:
    /** Applies a parsed state: routing, effect types, the preset's name, and a snap of the
        smoothed values. Shared by setStateInformation and preset loads. */
    void applyLoadedState(const StateLoadResult& result);

    /** Tells the host every parameter that changed since @p before (normalised values). */
    void notifyHostOfChanges(const std::vector<float>& before);

    [[nodiscard]] std::vector<float> normalisedSnapshot() const;

    void buildParameters();

    /** Compiles `routing` and hands the plan to the audio thread. Message thread. */
    void publishModPlan();

    /** Takes a newly published plan, if any, and retires the one it replaces. Audio thread. */
    void adoptModPlan() noexcept;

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
    int extendedVoicesSlot = -1;
    int unisonSlot = -1;
    int unisonDetuneSlot = -1;

    /** Reads the voice settings from the frame and hands them to the allocator. A change of
        layout (mode, voice count, unison) releases every note; see VoiceAllocator::setSettings. */
    void updateVoiceSettings() noexcept;

    /** Renders the engine into the oversampled block between two host-sample positions. */
    void renderEngine(std::span<float> left, std::span<float> right, int fromHost, int toHost) noexcept;

    MidiRouter midiRouter;
    VoiceAllocator allocator;
    HeldNotes heldNotes; ///< between the router and the allocator, for engine switches

    /** Every registered engine, in EngineFactory order: built in the constructor and prepared
        together in prepareToPlay, so switching allocates nothing (ADR-033). */
    std::vector<std::unique_ptr<Engine>> engines;

    /** The engine the audio thread renders, one of `engines`. Set by prepareToPlay and then only
        by the audio thread, at a block start, once the old engine has faded to silence. */
    Engine* engine = nullptr;
    int activeEngineIndex = 0;

    /** The engine the message thread has selected; the audio thread follows it. */
    std::atomic<int> requestedEngine{ 0 };
    std::atomic<int> soundingVoices{ 0 };
    std::uint64_t engineChanges = 0;

    // The switch fade (audio thread): the engine's output gain, where it is heading, and how far it
    // moves per sample at the engine's rate.
    float engineFadeGain = 1.0f;
    float engineFadeTarget = 1.0f;
    float engineFadeStep = 1.0f;

    /** At a block start: fades out towards a newly selected engine and, once silent, swaps it in. */
    void followEngineSelection() noexcept;

    /** Applies the switch fade to the engine's output for this block. */
    void applyEngineFade(std::span<float> left, std::span<float> right) noexcept;

    /** The index in `engines` of @p id, or -1. */
    [[nodiscard]] int engineIndex(const juce::String& id) const noexcept;

    /** The engines' own state for a save: every engine's, or only the selected one's. */
    [[nodiscard]] std::vector<StateSaveOptions::EngineState> engineStatesToSave(bool selectedOnly) const;

    /** The engine renders at the oversampled rate into this, which brings it back down. */
    std::unique_ptr<dsp::Oversampler> oversampler;

    /** Retires objects swapped out by the audio thread: so far, replaced mod plans. Drained on
        each publish, on state load, in releaseResources and on destruction; see
        docs/ARCHITECTURE.md §8. The engine swap is its next user (RELIC-028). */
    ReleasePool releasePool{ 64 };

    OutputTap tap;

    // The mod matrix (ADR-026). `routing` and `statusPlan` belong to the message thread. A compiled
    // plan crosses to the audio thread through `pendingPlan`: whichever side exchanges a pointer
    // out of it owns that plan, so a plan is never freed twice nor freed while the audio thread
    // can see it. The audio thread owns `livePlan` and retires it through the ReleasePool.
    ModRouting routing;
    std::unique_ptr<ModPlan> statusPlan;
    std::uint64_t routingVersion = 0;
    std::atomic<ModPlan*> pendingPlan{ nullptr };
    std::unique_ptr<ModPlan> livePlan;
    ModMatrix modMatrix;

    // The FX rack (ARCHITECTURE.md §10). `fxTypes` is the message thread's record of each slot's
    // effect; the rack owns the effects themselves and swaps them as setFxSlotType() hands them
    // over. Effects are built for the current sample rate once prepareToPlay has run.
    FxRack fxRack;
    std::array<std::string, kNumFxSlots> fxTypes;

    /** This block's note-on positions for the effects' context (ADR-029); notes past the first
        kMaxNoteOns in one block are not seen by the effects. */
    static constexpr std::size_t kMaxNoteOns = 256;
    std::array<int, kMaxNoteOns> noteOnPositions{};
    std::uint64_t fxVersion = 0;
    bool fxPrepared = false;

    /** The rack is stereo; with a mono output it runs on the output and this copy of it. */
    std::vector<float> fxMonoRight;

    [[nodiscard]] std::unique_ptr<Effect> makeEffect(std::string_view effectId) const;
    [[nodiscard]] juce::StringArray fxStateSection() const;

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;

    std::unique_ptr<PresetLibrary> library;
    PresetMetadata presetMetadata;
    juce::String presetKey;
    std::uint64_t presetChanges = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RelicProcessor)
};

} // namespace relic
