#pragma once

#include "ParamSpec.h"

#include <span>

namespace relic
{

/** Stable ids for the engine-agnostic parameters.

    These strings are a published contract with every host that has ever saved a project with this
    plugin in it. They are append-only: never renamed, never reused, never retyped
    (CLAUDE.md §"Parameters — the rules that bite").
*/
namespace ids
{

inline constexpr std::string_view kMasterGain = "global.master";
inline constexpr std::string_view kAge = "global.age";
inline constexpr std::string_view kUnitSeed = "global.unit";
inline constexpr std::string_view kVoiceMode = "global.voiceMode";
inline constexpr std::string_view kExtendedVoices = "global.extendedVoices";
inline constexpr std::string_view kModDivisor = "global.modDivisor";

// MIDI input settings (ADR-019).
inline constexpr std::string_view kMpe = "global.mpe";
inline constexpr std::string_view kBendRange = "global.bendRange";
inline constexpr std::string_view kMpeBendRange = "global.mpeBendRange";

} // namespace ids

/** Voice allocation modes, in the order their choice indices are stored. Append only. */
enum class VoiceMode : int
{
    Poly = 0,
    Mono = 1,
    Legato = 2,
    Unison = 3
};

/** Control-rate divisors offered by `global.modDivisor`, indexed by choice. Append only. */
[[nodiscard]] int modDivisorForChoice(int choiceIndex) noexcept;

/** The global parameter table. Static storage; safe to hold spans into. */
[[nodiscard]] std::span<const ParamSpec> globalParams() noexcept;

} // namespace relic
