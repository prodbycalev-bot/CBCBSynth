#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace relic::dsp
{

/** A mono delay line with a fractional, interpolated read.

    The buffer is a power of two so the write position wraps with a mask, and it is sized once in
    prepare() (which allocates: never on the audio thread). After that, push() and read() are
    bounded, branch-light and allocation-free.

    read(d) returns the sample written d samples before the most recent push(), so read(1) after a
    push is the previous input and read(0) the one just pushed. Fractional delays use 4-point,
    third-order Hermite interpolation (the "Catmull-Rom" form): it passes through the samples, has
    a continuous first derivative, and costs four loads and a handful of multiplies. Its error is
    what tests/dsp/DelayLineTests.cpp measures, against an exactly delayed sine.

    Every effect that sweeps a delay (chorus, flanger, tape wow and flutter, a modulated reverb
    allpass) reads through this, so its interpolation error is what those effects' noise floor is.
*/
class DelayLine
{
public:
    /** Sizes the buffer for delays up to @p maxDelaySamples (plus the interpolator's reach) and
        clears it. Allocates. */
    void prepare(int maxDelaySamples)
    {
        // Hermite reads one sample past the integer delay and two before it.
        const auto needed = static_cast<std::size_t>(std::max(maxDelaySamples, 1)) + kInterpolatorReach + 1;
        std::size_t size = 1;

        while (size < needed)
            size <<= 1U;

        buffer.assign(size, 0.0f);
        mask = size - 1;
        writeIndex = 0;
        maxDelay = static_cast<float>(std::max(maxDelaySamples, 1));
    }

    void reset() noexcept { std::fill(buffer.begin(), buffer.end(), 0.0f); }

    void push(float x) noexcept
    {
        writeIndex = (writeIndex + 1) & mask;
        buffer[writeIndex] = x;
    }

    /** The sample @p delaySamples ago, interpolated; clamped to 0..maxDelaySamples. */
    [[nodiscard]] float read(float delaySamples) const noexcept
    {
        const auto d = std::clamp(delaySamples, 0.0f, maxDelay);
        const auto whole = static_cast<std::size_t>(d);
        const auto frac = d - static_cast<float>(whole);

        // x0 is the sample `whole` ago; x1 is one further back, so frac moves from x0 towards x1.
        const auto at = [this](std::size_t back) noexcept { return buffer[(writeIndex - back) & mask]; };
        const auto xm1 = at(whole - 1); // wraps to a valid index when whole is 0: one ahead, unused weight
        const auto x0 = at(whole);
        const auto x1 = at(whole + 1);
        const auto x2 = at(whole + 2);

        if (whole == 0)
        {
            // Nothing newer than the latest sample exists: fall back to linear for the first
            // sample of delay rather than read a stale one.
            return x0 + frac * (x1 - x0);
        }

        const auto c1 = 0.5f * (x1 - xm1);
        const auto c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const auto c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * frac + c2) * frac + c1) * frac + x0;
    }

    /** An integer delay, no interpolation. */
    /** As read(), interpolating linearly between the two nearest samples: cheaper, and a gentle
        lowpass at fractional delays (down 3 dB at a quarter of the sample rate at half a sample).
        For reads whose position is fixed, or moves slowly, and whose top octave does not matter,
        such as a reverb's output taps. */
    [[nodiscard]] float readLinear(float delaySamples) const noexcept
    {
        const auto d = std::clamp(delaySamples, 0.0f, maxDelay);
        const auto whole = static_cast<std::size_t>(d);
        const auto frac = d - static_cast<float>(whole);
        const auto x0 = buffer[(writeIndex - whole) & mask];
        const auto x1 = buffer[(writeIndex - whole - 1) & mask];
        return x0 + frac * (x1 - x0);
    }

    [[nodiscard]] float readInteger(int delaySamples) const noexcept
    {
        const auto d = static_cast<std::size_t>(std::clamp(delaySamples, 0, static_cast<int>(maxDelay)));
        return buffer[(writeIndex - d) & mask];
    }

    [[nodiscard]] float maxDelaySamples() const noexcept { return maxDelay; }

private:
    static constexpr std::size_t kInterpolatorReach = 3;

    std::vector<float> buffer;
    std::size_t mask = 0;
    std::size_t writeIndex = 0;
    float maxDelay = 1.0f;
};

} // namespace relic::dsp
