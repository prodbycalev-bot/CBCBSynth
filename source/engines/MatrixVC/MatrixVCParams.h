#pragma once

#include "core/params/ParamSpec.h"

#include <span>
#include <string_view>

namespace relic::matrixvc
{

/** Matrix VC's parameters, in table order. The enum is the table index, so `params()[index(p)]` is
    its spec. Append only: ids are permanent once released (CLAUDE.md, "Parameters").

    What is patched where is not here: the pin matrix is engine state (ADR-033, Row and Column). */
enum class Param : int
{
    Osc1Pitch,
    Osc1Shape,
    Osc1SineLevel,
    Osc1RampLevel,
    Osc1KeyTrack,
    Osc2Pitch,
    Osc2Shape,
    Osc2PulseLevel,
    Osc2TriangleLevel,
    Osc2KeyTrack,
    Osc3Pitch,
    Osc3Shape,
    Osc3PulseLevel,
    Osc3TriangleLevel,
    Osc3KeyTrack,
    Instability,
    NoiseLevel,
    NoiseColour,
    RingLevel,
    FilterCutoff,
    FilterResonance,
    FilterDrive,
    FilterLevel,
    FilterKeyTrack,
    EnvAttack,
    EnvOn,
    EnvDecay,
    EnvOff,
    EnvMode,
    EnvSignalLevel,
    EnvTrapezoidLevel,
    EnvVelocity,
    StickX,
    StickY,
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

/** `engine.matrixvc.env.mode` choices. */
enum class EnvMode : int
{
    Single = 0, ///< one trapezoid per note, whatever the key does (the original's)
    Repeat = 1, ///< trapezoids repeat while the key is held; the last one finishes
    Gated = 2   ///< attack, then held at the top while the key is held, then the decay
};

/** The pin matrix's sources, top to bottom. Their order is saved state: append only. */
enum class Row : int
{
    Osc1Sine,
    Osc1Ramp,
    Osc2Pulse,
    Osc2Triangle,
    Osc3Pulse,
    Osc3Triangle,
    Noise,
    Ring,
    Filter,
    EnvSignal,
    Trapezoid,
    StickX,
    StickY,
    Keyboard,
    Velocity,
    Gate,
    Count
};

/** The pin matrix's destinations, left to right. Their order is saved state: append only. */
enum class Column : int
{
    OutLeft,
    OutRight,
    EnvInput,
    RingA,
    RingB,
    FilterInput,
    Osc1Pitch,
    Osc2Pitch,
    Osc3Pitch,
    FilterCutoff,
    FilterResonance,
    Osc1Shape,
    Osc2Shape,
    Osc3Shape,
    EnvLevel,
    Decay,
    Count
};

inline constexpr int kNumRows = static_cast<int>(Row::Count);
inline constexpr int kNumColumns = static_cast<int>(Column::Count);

/** Shown on the pin matrix. Plain words only (ADR-001). */
[[nodiscard]] std::span<const std::string_view> rowNames() noexcept;
[[nodiscard]] std::span<const std::string_view> columnNames() noexcept;

/** The parameter table. Static storage. */
[[nodiscard]] std::span<const ParamSpec> params() noexcept;

} // namespace relic::matrixvc
