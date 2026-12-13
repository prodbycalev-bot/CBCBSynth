#pragma once

#include "DspMath.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace relic::dsp
{

/** Buffered OTA cascade, two or four poles, with a separately saturating resonance path.
 *
 *  The other family of voltage-controlled lowpass: instead of a ladder of transistor rungs sharing
 *  one current source, a chain of transconductance amplifiers each buffered from the next. The
 *  arrangement behind a great many polysynth voice chips, and it does not sound like a ladder.
 *
 *  ## What makes it different from the ladder, concretely
 *
 *  1. **The stages are buffered.** Each section drives the next through a follower, so there is no
 *     inter-stage loading. Structurally the cascade is the same four one-poles; what differs is
 *     everything around them.
 *
 *  2. **The resonance path saturates on its own terms.** In a ladder the only nonlinearity is
 *     inside the rungs, so pushing resonance drives the same curve that shapes the signal. Here
 *     the feedback is taken through its own amplifier with its own limit, which is why an OTA
 *     filter's resonance does not collapse the passband the way a ladder's does as it is pushed:
 *     the limiter holds the feedback bounded while the signal path stays comparatively clean.
 *     `setFeedbackDrive` is that limit and it is independent of `setDrive`.
 *
 *  3. **The output tap is switchable, and the two taps behave qualitatively differently.** This is
 *     not a cosmetic option. With the feedback taken from the fourth pole, the four sections
 *     contribute -180 degrees at the cutoff and the loop self-oscillates once k reaches 4, exactly
 *     as a ladder does. With the feedback taken from the second pole it *cannot* oscillate at any
 *     resonance setting, and that is provable rather than observed:
 *
 *         closed loop:  1 + k * H^2 = 0,  H = 1 / (1 + s/wc)
 *                       (1 + s/wc)^2 = -k
 *                       1 + s/wc = +/- j*sqrt(k)
 *                       s = wc * (-1 +/- j*sqrt(k))
 *
 *     The real part is -wc for every k, so the poles never reach the imaginary axis. Expanding the
 *     same polynomial gives what the two-pole mode does instead:
 *
 *         s^2 + 2*wc*s + wc^2*(1 + k) = 0
 *         w0 = wc * sqrt(1 + k),   Q = sqrt(1 + k) / 2
 *
 *     so resonance raises Q only as the square root of k, and drags the corner upward by the same
 *     factor. A mild, slightly detuning resonance against the four-pole tap's scream. Both are
 *     measured in `OtaCascadeFilterTests`.
 *
 *  ## Resolving the loop
 *
 *  Same approach as `LadderFilter`, and for the same reason: feedback from the previous sample
 *  detunes the resonance and ties it to the sample rate. The exact linear ZDF solution seeds a
 *  Newton solve on the scalar loop variable, capped per audio-thread rule 5. The feedback limiter
 *  adds one term to the derivative:
 *
 *      F(u)  = u - x + satFb(k * C(u))
 *      F'(u) = 1 + k * satFb'(k * C(u)) * C'(u)
 *
 *  where `C` is the cascade up to the selected tap and `C'` is `G^n` times the product of the
 *  stage saturation derivatives, both of which the forward pass already computes.
 */
class OtaCascadeFilter
{
public:
    enum class Slope : int
    {
        TwoPole = 2,
        FourPole = 4
    };

    /** Four-pole resonance at which the loop reaches unity gain, derived the same way as the
        ladder's: four one-poles give -180 degrees and a magnitude of 1/4 at the cutoff. */
    static constexpr float kSelfOscillationResonance = 4.0f;

    /** The two-pole tap cannot self-oscillate at any k, so it is given a wider range: Q grows only
        as sqrt(1+k), and k = 15 reaches Q = 2, which is as resonant as a two-pole section usefully
        gets before the corner shift becomes the dominant effect. */
    static constexpr float kMaxResonanceFourPole = 4.5f;
    static constexpr float kMaxResonanceTwoPole = 15.0f;

    static constexpr float kMinDrive = 0.01f;
    static constexpr float kMaxDrive = 24.0f;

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

        const auto g = tptCoefficient(hz, sampleRate);
        bigG = g / (1.0f + g);

        const auto gSquared = bigG * bigG;
        cascadeGain = slope == Slope::TwoPole ? gSquared : gSquared * gSquared;
    }

    void setSlope(Slope newSlope) noexcept
    {
        slope = newSlope;

        // The resonance range differs between taps, so the normalised setting is re-applied rather
        // than the raw k carried across — otherwise switching tap would jump the resonance.
        setCutoff(cutoffHz);
        setResonance(normalisedResonance);
    }

    /** Resonance as a parameter expresses it, 0..1, mapped onto the range for the current tap. */
    void setResonance(float normalised) noexcept
    {
        normalisedResonance = std::clamp(normalised, 0.0f, 1.0f);
        resonance = normalisedResonance * maxResonance();
    }

    /** Saturation of the signal inside each stage: the OTA's own differential pair. */
    void setDrive(float newDrive) noexcept
    {
        drive = std::clamp(newDrive, kMinDrive, kMaxDrive);
        inverseDrive = 1.0f / drive;
    }

    /** Saturation of the resonance path alone. Independent of setDrive, which is the point of
        this filter: the feedback limiter is a separate amplifier in the circuit. */
    void setFeedbackDrive(float newDrive) noexcept
    {
        feedbackDrive = std::clamp(newDrive, kMinDrive, kMaxDrive);
        inverseFeedbackDrive = 1.0f / feedbackDrive;
    }

    void setSolverIterations(int iterations) noexcept
    {
        solverIterations = std::clamp(iterations, 0, kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff() const noexcept { return cutoffHz; }

    [[nodiscard]] Slope currentSlope() const noexcept { return slope; }

    [[nodiscard]] float resonanceRaw() const noexcept { return resonance; }

    [[nodiscard]] float currentDrive() const noexcept { return drive; }

    [[nodiscard]] float currentFeedbackDrive() const noexcept { return feedbackDrive; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    [[nodiscard]] float maxResonance() const noexcept
    {
        return slope == Slope::TwoPole ? kMaxResonanceTwoPole : kMaxResonanceFourPole;
    }

    [[nodiscard]] float processSample(float x) noexcept
    {
        const auto taps = numTaps();
        const auto oneMinusG = 1.0f - bigG;

        // Exact linear ZDF solution over the active taps, as the Newton starting point. The state
        // contributions are weighted by the remaining cascade gain, highest power first.
        auto stateSum = 0.0f;
        for (auto stage = 0; stage < taps; ++stage)
        {
            auto weight = 1.0f;
            for (auto remaining = stage + 1; remaining < taps; ++remaining)
                weight *= bigG;

            stateSum += weight * oneMinusG * state[static_cast<std::size_t>(stage)];
        }

        // Audio-thread rule 8: the four-pole tap is regenerative above k = 4, so the state is held
        // above the denormal floor by an injected DC rather than flushed. It belongs in the
        // equation the solver is given, not in the seed — see LadderFilter for why.
        const auto input = x + kAntiDenormalDc;

        const auto linearTap = (cascadeGain * input + stateSum) / (1.0f + resonance * cascadeGain);
        auto u = input - saturateFeedback(resonance * linearTap);

        for (auto iteration = 0; iteration < solverIterations; ++iteration)
        {
            const auto probe = evaluateCascade(u, taps);
            const auto scaled = resonance * probe.output;
            const auto limited = std::tanh(feedbackDrive * scaled);

            const auto f = u - input + limited * inverseFeedbackDrive;

            // d/du [ satFb(k*C(u)) ] = satFb'(k*C(u)) * k * C'(u), and satFb' is 1 - tanh^2 of the
            // same argument, which the line above already computed.
            const auto fPrime =
                1.0f + resonance * (1.0f - limited * limited) * cascadeGain * probe.derivative;

            u -= f / fPrime;
        }

        // Final pass commits the state.
        auto stageInput = u;

        for (auto stage = 0; stage < taps; ++stage)
        {
            const auto index = static_cast<std::size_t>(stage);
            const auto saturated = std::tanh(drive * stageInput) * inverseDrive;
            const auto v = bigG * (saturated - state[index]);
            const auto y = v + state[index];

            state[index] = y + v;
            stageInput = y;
        }

        // In two-pole mode the unused sections are parked rather than left holding whatever the
        // last four-pole block put there, so switching tap cannot produce a click from stale state.
        for (auto stage = taps; stage < kNumStages; ++stage)
            state[static_cast<std::size_t>(stage)] = 0.0f;

        return stageInput;
    }

private:
    struct CascadeProbe
    {
        float output;
        float derivative;
    };

    [[nodiscard]] int numTaps() const noexcept { return static_cast<int>(slope); }

    [[nodiscard]] float saturateFeedback(float z) const noexcept
    {
        return std::tanh(feedbackDrive * z) * inverseFeedbackDrive;
    }

    [[nodiscard]] CascadeProbe evaluateCascade(float u, int taps) const noexcept
    {
        auto stageInput = u;
        auto derivative = 1.0f;

        for (auto stage = 0; stage < taps; ++stage)
        {
            const auto t = std::tanh(drive * stageInput);
            derivative *= 1.0f - t * t;

            const auto s = state[static_cast<std::size_t>(stage)];
            stageInput = bigG * (t * inverseDrive - s) + s;
        }

        return { stageInput, derivative };
    }

    double sampleRate = 48000.0;
    float cutoffHz = 1000.0f;

    float bigG = 0.0f;
    float cascadeGain = 0.0f; // G^2 or G^4, depending on the tap

    Slope slope = Slope::FourPole;
    float normalisedResonance = 0.0f;
    float resonance = 0.0f;

    float drive = 1.0f;
    float inverseDrive = 1.0f;
    float feedbackDrive = 1.0f;
    float inverseFeedbackDrive = 1.0f;

    // One iteration, for the reason measured in LadderFilterTests and re-measured here: the linear
    // seed plus one Newton step is converged to float round-off.
    int solverIterations = 1;

    std::array<float, kNumStages> state{};
};

} // namespace relic::dsp
