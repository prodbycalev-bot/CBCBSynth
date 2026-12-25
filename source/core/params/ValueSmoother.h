#pragma once

#include "../util/Denormals.h"
#include "ParamSpec.h"

#include <cmath>

namespace relic
{

/** Smooths a parameter value so that moving a control does not produce a step in the signal.

    Four behaviours, chosen by the parameter's SmoothMode:

      - `SampleLinear` — a linear ramp that reaches the target in exactly the configured time.
        Right for anything where overshoot or an asymptote would be wrong: pan, pulse width, a
        morph position.

      - `SampleGeometric` — an equal-ratio ramp that reaches the target in exactly the configured
        time: every octave of a cutoff sweep takes the same time, up or down. Right for frequency
        and anything else heard on a ratio scale. Undefined through zero, so the registry refuses
        it on a range that reaches zero; if it meets one anyway it ramps linearly instead.

      - `SampleOnePole` — a one-pole exponential approach, fast at first and slow to settle. It
        follows continuous automation smoothly and can approach zero. It is wrong for hertz: a
        one-pole covers 6 of the 6.6 octaves from 100 Hz to 10 kHz in its first time constant
        going up, and 1.4 going down (measured in ParamTests).

      - `Block` / `None` — the value jumps, either once per block or immediately. Correct for
        switches, choices and anything not in the signal path.

    All methods are RT-safe. prepare() is not: call it from prepareToPlay.
*/
class ValueSmoother
{
public:
    /** @param sampleRate  the rate nextSample() will be called at
        @param timeMs      for SampleLinear and SampleGeometric, the ramp length; for
                           SampleOnePole, the time constant after which ~63% of the distance is
                           covered
        @param mode        from the parameter's spec
    */
    void prepare(double sampleRate, float timeMs, SmoothMode mode) noexcept
    {
        smoothMode = mode;
        rampSamples = 0;
        countdown = 0;
        increment = 0.0f;
        coefficient = 1.0f;
        ratio = 1.0;
        geometricStep = false;

        const auto samplesPerMs = sampleRate / 1000.0;

        if (mode == SmoothMode::SampleLinear || mode == SmoothMode::SampleGeometric)
        {
            rampSamples = static_cast<int>(std::lround(static_cast<double>(timeMs) * samplesPerMs));
            rampSamples = rampSamples > 0 ? rampSamples : 0;
        }
        else if (mode == SmoothMode::SampleOnePole)
        {
            const auto tauSamples = static_cast<double>(timeMs) * samplesPerMs;

            // coefficient = 1 - exp(-1/tau): the fraction of the remaining distance covered per
            // sample. tau <= 0 degrades to "jump straight there", which is the sensible limit.
            coefficient = tauSamples > 0.0 ? static_cast<float>(1.0 - std::exp(-1.0 / tauSamples)) : 1.0f;
        }

        snapTo(targetValue);
    }

    /** Sets value and target together, with no ramp. Use on preset load and on reset. */
    void snapTo(float value) noexcept
    {
        targetValue = value;
        currentValue = value;
        countdown = 0;
        increment = 0.0f;
        ratio = 1.0;
        geometricStep = false;
    }

    /** Sets the value to move towards. */
    void setTarget(float value) noexcept
    {
        if (smoothMode == SmoothMode::None || smoothMode == SmoothMode::Block)
        {
            // Block mode applies the change at the start of the next block, which is where
            // setTarget is called from, so this is the same thing.
            snapTo(value);
            return;
        }

        if (isEffectivelyEqual(value, targetValue))
            return;

        targetValue = value;

        if (smoothMode == SmoothMode::SampleLinear || smoothMode == SmoothMode::SampleGeometric)
        {
            if (rampSamples <= 0)
            {
                snapTo(value);
                return;
            }

            countdown = rampSamples;
            increment = (targetValue - currentValue) / static_cast<float>(rampSamples);

            // Equal ratios need both ends on the same side of zero. Computed in double so that
            // the per-sample ratio is exact to well below float precision over a long ramp.
            const auto from = static_cast<double>(currentValue);
            const auto to = static_cast<double>(targetValue);
            geometricStep = smoothMode == SmoothMode::SampleGeometric && from * to > 0.0;
            ratio = geometricStep ? std::pow(to / from, 1.0 / static_cast<double>(rampSamples)) : 1.0;
        }
    }

    /** Advances one sample and returns the new value. */
    float nextSample() noexcept
    {
        switch (smoothMode)
        {
        case SmoothMode::SampleLinear:
        case SmoothMode::SampleGeometric:
            if (countdown > 0)
            {
                currentValue = geometricStep ? static_cast<float>(static_cast<double>(currentValue) * ratio)
                                             : currentValue + increment;
                --countdown;

                if (countdown == 0)
                    currentValue = targetValue; // land exactly, no accumulated rounding drift
            }
            break;

        case SmoothMode::SampleOnePole:
        {
            const auto previous = currentValue;
            currentValue += (targetValue - currentValue) * coefficient;

            // Two reasons to snap rather than approach forever:
            //
            //  - the remaining distance is inaudible, so continuing is wasted work and leaves
            //    isSmoothing() true, which callers use to decide whether to run the per-sample
            //    path at all;
            //  - in float, the step itself eventually becomes smaller than one ULP of the
            //    current value and the addition stops changing anything. With a 20 ms time
            //    constant at 48 kHz that stall happens around 3e-5 from the target, well short
            //    of any sensible tolerance, so without this check the smoother never arrives.
            if (isEffectivelyEqual(currentValue, targetValue) || !hasMoved(previous, currentValue))
                currentValue = targetValue;

            break;
        }

        case SmoothMode::Block:
        case SmoothMode::None: currentValue = targetValue; break;
        }

        return currentValue;
    }

    /** Advances @p numSamples without returning intermediate values.

        Used when a block is known not to need the per-sample values — a voice that is silent, or a
        destination nothing is reading this block.
    */
    void skip(int numSamples) noexcept
    {
        if (numSamples <= 0)
            return;

        switch (smoothMode)
        {
        case SmoothMode::SampleLinear:
        case SmoothMode::SampleGeometric:
            if (countdown > 0)
            {
                if (numSamples >= countdown)
                {
                    currentValue = targetValue;
                    countdown = 0;
                }
                else
                {
                    currentValue = geometricStep ? static_cast<float>(static_cast<double>(currentValue) *
                                                                      std::pow(ratio, numSamples))
                                                 : currentValue + increment * static_cast<float>(numSamples);
                    countdown -= numSamples;
                }
            }
            break;

        case SmoothMode::SampleOnePole:
        {
            // (1 - coeff)^n in one step instead of n multiplies.
            const auto previous = currentValue;
            const auto remaining = std::pow(1.0f - coefficient, static_cast<float>(numSamples));
            currentValue = targetValue + (currentValue - targetValue) * remaining;

            if (isEffectivelyEqual(currentValue, targetValue) || !hasMoved(previous, currentValue))
                currentValue = targetValue;

            break;
        }

        case SmoothMode::Block:
        case SmoothMode::None: currentValue = targetValue; break;
        }
    }

    [[nodiscard]] float current() const noexcept { return currentValue; }

    [[nodiscard]] float target() const noexcept { return targetValue; }

    [[nodiscard]] bool isSmoothing() const noexcept
    {
        if (smoothMode == SmoothMode::SampleLinear || smoothMode == SmoothMode::SampleGeometric)
            return countdown > 0;

        if (smoothMode == SmoothMode::SampleOnePole)
            return !isEffectivelyEqual(currentValue, targetValue);

        return false;
    }

    [[nodiscard]] SmoothMode mode() const noexcept { return smoothMode; }

private:
    /** Close enough that no further ramping is audible.

        Relative, so it behaves the same for a cutoff in hertz as for a normalised amount, with an
        absolute floor for values near zero.
    */
    [[nodiscard]] static bool isEffectivelyEqual(float a, float b) noexcept
    {
        constexpr float kAbsoluteTolerance = 1.0e-7f;
        constexpr float kRelativeTolerance = 1.0e-6f;

        const auto difference = std::fabs(a - b);
        const auto magnitude = std::fmax(std::fabs(a), std::fabs(b));

        return difference <= std::fmax(kAbsoluteTolerance, magnitude * kRelativeTolerance);
    }

    /** True if a step actually changed the value. Written without `==` so that -Wfloat-equal stays
        on for this file: the comparison is intentional here, not an accident.
    */
    [[nodiscard]] static bool hasMoved(float before, float after) noexcept
    {
        return std::fabs(after - before) > 0.0f;
    }

    float currentValue = 0.0f;
    float targetValue = 0.0f;
    float increment = 0.0f;
    float coefficient = 1.0f;
    double ratio = 1.0; ///< per-sample factor of a geometric ramp
    bool geometricStep = false;
    int rampSamples = 0;
    int countdown = 0;
    SmoothMode smoothMode = SmoothMode::Block;
};

} // namespace relic
