#pragma once

#include "ModPlan.h"
#include "ModSource.h"

#include "core/params/ParamFrame.h"
#include "core/params/ParameterRegistry.h"

#include <array>
#include <vector>

namespace relic
{

/** Evaluates a ModPlan on the audio thread (docs/ARCHITECTURE.md §5.2).

    Every output is an offset in units of the destination's normalised range: +1 sweeps it from
    the bottom to the top. A destination's modulated value is its parameter's normalised value plus
    the offset, clamped to 0..1 (applyModulation()). Host parameters never move: modulation is
    non-destructive.

    Order of calls, all on the audio thread and RT-safe:
      - beginBlock() once per host block
      - tick() once per control interval, then evaluateVoice() for each sounding voice
      - offset() / globalOffset() to read the results

    Evaluation is at the caller's control rate, not per sample: for Dream80 that is every 8 samples
    at 96 kHz (12 kHz). Audio-rate evaluation for `ModRate::Audio` destinations is RELIC-032.
*/
class ModMatrix
{
public:
    /** Allocates. Resolves the slot and macro parameters in @p registry. @p controlInterval is the
        number of samples at @p sampleRate between tick() calls. */
    void prepare(ParameterRegistry& registry, double sampleRate, int maxVoices, int controlInterval);

    /** Clears every lag and offset. */
    void reset() noexcept;

    /** The plan to evaluate from the next tick; null for none. Not owned.

        The previous plan must still be alive during this call, which clears what it wrote: retire
        it (ReleasePool) only after setPlan() returns. */
    void setPlan(const ModPlan* newPlan) noexcept;

    [[nodiscard]] const ModPlan* plan() const noexcept { return current; }

    /** Reads the slot amounts, bypasses and macros, and the MIDI sources for this block. */
    void beginBlock(const ParameterRegistry& registry,
                    float modWheel,
                    float pitchBend,
                    float channelPressure) noexcept;

    /** Advances by one control interval and evaluates the global slots. */
    void tick() noexcept;

    /** Evaluates the per-voice slots for one voice, from that voice's sources. Global sources in
        @p sources are ignored: the matrix supplies its own. */
    void evaluateVoice(int voice, const ModSourceValues& sources) noexcept;

    /** A per-voice slot routed to a global destination follows the most recently started voice
        (docs/ARCHITECTURE.md §5.2). */
    void noteStarted(int voice) noexcept { lastVoice = voice; }

    /** A voice's offset for a destination: the global slots' plus its own. */
    [[nodiscard]] float offset(int voice, int registryIndex) const noexcept;

    /** A global destination's offset. */
    [[nodiscard]] float globalOffset(int registryIndex) const noexcept;

    [[nodiscard]] const ModSourceValues& globalSources() const noexcept { return global; }

    /** True when the plan writes this destination at all: callers skip the conversion otherwise. */
    [[nodiscard]] bool isModulated(int registryIndex) const noexcept;

private:
    /** One slot's output. Global sources are read from `global`, per-voice ones from @p voice. */
    [[nodiscard]] float evaluate(const CompiledModSlot& c,
                                 const ModSourceValues& voice,
                                 float amountOffset,
                                 float& lagState) const noexcept;

    void updateLagCoefficients() noexcept;

    /** Lists the smoothers the current plan reads, so a tick advances only those. */
    void updateUsedSmoothers() noexcept;

    const ModPlan* current = nullptr;

    ParamFrame frame;
    std::array<int, kNumModSlots> amountSlot{};
    std::array<int, kNumModSlots> bypassSlot{};
    std::array<int, kNumMacros> macroSlot{};

    /** Frame slots the plan reads (its slots' amounts and bypasses, the macros it uses). A tick
        advances only these: with nothing routed a tick costs nothing (ADR-026). */
    std::array<int, 2 * kNumModSlots + kNumMacros> usedSmoothers{};
    int numUsedSmoothers = 0;
    std::array<int, 2 * kNumModSlots + kNumMacros> toSnap{}; ///< newly used: snapped at the next tick
    int numToSnap = 0;
    std::array<bool, kNumMacros> macroUsed{};

    double sampleRate = 48000.0;
    int controlInterval = 8;
    int maxVoices = 0;
    int numParams = 0;
    int lastVoice = -1;

    ModSourceValues global{};
    std::array<float, kNumModSlots> lagCoefficient{};
    std::array<float, kNumModSlots> globalAmountOffset{};
    std::array<float, kNumModSlots> voiceAmountOffset{};
    std::array<float, kNumModSlots> globalLag{};

    std::vector<float> globalOffsets;    ///< [registry index]
    std::vector<float> lastVoiceOffsets; ///< [registry index], the most recent voice's global-dest share
    std::vector<float> voiceOffsets;     ///< [voice * numParams + registry index]
    std::vector<float> voiceLag;         ///< [voice * kNumModSlots + slot]
    std::vector<char> modulated;         ///< [registry index]
};

/** @p plain with @p offset (in normalised units of @p spec's range) applied and clamped. Costs a
    range conversion both ways, so call it only for a destination ModMatrix::isModulated(). */
[[nodiscard]] float applyModulation(const ParamSpec& spec, float plain, float offset) noexcept;

} // namespace relic
