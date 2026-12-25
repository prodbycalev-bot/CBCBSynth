#pragma once

#include "ParamRange.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace relic
{

enum class ParamType : std::uint8_t
{
    Float,  ///< continuous
    Int,    ///< integer steps, shown as a number
    Choice, ///< integer steps, shown as a name from `choices`
    Bool    ///< two steps, shown as Off/On
};

enum class ParamUnit : std::uint8_t
{
    None,
    Hertz,
    Semitones,
    Cents,
    Seconds,
    Milliseconds,
    Decibels,
    Percent,
    Ratio,
    Beats
};

/** Whether a modulation destination is evaluated once globally or once per voice. */
enum class ModScope : std::uint8_t
{
    Global,
    PerVoice
};

/** How often a destination needs a new modulated value.

    `Audio` destinations get a value per sample — pitch, FM index, filter cutoff, amplitude, i.e.
    anything where a stepped value is audible as a zipper or as sidebands. Everything else is
    evaluated at control rate (`global.modDivisor` samples) and interpolated, which is where most of
    the modulation CPU saving comes from.
*/
enum class ModRate : std::uint8_t
{
    Control,
    Audio
};

enum class SmoothMode : std::uint8_t
{
    None,           ///< switches and choices: a jump is correct
    Block,          ///< one value per block; fine for anything not in the signal path
    SampleLinear,   ///< per-sample linear ramp; lands exactly after smoothingMs
    SampleOnePole,  ///< per-sample one-pole approach; smoothingMs is the time constant
    SampleGeometric ///< per-sample equal-ratio ramp for frequency-like values; range must be > 0
};

/** Formats a plain value as display text. Writes at most @p capacity bytes including the
    terminator and returns the number of characters written (excluding it). Must not allocate.
*/
using FormatFn = int (*)(float plain, char* out, int capacity) noexcept;

/** Parses display text back to a plain value. Returns false if the text is not a value.
    Must not allocate.
*/
using ParseFn = bool (*)(const char* text, float& plainOut) noexcept;

/** Everything the rest of the system needs to know about one parameter.

    A literal type so that spec tables are `constexpr` arrays in the engine or module that owns
    them. The registry copies these; the string_views and the `choices` span must therefore point
    at static storage (string literals and static arrays), never at temporaries.

    `id` is the contract with the host. Once released it is never renamed, reordered, reused or
    retyped — see CLAUDE.md §"Parameters — the rules that bite".
*/
struct ParamSpec
{
    std::string_view id;
    std::string_view name;

    ParamRange range{};
    float defaultPlain = 0.0f;

    ParamType type = ParamType::Float;
    ParamUnit unit = ParamUnit::None;

    SmoothMode smoothing = SmoothMode::Block;
    float smoothingMs = 5.0f;

    bool isModDestination = false;
    ModScope modScope = ModScope::Global;
    ModRate modRate = ModRate::Control;

    /** False for parameters the host should not expose as automation lanes. */
    bool automatable = true;

    /** The product version this parameter was introduced in, as a single integer (1 for
        everything in the first release).

        VST3 requires that a plugin which adds parameters in a later version does not disturb the
        ones an older project already automated. JUCE carries this through
        `juce::ParameterID`'s version hint. It is recorded here rather than in the plugin layer
        because it is part of the same host contract as the id itself: append-only, and never
        changed for an existing parameter.
    */
    int versionHint = 1;

    /** Display names for ParamType::Choice, in step order. Empty otherwise. */
    // The {} is not redundant: without a default member initialiser, every designated-initialiser
    // ParamSpec that omits `choices` trips -Wmissing-field-initializers, which is an error in CI.
    // A default-constructed span is already empty, so clang-tidy is right about the value and
    // wrong about the consequence.
    // NOLINTNEXTLINE(readability-redundant-member-init)
    std::span<const std::string_view> choices{};

    /** Optional overrides; when null the default formatter for `unit` is used. */
    FormatFn format = nullptr;
    ParseFn parse = nullptr;

    [[nodiscard]] constexpr bool isDiscrete() const noexcept { return type != ParamType::Float; }

    /** Normalised default, which is what hosts actually ask for. */
    [[nodiscard]] float defaultNormalised() const noexcept { return range.toNormalised(defaultPlain); }
};

} // namespace relic
