#pragma once

#include "core/params/ParamSpec.h"

#include <span>
#include <string_view>

namespace relic::dream80
{

/** Dream80's parameters, in table order. The enum is the table index, so `params()[index(p)]`
    is its spec. Append only: ids are permanent once released (CLAUDE.md, "Parameters"). */
enum class Param : int
{
    Osc1On,
    Osc1Range,
    Osc1Wave,
    Osc1Fine,
    Osc1Level,
    Osc2On,
    Osc2Range,
    Osc2Wave,
    Osc2Fine,
    Osc2Level,
    Osc3On,
    Osc3Range,
    Osc3Wave,
    Osc3Fine,
    Osc3Level,
    PulseWidth,
    NoiseLevel,
    HighPass,
    FilterType,
    Cutoff,
    Resonance,
    Drive,
    KeyTrack,
    FilterEnvAmount,
    PressureToCutoff,
    AmpAttack,
    AmpDecay,
    AmpSustain,
    AmpRelease,
    FilterAttack,
    FilterDecay,
    FilterSustain,
    FilterRelease,
    VelocityToAmp,
    LfoWave,
    LfoRate,
    LfoAmount,
    LfoSync,
    LfoRetrigger,
    LfoPhase,
    WheelVibrato,
    // Appended after the first playable scope (RELIC-029). Every default leaves the sound as it was.
    HighPassResonance,
    FilterInitialLevel,
    FilterAttackLevel,
    PressureToLevel,
    PressureToPitch,
    Glissando,
    Ribbon,
    RibbonRange,
    // The second layer and the ring modulator (RELIC-029, ADR-032). Off by default.
    Layer2On,
    Layer2Range,
    Layer2Wave,
    Layer2Fine,
    Layer2Level,
    Layer2Brilliance,
    Layer2Resonance,
    Layer2Attack,
    Layer2Decay,
    Layer2Sustain,
    Layer2Release,
    RingDepth,
    RingSpeed,
    RingSweep,
    RingAttack,
    RingDecay,
    Count
};

inline constexpr int kNumParams = static_cast<int>(Param::Count);
inline constexpr int kNumOscillators = 3;

[[nodiscard]] constexpr int index(Param p) noexcept
{
    return static_cast<int>(p);
}

/** Per-oscillator parameters are laid out in blocks of five, oscillator by oscillator. */
[[nodiscard]] constexpr Param oscParam(int oscillator, Param firstOscParam) noexcept
{
    constexpr int kPerOscillator = 5;
    return static_cast<Param>(index(firstOscParam) + oscillator * kPerOscillator);
}

/** Filter models, in `engine.dream80.filter.type` choice order. Same order as the editor's
    selector (gui::FilterModel). */
enum class FilterModel : int
{
    Ladder24 = 0,
    Snarl12 = 1,
    Morph12 = 2,
    Ota24 = 3
};

enum class OscWave : int
{
    Saw = 0,
    Pulse = 1,
    Sine = 2
};

enum class LfoWave : int
{
    Sine = 0,
    Triangle = 1,
    Saw = 2,
    Square = 3
};

/** Octave offset of each RANGE choice (32' .. 1'), 8' being the written pitch. */
[[nodiscard]] int rangeOctaves(int choice) noexcept;

/** The parameter table. Static storage. */
[[nodiscard]] std::span<const ParamSpec> params() noexcept;

} // namespace relic::dream80
