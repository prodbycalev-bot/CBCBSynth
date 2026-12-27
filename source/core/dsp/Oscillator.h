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
 *
 *  ## Sync
 *
 *  A master oscillator reports, after each sample, whether its phase wrapped and how far before
 *  the next sample the wrap happened (`samplesSinceWrap`). A slave told about it with `sync()`
 *  acts at that exact moment between its two samples, not at the nearest sample:
 *
 *  - **Hard sync** resets the slave's phase to zero. That is a jump in value and, for most
 *    shapes, in slope, at a time that has nothing to do with the slave's own cycle, so it gets its
 *    own PolyBLEP (for the value) and PolyBLAMP (for the slope), split across the sample before
 *    the event and the sample after it, with the same scaling rules as above. Where the reset
 *    lands, the shape's built-in correction for its own wrap fires as well, since the phase is
 *    then just past zero; the sync correction is computed net of it. And where the slave was
 *    about to wrap on its own but the reset comes first, the built-in correction for a wrap that
 *    no longer happens is taken back out.
 *  - **Reversing soft sync** flips the slave's direction instead. The value is continuous, so
 *    only the slope jumps: a PolyBLAMP alone, again split across the event. The slave keeps
 *    running backwards until the next sync event turns it round.
 *
 *  Hard sync is corrected only while the slave runs forwards. Driven by a negative frequency (as
 *  through-zero FM can), it still resets, without the correction. Two discontinuities within one
 *  sample, the slave's own wrap and the sync event, are corrected only approximately; they are
 *  rare and brief, and OscillatorTests measures what the method achieves with them included.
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

    enum class SyncMode : int
    {
        Hard = 0,   ///< reset the phase to zero
        Reverse = 1 ///< reverse the direction of travel (reversing soft sync)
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

    /** Sets the phase, for a voice start. Forward travel, no sync pending. */
    void reset(float startPhase = 0.0f) noexcept
    {
        phase = wrapPhase(startPhase);
        direction = 1.0f;
        pendingCorrection = 0.0f;
        syncPending = false;
        didWrap = false;
    }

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

    /** True if the phase wrapped on the most recent sample, either on its own or by a hard sync.
        A second oscillator reads this to sync to this one. */
    [[nodiscard]] bool wrapped() const noexcept { return didWrap; }

    /** When wrapped() is true: how long before the next sample the wrap happened, in samples,
        0 to 1. This is what lets a slave place its sync event between samples rather than on one. */
    [[nodiscard]] float samplesSinceWrap() const noexcept { return wrapAge; }

    /** True while running backwards after an odd number of reversing syncs. */
    [[nodiscard]] bool reversed() const noexcept { return direction < 0.0f; }

    /** Schedules a sync event between the sample about to be rendered and the one after it,
        @p samplesSinceEvent before the latter: pass the master's samplesSinceWrap(). Call it after
        the master's nextSample() and before this oscillator's. */
    void sync(SyncMode mode, float samplesSinceEvent) noexcept
    {
        syncPending = true;
        syncMode = mode;
        syncAge = std::clamp(samplesSinceEvent, 0.0f, 1.0f);
    }

    [[nodiscard]] float nextSample() noexcept
    {
        const auto step = increment * direction;
        const auto dt = std::fabs(step);
        auto value = pendingCorrection;
        pendingCorrection = 0.0f;

        switch (shape)
        {
        case Shape::Saw: value += renderSaw(phase, dt); break;
        case Shape::Pulse: value += renderPulse(phase, dt); break;
        case Shape::Triangle: value += renderTriangle(phase, dt); break;
        case Shape::Sine: value += std::sin(kTwoPi * phase); break;
        }

        if (syncPending)
        {
            syncPending = false;
            value += syncMode == SyncMode::Hard ? hardSync(step, dt) : reverseSync(step, dt);
            return value;
        }

        advance(step, dt);
        return value;
    }

private:
    void advance(float step, float dt) noexcept
    {
        phase += step;

        // Wrapping in both directions, because a negative increment is legitimate. Subtracting
        // once is enough: |increment| is clamped below 0.5, so a single step can never cross the
        // cycle twice.
        didWrap = false;

        if (phase >= 1.0f)
        {
            phase -= 1.0f;
            didWrap = true;
            wrapAge = dt > 0.0f ? std::min(phase / dt, 1.0f) : 0.0f;
        }
        else if (phase < 0.0f)
        {
            phase += 1.0f;
            didWrap = true;
            wrapAge = dt > 0.0f ? std::min((1.0f - phase) / dt, 1.0f) : 0.0f;
        }
    }

    /** Resets the phase at the scheduled moment and returns the correction for the sample just
        rendered; the correction for the next sample is left in pendingCorrection. */
    [[nodiscard]] float hardSync(float step, float dt) noexcept
    {
        didWrap = true;
        wrapAge = syncAge;

        if (step <= 0.0f)
        {
            // Backwards: reset without correction (see the class notes).
            phase = wrapPhase(step * syncAge);
            return 0.0f;
        }

        const auto beforeEvent = 1.0f - syncAge;
        auto eventPhase = phase + step * beforeEvent;
        const auto ownWrapFirst = eventPhase >= 1.0f;
        if (ownWrapFirst)
            eventPhase -= 1.0f;

        auto correction = 0.0f;

        // The shape's own correction already anticipated a wrap that the reset now pre-empts.
        if (!ownWrapFirst && phase > 1.0f - dt)
            correction -= builtInCorrection(phase, dt);

        const auto valueJump = naiveValue(0.0f) - naiveValue(eventPhase);
        const auto slopeJump = (naiveSlope(0.0f) - naiveSlope(eventPhase)) * step;

        // Synthetic phases that put the event where it really is relative to each sample.
        const auto beforeT = 1.0f - beforeEvent * dt;
        const auto afterT = syncAge * dt;

        correction += 0.5f * valueJump * polyBlep(beforeT, dt) + 0.5f * slopeJump * polyBlamp(beforeT, dt);

        // After the reset the phase is just past zero, so the shape adds its own wrap correction on
        // the next sample. If the slave really did wrap just before the event, that correction is
        // for a wrap that happened and stays; otherwise it is for one that did not, and only the
        // difference from what it assumes is added.
        const auto assumedValueStep = ownWrapFirst ? 0.0f : naturalValueStep();
        const auto assumedSlopeStep = ownWrapFirst ? 0.0f : naturalSlopeStep(dt);
        pendingCorrection = 0.5f * (valueJump - assumedValueStep) * polyBlep(afterT, dt) +
                            0.5f * (slopeJump - assumedSlopeStep) * polyBlamp(afterT, dt);

        phase = step * syncAge;
        return correction;
    }

    /** Reverses direction at the scheduled moment; same contract as hardSync(). */
    [[nodiscard]] float reverseSync(float step, float dt) noexcept
    {
        const auto beforeEvent = 1.0f - syncAge;
        const auto eventPhase = wrapPhase(phase + step * beforeEvent);

        // Continuous in value; the slope changes sign.
        const auto slopeJump = -2.0f * naiveSlope(eventPhase) * step;
        const auto beforeT = 1.0f - beforeEvent * dt;
        const auto afterT = syncAge * dt;

        pendingCorrection = 0.5f * slopeJump * polyBlamp(afterT, dt);

        direction = -direction;
        phase = wrapPhase(eventPhase - step * syncAge);
        didWrap = false;
        return 0.5f * slopeJump * polyBlamp(beforeT, dt);
    }

    /** The shape without correction, and its slope per unit of phase. */
    [[nodiscard]] float naiveValue(float p) const noexcept
    {
        switch (shape)
        {
        case Shape::Saw: return 2.0f * p - 1.0f;
        case Shape::Pulse: return p < pulseWidth ? 1.0f : -1.0f;
        case Shape::Triangle: return p < 0.5f ? (4.0f * p - 1.0f) : (3.0f - 4.0f * p);
        case Shape::Sine: return std::sin(kTwoPi * p);
        }
        return 0.0f;
    }

    [[nodiscard]] float naiveSlope(float p) const noexcept
    {
        constexpr float kSawSlope = 2.0f;
        constexpr float kTriangleSlope = 4.0f;

        switch (shape)
        {
        case Shape::Saw: return kSawSlope;
        case Shape::Pulse: return 0.0f;
        case Shape::Triangle: return p < 0.5f ? kTriangleSlope : -kTriangleSlope;
        case Shape::Sine: return kTwoPi * std::cos(kTwoPi * p);
        }
        return 0.0f;
    }

    /** The value step each shape's own wrap correction assumes at phase zero... */
    [[nodiscard]] float naturalValueStep() const noexcept
    {
        constexpr float kEdge = 2.0f;
        if (shape == Shape::Saw)
            return -kEdge;
        return shape == Shape::Pulse ? kEdge : 0.0f;
    }

    /** ...and the slope step per sample (the triangle's corner). */
    [[nodiscard]] float naturalSlopeStep(float dt) const noexcept
    {
        constexpr float kTriangleCorner = 8.0f;
        return shape == Shape::Triangle ? kTriangleCorner * dt : 0.0f;
    }

    /** What the shape's own correction adds at phase @p t for its wrap at zero. */
    [[nodiscard]] float builtInCorrection(float t, float dt) const noexcept
    {
        return 0.5f * naturalValueStep() * polyBlep(t, dt) + 0.5f * naturalSlopeStep(dt) * polyBlamp(t, dt);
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
    float wrapAge = 0.0f;

    // Sync state.
    float direction = 1.0f;         // -1 after an odd number of reversing syncs
    float pendingCorrection = 0.0f; // the after-event half of the last sync's correction
    float syncAge = 0.0f;
    SyncMode syncMode = SyncMode::Hard;
    bool syncPending = false;
};

} // namespace relic::dsp
