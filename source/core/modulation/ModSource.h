#pragma once

#include "core/params/ParamSpec.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace relic
{

/** A modulation source (docs/ARCHITECTURE.md §5.1).

    The enum order is internal and may change: saved state and presets refer to a source by its
    string id (ModSourceInfo::id), never by this number.

    Only sources that produce a value are listed. The architecture's third envelope, second voice
    LFO, global LFOs, MSEGs, sequencer, Lorenz, sidechain and MIDI-learn sources arrive with the
    modulators that compute them (RELIC-031), rather than appearing in a picker and doing nothing.
*/
enum class ModSource : std::uint8_t
{
    None,

    // Per voice, supplied by the engine: what each means is the engine's (docs/DSP_NOTES/<Id>.md).
    Env1,
    Env2,
    Lfo1,

    // Per voice, supplied by core from the note and its expression.
    Velocity,
    KeyTrack,
    Pressure,
    Slide,
    NoteBend,
    NoteRandom,
    UnisonSpread,

    // Global.
    Macro1,
    Macro2,
    Macro3,
    Macro4,
    Macro5,
    Macro6,
    Macro7,
    Macro8,
    ModWheel,
    PitchBend,
    ChannelPressure,

    Count
};

inline constexpr int kNumModSources = static_cast<int>(ModSource::Count);
inline constexpr int kNumMacros = 8;

struct ModSourceInfo
{
    std::string_view id;   ///< stable forever: saved state and presets use it
    std::string_view name; ///< shown in the product UI
    ModScope scope = ModScope::Global;
    bool bipolar = false;        ///< natural range -1..1; otherwise 0..1
    bool engineSupplied = false; ///< the engine writes it per voice; otherwise core does
};

/** Every source, indexed by ModSource. */
[[nodiscard]] std::span<const ModSourceInfo> modSources() noexcept;

[[nodiscard]] const ModSourceInfo& modSourceInfo(ModSource source) noexcept;

/** The source with this id, or nothing. ModSource::None has the empty id. */
[[nodiscard]] std::optional<ModSource> modSourceFromId(std::string_view id) noexcept;

[[nodiscard]] constexpr ModSource macroSource(int zeroBased) noexcept
{
    return static_cast<ModSource>(static_cast<int>(ModSource::Macro1) + zeroBased);
}

/** One value per source, in the source's natural range. */
using ModSourceValues = std::array<float, kNumModSources>;

[[nodiscard]] constexpr std::size_t sourceIndex(ModSource source) noexcept
{
    return static_cast<std::size_t>(source);
}

/** The core per-voice sources for one voice: the note, its velocity and its expression.

    An engine keeps one per voice, calls start() from startVoice() and setExpression() from
    setVoiceExpression(), writes its own sources (envelopes, LFO) with set() at each control tick,
    and hands values() to ModMatrix::evaluateVoice(). Global entries are filled in by the matrix.
*/
class VoiceModSources
{
public:
    /** @param note           MIDI note number, fractional for unison detune
        @param velocity       0..1
        @param unisonPosition -1..1 across a unison stack, 0 without unison
        @param random         0..1, drawn by the engine from its seeded stream */
    void start(float note, float velocity, float unisonPosition, float random) noexcept;

    /** Per-note expression. @p bendSemitones is scaled by @p bendRangeSemitones to -1..1. */
    void setExpression(float bendSemitones, float bendRangeSemitones, float pressure, float slide) noexcept;

    void set(ModSource source, float value) noexcept { values[sourceIndex(source)] = value; }

    [[nodiscard]] const ModSourceValues& all() const noexcept { return values; }

private:
    ModSourceValues values{};
};

} // namespace relic
