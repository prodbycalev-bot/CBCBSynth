#pragma once

#include "DspMath.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace relic::dsp
{

/** Four-pole transistor ladder lowpass, ZDF/TPT, with a per-stage nonlinearity.
 *
 *  Models the cascade of four one-pole sections with global feedback that gives the original its
 *  character: 24 dB/octave, resonance that climbs to self-oscillation, passband level that sags as
 *  resonance rises, and soft saturation inside the loop rather than after it.
 *
 *  ## Topology
 *
 *  Each section is a topology-preserving-transform one-pole lowpass (Zavalishin):
 *
 *      g = tan(pi * fc / fs),  G = g / (1 + g)
 *      v = G * (a - s),  y = v + s,  s = s + 2v
 *
 *  where `a` is the section's input after saturation. The four sections run in series and stage
 *  four's output is fed back to the input scaled by the resonance `k`.
 *
 *  ## Resolving the feedback
 *
 *  Feedback taken from the previous sample would be easy and wrong: it detunes the resonant peak,
 *  caps how far resonance can usefully go, and makes both depend on the sample rate. So the loop
 *  is resolved within the sample.
 *
 *  Without saturation this has a closed form. Writing each section as `y_i = G * a_i + (1-G) * s_i`
 *  and `S_i = (1-G) * s_i`, the cascade of four gives
 *
 *      y4 = G^4 * u + G^3*S1 + G^2*S2 + G*S3 + S4
 *
 *  and substituting `u = x - k*y4` and solving for y4:
 *
 *      y4 = (G^4 * x + SUM) / (1 + k * G^4),   SUM = G^3*S1 + G^2*S2 + G*S3 + S4
 *
 *  which is exact, with no iteration. With saturation in the loop there is no closed form, so that
 *  linear answer becomes the starting point for a Newton solve on the scalar `u`:
 *
 *      F(u)  = u - x + k * C(u)          where C is the saturating cascade
 *      F'(u) = 1 + k * G^4 * PRODUCT of sat'(input of each stage)
 *
 *  The saturation is `sat(z) = tanh(drive * z) / drive`, so `sat'(z) = 1 - tanh(drive * z)^2` and
 *  the derivative costs nothing extra: the forward pass already computed every `tanh`.
 *  The tanh is `fastTanh` (DspMath.h), within 1.3e-6 of the real one; with eight of them in series
 *  per Newton pass, `std::tanh`'s latency was most of this filter's cost (docs/PERFORMANCE.md).
 *
 *  Iterations are capped (audio-thread rule 5: no loop whose count depends on signal values without
 *  a hard bound), and the count is settable so the live and HQ paths can trade accuracy for cost.
 *  `LadderFilterTests.cpp` measures what each extra iteration is worth.
 *
 *  ## What is deliberately not corrected
 *
 *  Passband gain falls as resonance rises, because the feedback subtracts from the input. That bass
 *  loss is a signature of the original, not a defect, so there is no makeup gain here. An engine
 *  that wants it compensated can do so at its own level.
 */
class LadderFilter
{
public:
    /** Resonance at which the linear loop reaches unity gain and the filter self-oscillates.
     *
     *  Derived, not tuned: at the cutoff each one-pole contributes -45 degrees of phase and a
     *  magnitude of 1/sqrt(2). Four of them give exactly -180 degrees — the condition for positive
     *  feedback — and a magnitude of (1/sqrt(2))^4 = 1/4, so the loop gain k/4 reaches unity at
     *  k = 4.
     */
    static constexpr float kSelfOscillationResonance = 4.0f;

    /** Normalised resonance maps onto 0..kMaxResonance. The headroom above self-oscillation is
        there because saturation inside the loop reduces the effective gain: at exactly k = 4 a
        saturating ladder decays rather than sustains. */
    static constexpr float kMaxResonance = 4.5f;

    /** Normalised resonance at which self-oscillation begins, for a parameter's display and for
        an engine that wants to mark the point on a control. */
    static constexpr float kSelfOscillationPoint = kSelfOscillationResonance / kMaxResonance;

    /** Drive bounds. At the minimum, `tanh(drive*z)/drive` differs from `z` by about 3e-5 over the
        usable signal range, which is what the linear frequency-response tests use; it is not a
        bypass, just a saturation too gentle to measure. */
    static constexpr float kMinDrive = 0.01f;
    static constexpr float kMaxDrive = 24.0f;

    /** Hard bound on the feedback solve, per audio-thread rule 5. */
    static constexpr int kMaxSolverIterations = 4;

    static constexpr int kNumStages = 4;

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        setCutoff(cutoffHz);
        reset();
    }

    void reset() noexcept
    {
        for (auto& value : state)
            value = 0.0f;
    }

    void setCutoff(float hz) noexcept
    {
        cutoffHz = hz;

        // normalisedCutoff clamps to just under Nyquist; tan() of anything closer would run away.
        const auto g = tptCoefficient(hz, sampleRate);
        bigG = g / (1.0f + g);

        const auto gSquared = bigG * bigG;
        bigGToTheFourth = gSquared * gSquared;
    }

    /** Resonance as a parameter expresses it, 0..1, mapped onto 0..kMaxResonance.
        Self-oscillation begins at kSelfOscillationPoint. */
    void setResonance(float normalised) noexcept
    {
        resonance = std::clamp(normalised, 0.0f, 1.0f) * kMaxResonance;
    }

    void setDrive(float newDrive) noexcept
    {
        drive = std::clamp(newDrive, kMinDrive, kMaxDrive);
        inverseDrive = 1.0f / drive;
    }

    /** Newton iterations spent refining the feedback, 0..kMaxSolverIterations. Zero leaves the
        exact linear solution with one saturating pass over it. */
    void setSolverIterations(int iterations) noexcept
    {
        solverIterations = std::clamp(iterations, 0, kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff() const noexcept { return cutoffHz; }

    [[nodiscard]] float resonanceRaw() const noexcept { return resonance; }

    [[nodiscard]] float currentDrive() const noexcept { return drive; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    [[nodiscard]] float processSample(float x) noexcept
    {
        // Exact linear ZDF solution, used as the Newton starting point.
        const auto oneMinusG = 1.0f - bigG;
        const auto s1 = oneMinusG * state[0];
        const auto s2 = oneMinusG * state[1];
        const auto s3 = oneMinusG * state[2];
        const auto s4 = oneMinusG * state[3];

        const auto gSquared = bigG * bigG;
        const auto gCubed = gSquared * bigG;
        const auto stateSum = gCubed * s1 + gSquared * s2 + bigG * s3 + s4;

        // kAntiDenormalDc rather than flushing the state to zero: at high resonance this structure
        // is regenerative, and zeroing it would stop a self-oscillation from ever restarting.
        // Denormals.h sanctions exactly this case. At -400 dBFS it is inaudible, and it keeps the
        // state a long way above the smallest normal float.
        //
        // It is added to the input, not to the solver's starting guess. Seeding it was the first
        // attempt and it does nothing: Newton converges to the solution of the equation it is
        // given, so at zero resonance F(u) = u - x and the very first step sets u = x exactly,
        // discarding the offset. The filter then sat at 4e-44 — a denormal — after ten seconds of
        // silence. The guard has to be part of the equation the solver is solving.
        const auto input = x + kAntiDenormalDc;

        const auto linearY4 = (bigGToTheFourth * input + stateSum) / (1.0f + resonance * bigGToTheFourth);

        auto u = input - resonance * linearY4;

        for (auto iteration = 0; iteration < solverIterations; ++iteration)
        {
            const auto probe = evaluateCascade(u);
            const auto f = u - input + resonance * probe.output;
            const auto fPrime = 1.0f + resonance * bigGToTheFourth * probe.derivative;

            // fPrime is >= 1 for every non-negative resonance, since the saturation derivative is
            // in (0, 1] and G^4 in (0, 1) — so there is no division to guard here.
            u -= f / fPrime;
        }

        // Final pass commits the state.
        auto stageInput = u;

        for (auto stage = 0; stage < kNumStages; ++stage)
        {
            const auto saturated = fastTanh(drive * stageInput) * inverseDrive;
            const auto v = bigG * (saturated - state[static_cast<std::size_t>(stage)]);
            const auto y = v + state[static_cast<std::size_t>(stage)];

            state[static_cast<std::size_t>(stage)] = y + v;
            stageInput = y;
        }

        return stageInput;
    }

private:
    struct CascadeProbe
    {
        float output;
        float derivative; // product of the saturation derivatives at the four stage inputs
    };

    /** Runs the saturating cascade without committing state, returning stage four's output and
        the derivative product Newton needs. */
    [[nodiscard]] CascadeProbe evaluateCascade(float u) const noexcept
    {
        auto stageInput = u;
        auto derivative = 1.0f;

        for (auto stage = 0; stage < kNumStages; ++stage)
        {
            const auto t = fastTanh(drive * stageInput);
            const auto saturated = t * inverseDrive;

            // sat'(z) = 1 - tanh(drive*z)^2, already available from the forward pass.
            derivative *= 1.0f - t * t;

            const auto s = state[static_cast<std::size_t>(stage)];
            stageInput = bigG * (saturated - s) + s;
        }

        return { stageInput, derivative };
    }

    double sampleRate = 48000.0;
    float cutoffHz = 1000.0f;

    float bigG = 0.0f;            // g / (1 + g)
    float bigGToTheFourth = 0.0f; // G^4, the cascade's instantaneous gain

    float resonance = 0.0f; // raw k, 0..kMaxResonance
    float drive = 1.0f;
    float inverseDrive = 1.0f;
    // One, not two, and measured rather than guessed. Across four conditions — including
    // self-oscillation at maximum drive — one iteration lands within -139.2 dB of a four-iteration
    // reference, which is float round-off: the errors for one, two and three iterations are not
    // even monotonic (re-measured with fastTanh in the loop), so they are all converged and the differences
    // are ULP jitter. Zero iterations is -52.7 dB, which is real error. One iteration costs two cascade
    // evaluations per sample instead of three, so this is a third off the hot path for no audible change.
    // LadderFilterTests re-measures it and fails if one iteration ever stops being converged.
    int solverIterations = 1;

    std::array<float, kNumStages> state{};
};

} // namespace relic::dsp
