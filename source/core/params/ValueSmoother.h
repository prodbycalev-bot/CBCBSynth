#pragma once

#include "../util/Denormals.h"
#include "ParamSpec.h"

#include <cmath>

namespace relic
{

/** Smooths a parameter value so that moving a control does not produce a step in the signal.

    Three behaviours, chosen by the parameter's SmoothMode:

      - `SampleLinear` — a linear ramp that reaches the target in exactly the configured time.
        Right for anything where overshoot or an asymptote would be wrong: pan, pulse width, a
        morph position.

      - `SampleMultiplicative` — a one-pole exponential approach. Right for gain and frequency,
        where equal ratios should take equal time, which is how hearing works. Note this is an
        exponential *approach*, not a geometric ramp between two values: it handles a target of
        zero, which a geometric ramp cannot.

      - `Block` / `None` — the value jumps, either once per block or immediately. Correct for
        switches, choices and anything not in the signal path.

    All methods are RT-safe. prepare() is not: call it from prepareToPlay.
*/
class ValueSmoother
{
public:

    /** @param sampleRate  the rate nextSample() will be called at
        @param timeMs      for SampleLinear, the ramp length; for SampleMultiplicative, the time
                           constant after which ~63% of the distance is covered
        @param mode        from the parameter's spec
    */
    void prepare (double sampleRate, float timeMs, SmoothMode mode) noexcept
    {
        smoothMode = mode;
        rampSamples = 0;
        countdown = 0;
        increment = 0.0f;
        coefficient = 1.0f;

        const auto samplesPerMs = sampleRate / 1000.0;

        if (mode == SmoothMode::SampleLinear)
        {
            rampSamples = static_cast<int> (std::lround (static_cast<double> (timeMs) * samplesPerMs));
            rampSamples = rampSamples > 0 ? rampSamples : 0;
        }
        else if (mode == SmoothMode::SampleMultiplicative)
        {
            const auto tauSamples = static_cast<double> (timeMs) * samplesPerMs;

            // coefficient = 1 - exp(-1/tau): the fraction of the remaining distance covered per
            // sample. tau <= 0 degrades to "jump straight there", which is the sensible limit.
            coefficient = tauSamples > 0.0
                            ? static_cast<float> (1.0 - std::exp (-1.0 / tauSamples))
                            : 1.0f;
        }

        snapTo (targetValue);
    }

    /** Sets value and target together, with no ramp. Use on preset load and on reset. */
    void snapTo (float value) noexcept
    {
        targetValue = value;
        currentValue = value;
        countdown = 0;
        increment = 0.0f;
    }

    /** Sets the value to move towards. */
    void setTarget (float value) noexcept
    {
        if (smoothMode == SmoothMode::None || smoothMode == SmoothMode::Block)
        {
            // Block mode applies the change at the start of the next block, which is where
            // setTarget is called from, so this is the same thing.
            snapTo (value);
            return;
        }

        if (isEffectivelyEqual (value, targetValue))
            return;

        targetValue = value;

        if (smoothMode == SmoothMode::SampleLinear)
        {
            if (rampSamples <= 0)
            {
                snapTo (value);
                return;
            }

            countdown = rampSamples;
            increment = (targetValue - currentValue) / static_cast<float> (rampSamples);
        }
    }

    /** Advances one sample and returns the new value. */
    float nextSample() noexcept
    {
        switch (smoothMode)
        {
            case SmoothMode::SampleLinear:
                if (countdown > 0)
                {
                    currentValue += increment;
                    --countdown;

                    if (countdown == 0)
                        currentValue = targetValue; // land exactly, no accumulated rounding drift
                }
                break;

            case SmoothMode::SampleMultiplicative:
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
                if (isEffectivelyEqual (currentValue, targetValue) || ! hasMoved (previous, currentValue))
                    currentValue = targetValue;

                break;
            }

            case SmoothMode::Block:
            case SmoothMode::None:
                currentValue = targetValue;
                break;
        }

        return currentValue;
    }

    /** Advances @p numSamples without returning intermediate values.

        Used when a block is known not to need the per-sample values — a voice that is silent, or a
        destination nothing is reading this block.
    */
    void skip (int numSamples) noexcept
    {
        if (numSamples <= 0)
            return;

        switch (smoothMode)
        {
            case SmoothMode::SampleLinear:
                if (countdown > 0)
                {
                    if (numSamples >= countdown)
                    {
                        currentValue = targetValue;
                        countdown = 0;
                    }
                    else
                    {
                        currentValue += increment * static_cast<float> (numSamples);
                        countdown -= numSamples;
                    }
                }
                break;

            case SmoothMode::SampleMultiplicative:
            {
                // (1 - coeff)^n in one step instead of n multiplies.
                const auto previous = currentValue;
                const auto remaining = std::pow (1.0f - coefficient, static_cast<float> (numSamples));
                currentValue = targetValue + (currentValue - targetValue) * remaining;

                if (isEffectivelyEqual (currentValue, targetValue) || ! hasMoved (previous, currentValue))
                    currentValue = targetValue;

                break;
            }

            case SmoothMode::Block:
            case SmoothMode::None:
                currentValue = targetValue;
                break;
        }
    }

    [[nodiscard]] float current() const noexcept
    {
        return currentValue;
    }

    [[nodiscard]] float target() const noexcept
    {
        return targetValue;
    }

    [[nodiscard]] bool isSmoothing() const noexcept
    {
        if (smoothMode == SmoothMode::SampleLinear)
            return countdown > 0;

        if (smoothMode == SmoothMode::SampleMultiplicative)
            return ! isEffectivelyEqual (currentValue, targetValue);

        return false;
    }

    [[nodiscard]] SmoothMode mode() const noexcept
    {
        return smoothMode;
    }

private:

    /** Close enough that no further ramping is audible.

        Relative, so it behaves the same for a cutoff in hertz as for a normalised amount, with an
        absolute floor for values near zero.
    */
    [[nodiscard]] static bool isEffectivelyEqual (float a, float b) noexcept
    {
        constexpr float absoluteTolerance = 1.0e-7f;
        constexpr float relativeTolerance = 1.0e-6f;

        const auto difference = std::fabs (a - b);
        const auto magnitude = std::fmax (std::fabs (a), std::fabs (b));

        return difference <= std::fmax (absoluteTolerance, magnitude * relativeTolerance);
    }

    /** True if a step actually changed the value. Written without `==` so that -Wfloat-equal stays
        on for this file: the comparison is intentional here, not an accident.
    */
    [[nodiscard]] static bool hasMoved (float before, float after) noexcept
    {
        return std::fabs (after - before) > 0.0f;
    }

    float currentValue = 0.0f;
    float targetValue = 0.0f;
    float increment = 0.0f;
    float coefficient = 1.0f;
    int rampSamples = 0;
    int countdown = 0;
    SmoothMode smoothMode = SmoothMode::Block;
};

} // namespace relic
