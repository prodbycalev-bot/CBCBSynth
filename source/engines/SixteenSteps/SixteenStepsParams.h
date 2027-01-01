#pragma once

#include "core/params/ParamSpec.h"

#include <span>
#include <string_view>

namespace relic::sixteensteps
{

/** Sixteen Steps' parameters, in table order. The enum is the table index, so `params()[index(p)]`
    is its spec. Append only: ids are permanent once released (CLAUDE.md, "Parameters").

    What is patched where is not here: the pin matrix is engine state (ADR-033, Row and Column),
    and so is the sequencer's pattern (ADR-035, Lane). */
enum class Param : int
{
    Osc1Pitch,
    Osc1SawLevel,
    Osc1PulseLevel,
    Osc1Width,
    Osc1KeyTrack,
    Osc2Pitch,
    Osc2SawLevel,
    Osc2PulseLevel,
    Osc2Width,
    Osc2KeyTrack,
    Osc2Sync,
    Osc3Pitch,
    Osc3TriangleLevel,
    Osc3SineLevel,
    Osc3KeyTrack,
    NoiseLevel,
    NoiseColour,
    RingLevel,
    FilterCutoff,
    FilterResonance,
    FilterDrive,
    FilterLevel,
    FilterKeyTrack,
    AmpGain,
    AmpVelocity,
    Env1Attack,
    Env1Decay,
    Env1Sustain,
    Env1Release,
    Env2Attack,
    Env2Decay,
    Env2Sustain,
    Env2Release,
    HoldRate,
    HoldClock,
    SeqRun,
    SeqSync,
    SeqRate,
    SeqDivision,
    SeqLength,
    SeqDirection,
    SeqGateLength,
    SeqSlew,
    SeqQuantize,
    SeqGatesEnvelopes,
    SeqKeyReset,
    Count
};

inline constexpr int kNumParams = static_cast<int>(Param::Count);

[[nodiscard]] constexpr int index(Param p) noexcept
{
    return static_cast<int>(p);
}

/** `engine.sixteensteps.hold.clock` choices. */
enum class HoldClock : int
{
    Own = 0,      ///< the sample-and-hold's own clock, at HOLD RATE
    Sequencer = 1 ///< a new sample at every step of the sequencer
};

/** `engine.sixteensteps.seq.division` choices, when the sequencer follows the host's tempo. */
enum class Division : int
{
    Quarter,
    Eighth,
    EighthTriplet,
    Sixteenth,
    SixteenthTriplet,
    ThirtySecond,
    Count
};

/** Steps per beat for each Division. */
[[nodiscard]] float stepsPerBeat(Division d) noexcept;

/** `engine.sixteensteps.seq.direction` choices. */
enum class Direction : int
{
    Forward,
    Backward,
    PingPong,
    Random
};

/** The pin matrix's sources, top to bottom. Their order is saved state: append only. */
enum class Row : int
{
    Osc1Saw,
    Osc1Pulse,
    Osc2Saw,
    Osc2Pulse,
    Osc3Triangle,
    Osc3Sine,
    Noise,
    Ring,
    Filter,
    Amp,
    Env1,
    Env2,
    SeqA,
    SeqB,
    SeqC,
    SampleHold,
    Count
};

/** The pin matrix's destinations, left to right. Their order is saved state: append only. */
enum class Column : int
{
    OutLeft,
    OutRight,
    RingA,
    RingB,
    FilterInput,
    AmpInput,
    Osc1Pitch,
    Osc2Pitch,
    Osc3Pitch,
    Osc1Width,
    Osc2Width,
    FilterCutoff,
    FilterResonance,
    AmpLevel,
    HoldInput,
    Count
};

/** The sequencer pattern's lanes (ADR-035): three rows of control voltages, -1..1, and a gate row,
    where a step plays when its gate is above one half. Their order is saved state: append only. */
enum class Lane : int
{
    A,
    B,
    C,
    Gate,
    Count
};

inline constexpr int kNumRows = static_cast<int>(Row::Count);
inline constexpr int kNumColumns = static_cast<int>(Column::Count);
inline constexpr int kNumLanes = static_cast<int>(Lane::Count);
inline constexpr int kNumSteps = 16;

/** Shown on the pin matrix and the pattern. Plain words only (ADR-001). */
[[nodiscard]] std::span<const std::string_view> rowNames() noexcept;
[[nodiscard]] std::span<const std::string_view> columnNames() noexcept;
[[nodiscard]] std::span<const std::string_view> laneNames() noexcept;
[[nodiscard]] std::span<const std::string_view> stepNames() noexcept;

/** The parameter table. Static storage. */
[[nodiscard]] std::span<const ParamSpec> params() noexcept;

} // namespace relic::sixteensteps
