#pragma once

#include "DspMath.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace relic::dsp
{

/** Two-pole Sallen-Key lowpass with a diode-style clipper in the positive-feedback path.
 *
 *  The third distinct resonance mechanism in this library, and the one that screams. A ladder
 *  resonates by rotating phase until the loop closes; this one resonates by *cancelling its own
 *  damping*, which is why it behaves so differently at the extremes.
 *
 *  ## The linear prototype, and where the numbers come from
 *
 *  For the equal-resistor, equal-capacitor Sallen-Key lowpass with a non-inverting buffer of gain
 *  K, the standard design equations give
 *
 *      H(s) = K / (1 + (3 - K) * s/w0 + (s/w0)^2),    w0 = 1/(RC)
 *
 *  and therefore
 *
 *      Q  = 1 / (3 - K)
 *      |H(0)|    = K
 *      |H(j*w0)| = K * Q = K / (3 - K)
 *
 *  Three consequences, all of them measured in `SallenKeyFilterTests`:
 *
 *  1. **It self-oscillates at K = 3, exactly.** Not because the phase has come round, but because
 *     the damping coefficient `(3 - K)` has reached zero and the poles have landed on the
 *     imaginary axis. Past K = 3 they cross into the right half plane and the only thing bounding
 *     the output is the clipper — which is precisely the regime the hardware is famous for.
 *
 *  2. **The passband gains up with resonance instead of sagging.** `LadderFilter` and
 *     `OtaCascadeFilter` both lose level as resonance rises, because their feedback is negative and
 *     costs passband: `1/(1+k)`. Here DC gain is K, so pushing resonance makes it *louder*, up to
 *     +9.5 dB at K = 3. Left uncompensated, for the same reason the ladder's sag is left
 *     uncompensated: it is the character, and a test asserts it so the decision stays visible.
 *
 *  3. **Resonance and cutoff are far more coupled than in a ladder.** Q = 1/(3-K) is hyperbolic,
 *     so the top of the resonance range is extremely sensitive — half the useful Q range lives in
 *     the last few percent of K. Whatever drives this from a parameter wants a skew, not a linear
 *     map.
 *
 *  ## The nonlinearity, and what is and is not modelled
 *
 *  Writing the two-pole as an explicit feedback loop,
 *
 *      highpass = x - 3*bandpass + K*clip(bandpass) - lowpass
 *
 *  separates the fixed damping (the `3`) from the bootstrap path (the `K`), and it is the bootstrap
 *  that carries the clipper. That placement is the whole point. At small signals `clip` is
 *  transparent, the full K cancels the damping and it rings; as the oscillation grows the clipper
 *  limits how much damping can be cancelled, damping returns, and the amplitude settles. The
 *  filter bounds itself through the same path that destabilised it.
 *
 *  What is modelled: the transfer-function family, the K = 3 threshold, the gain-up passband, and
 *  the position of the nonlinearity in the loop. What is approximated: the clipper is a `tanh`,
 *  whereas a back-to-back diode pair has an exponential V-I curve and a harder knee. The curve is
 *  deliberately not guessed at more precisely than that until an engine's voicing asks for it —
 *  see RELIC-013 — and swapping it means replacing `clip`/`clipDerivative` and nothing else.
 *
 *  ## Self-oscillation pitch: accurate at the threshold, flat past it
 *
 *  Just past K = 3 (K = 3.005) the oscillation tracks the cutoff from 55 Hz to 8 kHz to within
 *  0.003 cents by zero-crossing timing, and 0.07 cents by the FFT peak the tests use. On that same
 *  FFT measure `LadderFilter` reaches 0.41 cents and `OtaCascadeFilter` 0.28, so this is several
 *  times tighter -- the clipper settles exactly where the cancelled damping balances, which puts
 *  the poles on the imaginary axis at w0 rather than near a threshold set by a saturator's slope.
 *  Driven further past the threshold it goes progressively flat, and measurably so:
 *
 *      K      3.0     3.01    3.05    3.1     3.2     3.35    3.5
 *      cents  0.000  -0.011  -0.260  -1.017  -3.894 -11.169 -21.374
 *
 *  That is the limit cycle, not an error. The clipper settles the oscillation where the damping it
 *  cancels exactly balances; the further past K = 3 it starts, the harder the clipper must work and
 *  the more the waveform squares up, and a squarer limit cycle crosses zero at a lower rate than
 *  the pole frequency. Two facts confirm the mechanism rather than a bug: the offset is a pure
 *  function of K and does not move with `setClipDrive` at all, and the clip drive changes only the
 *  amplitude, exactly inversely. Both are asserted in the tests.
 *
 *  The practical consequence: an engine wanting a *tuned* sine from this filter should sit just
 *  past K = 3, not at the top of the resonance range. An engine wanting the hardware's scream can
 *  have the whole range and the flattening with it.
 *
 *  ## Resolving the loop
 *
 *  Same bounded Newton solve as `LadderFilter` and `OtaCascadeFilter`, on the bandpass node:
 *
 *      F(u)  = u*(1 + g^2) + g*(3u - K*clip(u)) - rhs
 *      F'(u) = (1 + g^2) + g*(3 - K*clipDerivative(u))
 *      rhs   = g*x - g*s2 + s1
 *
 *  seeded with the exact linear solution at damping `(3 - K)`.
 */
class SallenKeyFilter
{
public:
    /** Buffer gain at which the damping coefficient (3 - K) reaches zero and the poles sit on the
        imaginary axis. Derived, not tuned. */
    static constexpr float kSelfOscillationGain = 3.0f;

    /** Allowed a little past the threshold, as `LadderFilter` is: beyond K = 3 the linear poles are
        in the right half plane and the clipper is the only thing bounding the output, which is the
        hardware's signature behaviour rather than a fault. Bounded output in that regime is
        asserted by a test. */
    static constexpr float kMaxGain = 3.5f;

    /** K = 1 is the unity-gain buffer: Q = 1/2, no resonance at all. */
    static constexpr float kMinGain = 1.0f;

    static constexpr float kMinClipDrive = 0.01f;
    static constexpr float kMaxClipDrive = 24.0f;

    static constexpr int kMaxSolverIterations = 4;

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        setCutoff(cutoffHz);
        reset();
    }

    void reset() noexcept
    {
        bandpassState = 0.0f;
        lowpassState = 0.0f;
    }

    void setCutoff(float hz) noexcept
    {
        cutoffHz = hz;
        g = tptCoefficient(hz, sampleRate);
        gSquaredPlusOne = 1.0f + g * g;
    }

    /** Resonance as a parameter expresses it, 0..1, mapped onto the buffer gain K.

        Deliberately linear in K and not in Q. Q = 1/(3-K) means a linear sweep of K spends most of
        its travel at low Q and then climbs steeply, which is how the hardware's resonance control
        behaves; applying a skew here would flatten exactly the characteristic that makes it feel
        like this filter. The skew, if one is wanted, belongs in the parameter's `ParamSpec`. */
    void setResonance(float normalised) noexcept
    {
        normalisedResonance = std::clamp(normalised, 0.0f, 1.0f);
        bufferGain = kMinGain + normalisedResonance * (kMaxGain - kMinGain);
    }

    void setBufferGain(float newGain) noexcept
    {
        bufferGain = std::clamp(newGain, kMinGain, kMaxGain);
        normalisedResonance = (bufferGain - kMinGain) / (kMaxGain - kMinGain);
    }

    /** Knee of the clipper in the bootstrap path. Higher clips earlier, which bounds the
        self-oscillation lower; this is the control that sets oscillation amplitude. */
    void setClipDrive(float newDrive) noexcept
    {
        clipDrive = std::clamp(newDrive, kMinClipDrive, kMaxClipDrive);
        inverseClipDrive = 1.0f / clipDrive;
    }

    /** Clamped to at least one iteration, unlike the other two nonlinear filters, because here the
        clipper exists *only* inside the Newton loop: the seed is the exact linear solution. Zero
        iterations would therefore remove the nonlinearity altogether, and above K = 3 the linear
        filter has its poles in the right half plane with nothing left to bound it. Measured: zero
        iterations reaches +708 dB on a four-second render at K = 3.5. */
    void setSolverIterations(int iterations) noexcept
    {
        solverIterations = std::clamp(iterations, 1, kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff() const noexcept { return cutoffHz; }

    [[nodiscard]] float gain() const noexcept { return bufferGain; }

    [[nodiscard]] float currentClipDrive() const noexcept { return clipDrive; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    /** Q of the linear prototype, 1/(3-K). Unbounded at K = 3 by construction, so it is reported
        as infinity rather than clamped to a number that would misrepresent the filter. */
    [[nodiscard]] float qFactor() const noexcept
    {
        const auto damping = kSelfOscillationGain - bufferGain;
        return damping > 0.0f ? 1.0f / damping : std::numeric_limits<float>::infinity();
    }

    [[nodiscard]] float processSample(float x) noexcept
    {
        // Audio-thread rule 8: regenerative at and above K = 3, so the state is held above the
        // denormal floor by an injected DC in the equation the solver is given, not in its seed.
        const auto input = x + kAntiDenormalDc;

        const auto rhs = g * input - g * lowpassState + bandpassState;

        // Exact linear solution at damping (3 - K), as the Newton seed.
        const auto linearDamping = kSelfOscillationGain - bufferGain;
        auto u = rhs / (gSquaredPlusOne + g * linearDamping);

        for (auto iteration = 0; iteration < solverIterations; ++iteration)
        {
            const auto t = fastTanh(clipDrive * u);
            const auto clipped = t * inverseClipDrive;

            const auto f = u * gSquaredPlusOne + g * (kSelfOscillationGain * u - bufferGain * clipped) - rhs;

            // d/du of the clipper is 1 - tanh^2, which the line above already has.
            const auto fPrime = gSquaredPlusOne + g * (kSelfOscillationGain - bufferGain * (1.0f - t * t));

            u -= f / fPrime;
        }

        const auto bandpass = u;
        const auto lowpass = g * bandpass + lowpassState;

        bandpassState = 2.0f * bandpass - bandpassState;
        lowpassState = 2.0f * lowpass - lowpassState;

        // The buffer's gain sits at the output, so it scales what leaves the filter. This is what
        // makes the passband rise with resonance instead of sagging.
        return bufferGain * lowpass;
    }

private:
    double sampleRate = 48000.0;
    float cutoffHz = 1000.0f;

    float g = 0.0f;
    float gSquaredPlusOne = 1.0f;

    float normalisedResonance = 0.0f;
    float bufferGain = kMinGain;

    float clipDrive = 1.0f;
    float inverseClipDrive = 1.0f;

    // Two, where LadderFilter and OtaCascadeFilter both need only one. Re-measured rather than
    // assumed, and the difference is real: one iteration leaves a worst-case deviation of
    // -52.8 dB, two reaches -118.5 dB and three adds nothing more (measured with fastTanh). The clipper sits
    // in a positive-feedback path, so its derivative term subtracts from the damping in F'(u) and can nearly
    // cancel it, which slows Newton exactly where the filter is most nonlinear.
    int solverIterations = 2;

    float bandpassState = 0.0f;
    float lowpassState = 0.0f;
};

} // namespace relic::dsp
