#pragma once

#include <cmath>

namespace relic
{

/** Denormal handling.

    `juce::ScopedNoDenormals` in processBlock sets the CPU's flush-to-zero mode, which handles most
    cases. It is not sufficient on its own:

      - FTZ is not architecturally guaranteed everywhere, and some hosts and plugin wrappers reset
        the control register between callbacks.
      - A denormal can be *stored* into a filter's state and then persist for the rest of the
        session, costing CPU on every block even after the signal has gone.

    So CLAUDE.md rule 8 requires an explicit guard in every recursive filter and feedback path, on
    top of ScopedNoDenormals. Use flushDenormal() on stored state, or add kAntiDenormalDc into a
    feedback path.
*/

/** Magnitude below which a value is treated as zero.

    1e-25 is comfortably above the largest float denormal (~1.18e-38) and far below anything
    audible: -500 dBFS. Values this small only arise in a decaying tail that has already stopped
    mattering.
*/
constexpr float kDenormalFloor = 1.0e-25f;

/** Tiny DC offset to inject into a feedback path to keep it out of the denormal range.

    Prefer flushDenormal() where state can simply be zeroed. Use this where zeroing would stall a
    self-oscillating or regenerative structure that needs non-zero energy to restart.
*/
constexpr float kAntiDenormalDc = 1.0e-20f;

/** Returns x, or 0 if |x| is below the denormal floor. */
[[nodiscard]] inline float flushDenormal (float x) noexcept
{
    return std::fabs (x) < kDenormalFloor ? 0.0f : x;
}

[[nodiscard]] inline double flushDenormal (double x) noexcept
{
    return std::fabs (x) < static_cast<double> (kDenormalFloor) ? 0.0 : x;
}

/** Flushes an array of filter state in place. */
inline void flushDenormals (float* values, int numValues) noexcept
{
    for (int i = 0; i < numValues; ++i)
        values[i] = flushDenormal (values[i]);
}

/** True if x is finite and not denormal — i.e. a value a filter can safely hold.
    Used by the fuzz suite and by debug assertions, not in release signal paths.
*/
[[nodiscard]] inline bool isHealthy (float x) noexcept
{
    // fpclassify rather than `x == 0.0f`: same meaning, no float-equality comparison, and it
    // names the subnormal case explicitly.
    const auto classification = std::fpclassify (x);
    return classification == FP_ZERO
        || (classification == FP_NORMAL && std::fabs (x) >= kDenormalFloor);
}

} // namespace relic
