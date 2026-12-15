#include "GlobalParams.h"

#include <array>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 4> kVoiceModeChoices{ "Poly", "Mono", "Legato", "Unison" };

constexpr std::array<std::string_view, 7> kModDivisorChoices{ "1", "2", "4", "8", "16", "32", "64" };

constexpr std::array<int, 7> kModDivisorValues{ 1, 2, 4, 8, 16, 32, 64 };

/** The global set: parameters that exist independently of any engine, modulator or effect.

    The last three are the MIDI input settings (ADR-019). They live here rather than in
    source/core/voice because they are engine-agnostic globals like the rest, and because every
    registry in the code base (plugin, manifest tool, tests) is built from this one table, so a
    second table would be a second place for the build order to drift. Voice-detail parameters
    (unison spread, glide) still arrive with the allocator.
*/
const std::array<ParamSpec, 9> table{
    ParamSpec{
        .id = ids::kMasterGain,
        .name = "Master",
        // Linear in decibels, which is how the control should feel; the conversion to a gain
        // coefficient happens in the output stage.
        .range = ParamRange::linear(-60.0f, 12.0f),
        .defaultPlain = 0.0f,
        .type = ParamType::Float,
        .unit = ParamUnit::Decibels,
        // Exponential approach rather than a linear ramp: a linear ramp in dB is audibly uneven,
        // and this is the one parameter guaranteed to be moved while sound is playing.
        .smoothing = SmoothMode::SampleMultiplicative,
        .smoothingMs = 20.0f,
        .isModDestination = true,
        .modScope = ModScope::Global,
        .modRate = ModRate::Audio,
    },
    ParamSpec{
        .id = ids::kAge,
        .name = "Age",
        .range = ParamRange::linear(0.0f, 100.0f),
        // 25% rather than 0: a brand-new unit with zero component tolerance sounds synthetic, and
        // the whole point of the model is that real hardware never had zero.
        .defaultPlain = 25.0f,
        .type = ParamType::Float,
        .unit = ParamUnit::Percent,
        .smoothing = SmoothMode::Block,
        .smoothingMs = 50.0f,
        .isModDestination = true,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
    },
    ParamSpec{
        .id = ids::kUnitSeed,
        .name = "Unit",
        .range = ParamRange::integral(0, 255),
        .defaultPlain = 0.0f,
        .type = ParamType::Int,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
        // Not automatable: changing it re-derives every voice's component tolerances, so a ramp
        // across values is meaningless rather than musical. It is a patch setting, not a control.
        .automatable = false,
    },
    ParamSpec{
        .id = ids::kVoiceMode,
        .name = "Voice Mode",
        .range = ParamRange::integral(0, 3),
        .defaultPlain = static_cast<float>(VoiceMode::Poly),
        .type = ParamType::Choice,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
        .automatable = true,
        .choices = std::span<const std::string_view>{ kVoiceModeChoices },
    },
    ParamSpec{
        .id = ids::kExtendedVoices,
        .name = "Extended Voices",
        .range = ParamRange::integral(0, 1),
        .defaultPlain = 0.0f,
        .type = ParamType::Bool,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
    },
    ParamSpec{
        .id = ids::kModDivisor,
        .name = "Mod Rate",
        .range = ParamRange::integral(0, 6),
        .defaultPlain = 5.0f, // index 5 == 32 samples
        .type = ParamType::Choice,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
        .automatable = false, // changing it recompiles the modulation plan
        .choices = std::span<const std::string_view>{ kModDivisorChoices },
    },
    ParamSpec{
        .id = ids::kMpe,
        .name = "MPE",
        .range = ParamRange::integral(0, 1),
        // Off by default. With MPE on, channel 1 is the lower zone's master and channels 2–16 are
        // members with a ±48 semitone bend, so an ordinary keyboard set to channel 2 would bend
        // four octaves. The controller that wants MPE is the one that should switch it on.
        .defaultPlain = 0.0f,
        .type = ParamType::Bool,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
        // A setting, not a control: toggling it releases every note.
        .automatable = false,
    },
    ParamSpec{
        .id = ids::kBendRange,
        .name = "Bend Range",
        // Every MIDI channel's range with MPE off; the zone master's with MPE on. 48 covers every
        // keyboard convention in use (2, 12, 24 and 48).
        .range = ParamRange::integral(0, 48),
        .defaultPlain = 2.0f, // the General MIDI default, and the MPE spec's master-channel default
        .type = ParamType::Int,
        .unit = ParamUnit::Semitones,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
        .automatable = false,
    },
    ParamSpec{
        .id = ids::kMpeBendRange,
        .name = "MPE Bend Range",
        // The member-channel range. 96 is the largest any MPE controller offers.
        .range = ParamRange::integral(0, 96),
        .defaultPlain = 48.0f, // MPE spec §2.4 default
        .type = ParamType::Int,
        .unit = ParamUnit::Semitones,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .isModDestination = false,
        .modScope = ModScope::Global,
        .modRate = ModRate::Control,
        .automatable = false,
    },
};

} // namespace

int modDivisorForChoice(int choiceIndex) noexcept
{
    if (choiceIndex < 0 || choiceIndex >= static_cast<int>(kModDivisorValues.size()))
        return 32; // the default divisor, so a bad index degrades to correct behaviour

    return kModDivisorValues[static_cast<std::size_t>(choiceIndex)];
}

std::span<const ParamSpec> globalParams() noexcept
{
    return { table.data(), table.size() };
}

} // namespace relic
