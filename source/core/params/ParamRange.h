#pragma once

#include <cmath>
#include <cstdint>

namespace relic
{

/** Maps a parameter's plain value to and from the normalised 0–1 range that hosts automate.

    Deliberately not juce::NormalisableRange: relic_params must build and be testable without any
    JUCE audio-processor module (docs/ARCHITECTURE.md §2). The skew convention here matches JUCE's
    so that the plugin-side adapter is a straight translation and the two can never disagree about
    what a stored automation value means.

    Skew semantics (same as JUCE):
      - toNormalised:   n = ((v - min) / (max - min)) ^ skew
      - fromNormalised: v = min + (max - min) * n ^ (1 / skew)
    so skew < 1 gives more resolution near the minimum, which is what frequency and time controls
    want.

    A literal type, so spec tables can be constexpr.
*/
struct ParamRange
{
    float minValue = 0.0f;
    float maxValue = 1.0f;

    /** 1 = linear. Use skewForCentre() to place a given value at the midpoint of the control. */
    float skew = 1.0f;

    /** Quantisation step in plain units. 0 = continuous. */
    float interval = 0.0f;

    [[nodiscard]] constexpr float span() const noexcept
    {
        return maxValue - minValue;
    }

    [[nodiscard]] constexpr float clamp (float v) const noexcept
    {
        return v < minValue ? minValue : (v > maxValue ? maxValue : v);
    }

    /** True if skew is close enough to 1 to skip the pow(). */
    [[nodiscard]] bool isLinear() const noexcept
    {
        return std::fabs (skew - 1.0f) < 1.0e-6f;
    }

    [[nodiscard]] float toNormalised (float v) const noexcept
    {
        const auto range = span();

        if (std::fabs (range) < 1.0e-12f)
            return 0.0f;

        auto proportion = (clamp (v) - minValue) / range;

        if (! isLinear() && proportion > 0.0f)
            proportion = std::pow (proportion, skew);

        return proportion < 0.0f ? 0.0f : (proportion > 1.0f ? 1.0f : proportion);
    }

    [[nodiscard]] float fromNormalised (float n) const noexcept
    {
        auto proportion = n < 0.0f ? 0.0f : (n > 1.0f ? 1.0f : n);

        if (! isLinear() && proportion > 0.0f)
            proportion = std::exp (std::log (proportion) / skew);

        return snap (minValue + span() * proportion);
    }

    /** Quantises to `interval` if one is set, then clamps. */
    [[nodiscard]] float snap (float v) const noexcept
    {
        if (interval > 0.0f)
        {
            const auto steps = std::round ((v - minValue) / interval);
            v = minValue + steps * interval;
        }

        return clamp (v);
    }

    /** Number of discrete steps, or 0 for a continuous range. */
    [[nodiscard]] int numSteps() const noexcept
    {
        if (interval <= 0.0f)
            return 0;

        return static_cast<int> (std::round (span() / interval)) + 1;
    }

    /** Skew that puts @p centre at normalised 0.5.

        For example skewForCentre(20, 20000, 1000) ≈ 0.336, giving a frequency control where
        1 kHz sits in the middle instead of at 5 % of the travel.
    */
    [[nodiscard]] static float skewForCentre (float minValue, float maxValue, float centre) noexcept
    {
        const auto range = maxValue - minValue;

        if (std::fabs (range) < 1.0e-12f)
            return 1.0f;

        const auto proportion = (centre - minValue) / range;

        if (proportion <= 0.0f || proportion >= 1.0f)
            return 1.0f;

        return std::log (0.5f) / std::log (proportion);
    }

    /** Linear range. */
    [[nodiscard]] static constexpr ParamRange linear (float minValue,
                                                      float maxValue,
                                                      float interval = 0.0f) noexcept
    {
        return ParamRange { minValue, maxValue, 1.0f, interval };
    }

    /** Range with @p centre at the midpoint of the control's travel. */
    [[nodiscard]] static ParamRange centred (float minValue,
                                             float maxValue,
                                             float centre,
                                             float interval = 0.0f) noexcept
    {
        return ParamRange { minValue, maxValue, skewForCentre (minValue, maxValue, centre), interval };
    }

    /** Integer range, step 1. */
    [[nodiscard]] static constexpr ParamRange integral (int minValue, int maxValue) noexcept
    {
        return ParamRange { static_cast<float> (minValue), static_cast<float> (maxValue), 1.0f, 1.0f };
    }
};

} // namespace relic
