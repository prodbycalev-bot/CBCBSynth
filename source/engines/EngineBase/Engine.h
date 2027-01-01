#pragma once

#include "PinMatrix.h"

#include "core/modulation/ModMatrix.h"
#include "core/params/ParamSpec.h"
#include "core/params/ParameterRegistry.h"
#include "core/voice/VoiceAllocator.h"

#include <juce_core/juce_core.h>

#include <cstdint>
#include <span>
#include <string_view>

namespace relic
{

/** Static description of an engine (docs/ARCHITECTURE.md §3). */
struct EngineDescriptor
{
    /** Stable forever: it appears in every parameter id (`engine.<id>.*`) and in saved state. */
    std::string_view id;

    /** Shown in the product UI. A codename only (ADR-001). */
    std::string_view displayName;

    /** Internal tooling and docs only; never rendered (ADR-001). */
    std::string_view inspiredBy;

    int nativeVoices = 8;
    int maxVoices = 32;

    /** Version of the engine's own saved state (getState()); start at 1 (ADR-033). */
    int stateVersion = 1;

    /** `engine.<id>.*` parameters. Static storage. */
    std::span<const ParamSpec> params;

    /** Oversampling the engine runs at by default, as a power of two (1 = 2x). */
    int defaultOversamplingLog2 = 1;

    /** Samples, at the engine's own rate, between the engine's control ticks: how often it calls
        ModMatrix::tick(). The processor prepares the matrix with it. */
    int controlInterval = 8;
};

/** What prepare() needs. The sample rate is the engine's own, oversampled, rate. */
struct EnginePrepare
{
    double sampleRate = 48000.0;
    int maxBlockSize = 512; ///< at the engine's own rate
    int maxVoices = 32;
    std::uint32_t unitSeed = 0;
};

/** Per-block context from the host, the MIDI layer and the mod matrix (docs/ARCHITECTURE.md §3,
    §5; ADR-026).

    The engine drives the matrix at its own control rate: at each control tick it calls
    `matrix->tick()`, then for each sounding voice writes its own sources (envelopes, LFO) into
    that voice's VoiceModSources and calls `matrix->evaluateVoice()`, then reads the offsets for
    the destinations it owns. `matrix` is null in a test without one, and an engine then plays its
    parameters as they are. The processor has already called `matrix->beginBlock()` and set this
    block's plan.
*/
struct ModulationContext
{
    double bpm = 120.0;
    bool hostPlaying = false;
    float modWheel = 0.0f;        ///< 0..1
    float channelPressure = 0.0f; ///< 0..1, from non-MPE channel aftertouch
    ModMatrix* matrix = nullptr;
};

/** A synthesis engine. It owns its voices and is driven by the VoiceAllocator, so it never sees
    notes, only voice slots (ARCHITECTURE.md §3).

    Threads: construction, prepare() and destruction happen off the audio thread. Everything else
    is called on the audio thread and is RT-safe.

    Differences from the interface sketched in ARCHITECTURE.md §3, which assumed the mod matrix
    existed (ADR-025): parameters are read from the registry through the engine's own ParamFrame,
    with the matrix's offsets applied by the engine (ADR-026), and render() is one call per
    sub-block rather than renderVoices() over a voice list.
*/
class Engine : public VoiceTarget
{
public:
    [[nodiscard]] virtual const EngineDescriptor& describe() const noexcept = 0;

    /** Allocates. Resolves the engine's parameters in @p registry and sizes everything for
        @p spec. Must be called again when the sample rate, block size or voice count changes. */
    virtual void prepare(const EnginePrepare& spec, ParameterRegistry& registry) = 0;

    /** Silences every voice and clears all DSP state. */
    virtual void reset() noexcept = 0;

    /** Once per host block, before any render(): reads parameter targets and the context. */
    virtual void beginBlock(const ParameterRegistry& registry, const ModulationContext& context) noexcept = 0;

    /** Renders every sounding voice, adding into @p left and @p right (same length, at the
        engine's own rate, at most the prepared block size). Called once or more per block,
        split at MIDI events so note starts are sample-accurate. */
    virtual void render(std::span<float> left, std::span<float> right) noexcept = 0;

    /** Voices currently sounding, for the editor and tests. */
    [[nodiscard]] virtual int soundingVoiceCount() const noexcept = 0;

    // ---- State beyond parameters (ADR-033, docs/ADDING_AN_ENGINE.md section 6) -----------------
    //
    // Message thread, while the audio thread may be rendering: what these touch must be safe to
    // share (atomics, as PinMatrix is). An engine with no such state keeps the defaults.

    /** The engine's own state, saved under its id with describe().stateVersion. Void: nothing. */
    [[nodiscard]] virtual juce::var getState() const { return {}; }

    /** Restores what getState() returned, written at @p version (migrating older versions). False,
        with the engine unchanged, for anything it cannot read. */
    virtual bool setState(const juce::var& state, int version)
    {
        juce::ignoreUnused(version);
        return state.isVoid();
    }

    /** Returns the engine's state to its defaults, for Init and for a state that has none. */
    virtual void resetState() {}

    /** The engine's patch pins, for the editor, or null when it patches no other way than its
        parameters. */
    [[nodiscard]] virtual PinMatrix* pinMatrix() noexcept { return nullptr; }

    /** The engine's step-sequencer pattern, for the editor and preset tools, or null when it has
        none (ADR-035). Rows are the pattern's lanes, columns its steps, each cell -1..1: the same
        shared, atomic table the pins are, so the editor writes it as it writes pins. Saved in the
        engine's own state (getState), like the pins. */
    [[nodiscard]] virtual PinMatrix* stepPattern() noexcept { return nullptr; }
};

} // namespace relic
