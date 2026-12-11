#pragma once

#include "DspMath.h"

#include <algorithm>
#include <cmath>

namespace relic::dsp
{

/** Band-limited oscillator: PolyBLEP for value discontinuities, PolyBLAMP for slope ones.
 *
 *  Shapes are generated directly from the phase rather than from a table, so pulse width and
 *  frequency can be modulated at audio rate without reloading anything. Frequency is signed:
 *  a negative frequency runs the phase backwards, which is what through-zero FM needs.
 *
 *  Everything here is RT-safe: no allocation, no branches on anything but the shape, no
 *  transcendental call except `std::sin` for the sine shape.
 *
 *  ## How the corrections are scaled
 *
 *  `polyBlep(t, dt)` is the standard two-sample residual. Subtracting it from a naive sawtooth
 *  corrects that waveform's downward step of 2, and the general rule that follows from it is:
 *
 *      correction = (stepHeight / 2) * polyBlep(timeSinceDiscontinuity, dt)
 *
 *  where `stepHeight` is signed (positive for an upward jump). A sawtooth's step is -2, giving
 *  `-polyBlep`; a pulse's rising edge is +2, giving `+polyBlep`.
 *
 *  `polyBlamp` is the same residual integrated with respect to *samples*, which is where a scale
 *  error is easy to introduce. With `x = t / dt`, phase and sample time are related by
 *  `dt_phase = dt * dx`, so
 *
 *      integral over samples = (1 / dt) * integral over phase = integral over x
 *
 *  and the `dt` cancels — `polyBlamp` carries no `dt` factor of its own. The rule is then
 *
 *      correction = (slopeChangePerSample / 2) * polyBlamp(...)
 *
 *  A triangle rises by 2 over half a cycle, so its slope is `4 * dt` per sample, and the slope
 *  change at each corner is `8 * dt`. The derivation is spelled out because a wrong factor here
 *  does not break the waveform, it just quietly leaves aliasing in — which is why
 *  OscillatorTests.cpp measures the alias floor of every shape rather than only its appearance.
 */
class Oscillator
{
public:
    enum class Shape : int
    {
        Saw = 0,
        Pulse = 1,
        Triangle = 2,
        Sine = 3
    };

    /** Pulse width is kept this far from 0 and 1. At the extremes the two edges of the pulse fall
        within one correction window of each other and their residuals overlap, which collapses
        the waveform; the limit also keeps a fully modulated PWM from going silent. */
    static constexpr float kMinPulseWidth = 0.01f;

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        setFrequency(frequencyHz);
        reset(0.0f);
    }

    /** Sets the phase. Hard sync and voice start both go through here. */
    void reset(float startPhase = 0.0f) noexcept { phase = wrapPhase(startPhase); }

    /** Signed frequency in Hz. Negative runs the phase backwards for through-zero FM. */
    void setFrequency(float hz) noexcept
    {
        frequencyHz = hz;
        increment = hz / static_cast<float>(sampleRate);

        // A magnitude at or above Nyquist has no band-limited representation at all; clamp rather
        // than produce a waveform whose every harmonic is an alias.
        constexpr float kMaxIncrement = 0.49f;
        increment = std::clamp(increment, -kMaxIncrement, kMaxIncrement);
    }

    void setShape(Shape newShape) noexcept { shape = newShape; }

    void setPulseWidth(float width) noexcept
    {
        pulseWidth = std::clamp(width, kMinPulseWidth, 1.0f - kMinPulseWidth);
    }

    [[nodiscard]] float frequency() const noexcept { return frequencyHz; }

    [[nodiscard]] float phasePosition() const noexcept { return phase; }

    [[nodiscard]] Shape currentShape() const noexcept { return shape; }

    [[nodiscard]] float currentPulseWidth() const noexcept { return pulseWidth; }

    /** True if the phase wrapped on the most recent sample. A second oscillator reads this to
        implement hard sync. */
    [[nodiscard]] bool wrapped() const noexcept { return didWrap; }

    [[nodiscard]] float nextSample() noexcept
    {
        const auto dt = std::fabs(increment);
        auto value = 0.0f;

        switch (shape)
        {
        case Shape::Saw: value = renderSaw(phase, dt); break;
        case Shape::Pulse: value = renderPulse(phase, dt); break;
        case Shape::Triangle: value = renderTriangle(phase, dt); break;
        case Shape::Sine: value = std::sin(kTwoPi * phase); break;
        }

        advance();
        return value;
    }

private:
    void advance() noexcept
    {
        phase += increment;

        // Wrapping in both directions, because a negative increment is legitimate. Subtracting
        // once is enough: |increment| is clamped below 0.5, so a single step can never cross the
        // cycle twice.
        didWrap = false;

        if (phase >= 1.0f)
        {
            phase -= 1.0f;
            didWrap = true;
        }
        else if (phase < 0.0f)
        {
            phase += 1.0f;
            didWrap = true;
        }
    }

    [[nodiscard]] static float wrapPhase(float p) noexcept
    {
        p -= std::floor(p);
        return p < 0.0f ? p + 1.0f : p;
    }

    /** Two-sample PolyBLEP residual, normalised so that subtracting it corrects a step of -2. */
    [[nodiscard]] static float polyBlep(float t, float dt) noexcept
    {
        if (dt <= 0.0f)
            return 0.0f;

        if (t < dt)
        {
            const auto x = t / dt;
            return x + x - x * x - 1.0f;
        }

        if (t > 1.0f - dt)
        {
            const auto x = (t - 1.0f) / dt;
            return x * x + x + x + 1.0f;
        }

        return 0.0f;
    }

    /** PolyBLEP integrated over samples: the residual for a slope discontinuity.

        The antiderivatives are
            branch one, with x = t/dt:       integral of (2x - x^2 - 1) dx = x^2 - x^3/3 - x
            branch two, with x = (t-1)/dt:   integral of (x^2 + 2x + 1) dx = x^3/3 + x^2 + x

        but an antiderivative alone is not the residual: the constant has to be fixed so that the
        correction vanishes outside its window. Walking the window in increasing phase, it opens
        at t = 1 - dt (branch two, x = -1), crosses the discontinuity at t = 1 == 0, and closes at
        t = dt (branch one, x = 1). Requiring zero at the opening edge gives

            branch two:  F = (x^3/3 + x^2 + x) - (-1/3) = x^3/3 + x^2 + x + 1/3

        which reaches 1/3 at the discontinuity. Continuity there carries the same constant into
        branch one, and it closes the window at exactly zero:

            branch one:  F = x^2 - x^3/3 - x + 1/3,   F(1) = 1 - 1/3 - 1 + 1/3 = 0

        So the residual is zero at both outer edges and peaks at 1/3 over the corner, which is the
        shape that rounds a corner off. Dropping the 1/3 inverts that shape, and the first version
        of this function did exactly that: the resulting triangle still looked correct on a scope
        but measured 2.6 dB *worse* than an uncorrected one. The constant is the whole correction.
    */
    [[nodiscard]] static float polyBlamp(float t, float dt) noexcept
    {
        constexpr auto kThird = 1.0f / 3.0f;

        if (dt <= 0.0f)
            return 0.0f;

        if (t < dt)
        {
            const auto x = t / dt;
            return x * x - (x * x * x) * kThird - x + kThird;
        }

        if (t > 1.0f - dt)
        {
            const auto x = (t - 1.0f) / dt;
            return (x * x * x) * kThird + x * x + x + kThird;
        }

        return 0.0f;
    }

    [[nodiscard]] static float renderSaw(float t, float dt) noexcept
    {
        // Naive ramp steps by -2 at the wrap, so correction = (-2/2) * polyBlep.
        return 2.0f * t - 1.0f - polyBlep(t, dt);
    }

    [[nodiscard]] float renderPulse(float t, float dt) const noexcept
    {
        auto value = t < pulseWidth ? 1.0f : -1.0f;

        // Rising edge at phase 0 (step +2) and falling edge at phase pulseWidth (step -2).
        value += polyBlep(t, dt);
        value -= polyBlep(wrapPhase(t - pulseWidth), dt);
        return value;
    }

    [[nodiscard]] static float renderTriangle(float t, float dt) noexcept
    {
        // Rises -1 to +1 over the first half cycle, falls back over the second.
        auto value = t < 0.5f ? (4.0f * t - 1.0f) : (3.0f - 4.0f * t);

        // Slope is 4*dt per sample, so each corner changes it by 8*dt. Correction is
        // (slopeChange / 2) * polyBlamp = 4*dt * polyBlamp, positive at the phase-0 corner where
        // the slope turns upward and negative at the half-cycle corner where it turns down.
        const auto scale = 4.0f * dt;
        value += scale * polyBlamp(t, dt);
        value -= scale * polyBlamp(wrapPhase(t - 0.5f), dt);
        return value;
    }

    double sampleRate = 48000.0;
    float frequencyHz = 0.0f;
    float increment = 0.0f;
    float phase = 0.0f;
    float pulseWidth = 0.5f;
    Shape shape = Shape::Saw;
    bool didWrap = false;
};

} // namespace relic::dsp
