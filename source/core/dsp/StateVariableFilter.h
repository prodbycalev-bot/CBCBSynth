#pragma once

#include "DspMath.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic::dsp
{

/** Twelve-dB-per-octave state-variable filter, TPT, with all outputs available at once.
 *
 *  Two trapezoidal integrators with the loop resolved within the sample, in the form Zavalishin
 *  derives and Cytomic publishes as the optimised linear trapezoidal SVF. One evaluation produces
 *  lowpass, bandpass, highpass, notch, peak and allpass together, so a structure that needs more
 *  than one of them — the series highpass-then-lowpass pair this engine family wants — costs no
 *  extra filtering.
 *
 *  ## The structure
 *
 *      g  = tan(pi * fc / fs)          prewarped integrator gain
 *      k  = 1 / Q                      damping
 *      a1 = 1 / (1 + g * (g + k))
 *      a2 = g * a1
 *      a3 = g * a2
 *
 *      v3 = x - ic2eq
 *      v1 = a1 * ic1eq + a2 * v3
 *      v2 = ic2eq + a2 * ic1eq + a3 * v3
 *      ic1eq = 2 * v1 - ic1eq
 *      ic2eq = 2 * v2 - ic2eq
 *
 *  with `v1` the Q-scaled bandpass and `v2` the lowpass. Everything else is a linear combination of
 *  those two and the input, which is why they come free. The outputs then satisfy
 *
 *      lowpass + highpass + bandpass = input
 *
 *  exactly, which `StateVariableFilterTests` asserts sample by sample as the cheapest check that
 *  every coefficient in the update is right.
 *
 *  ## Why this one is linear
 *
 *  The transistor ladder saturates inside its feedback loop because that is where the original's
 *  character comes from, and resolving it needs a Newton solve. This filter has no nonlinearity at
 *  all: it is the clean 12 dB building block, and a saturating variant would mean inventing a
 *  curve before any engine's voicing has asked for one. When Dream80 needs its filters to colour,
 *  the decision gets made then, against something audible.
 *  TODO(phase-4): decide the saturation for the Dream80 filter pair; see ROADMAP RELIC-011.
 *
 *  Because it cannot self-oscillate — Q is finite, so the damping term is always positive — stored
 *  state can simply be flushed to keep denormals out, rather than needing the DC injection the
 *  ladder uses to let a self-oscillation restart from silence.
 */
class StateVariableFilter
{
public:
    /** Q bounds. The lower end is a critically damped response; the upper end rings for several
        seconds at a low cutoff, which is as far as a 12 dB section is useful before it stops
        behaving like a filter and starts behaving like a sine generator. */
    static constexpr float kMinQ = 0.5f;
    static constexpr float kMaxQ = 40.0f;

    /** Q of a maximally flat (Butterworth) second-order response, 1/sqrt(2). Normalised
        resonance maps onto Q exponentially, so this sits a little above the bottom of the range. */
    static constexpr float kButterworthQ = 0.70710678f;

    /** One evaluation's worth of outputs. The caller takes what it needs; the rest fold away.
     *
     *  There are two bandpass conventions and both are here, named, because conflating them is an
     *  easy and quiet mistake — the first version of this class returned one while its own test
     *  asserted the other, and the two agree only at Q = 1:
     *
     *    - `bandpass` peaks at unity for every Q, so raising resonance narrows the band without
     *      changing the level. This is what a filter's BP mode is normally expected to do.
     *    - `bandpassQ` is the raw integrator output and peaks at Q, which is what you want when
     *      the resonant boost itself is the point.
     *
     *  `bandpassQ` is `Q * bandpass`.
     */
    struct Outputs
    {
        float lowpass;
        float bandpass;  // peak gain 1, for any Q
        float bandpassQ; // peak gain Q
        float highpass;
        float notch;
        float peak;
        float allpass;
    };

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        setCutoff(cutoffHz);
        reset();
    }

    void reset() noexcept
    {
        ic1eq = 0.0f;
        ic2eq = 0.0f;
    }

    void setCutoff(float hz) noexcept
    {
        cutoffHz = hz;
        g = tptCoefficient(hz, sampleRate);
        updateCoefficients();
    }

    /** Resonance as a parameter expresses it, 0..1, mapped exponentially onto kMinQ..kMaxQ so the
        low end — where the audible change per unit of travel is largest — gets most of the knob. */
    void setResonance(float normalised) noexcept
    {
        const auto t = std::clamp(normalised, 0.0f, 1.0f);
        setQ(kMinQ * std::pow(kMaxQ / kMinQ, t));
    }

    void setQ(float newQ) noexcept
    {
        q = std::clamp(newQ, kMinQ, kMaxQ);
        k = 1.0f / q;
        updateCoefficients();
    }

    [[nodiscard]] float cutoff() const noexcept { return cutoffHz; }

    [[nodiscard]] float qFactor() const noexcept { return q; }

    [[nodiscard]] Outputs processSample(float x) noexcept
    {
        const auto v3 = x - ic2eq;
        const auto v1 = a1 * ic1eq + a2 * v3;
        const auto v2 = ic2eq + a2 * ic1eq + a3 * v3;

        ic1eq = flushDenormal(2.0f * v1 - ic1eq);
        ic2eq = flushDenormal(2.0f * v2 - ic2eq);

        const auto low = v2;
        const auto bandQ = v1;
        const auto band = k * v1; // unity peak gain: k = 1/Q cancels the integrator's Q scaling
        const auto high = x - band - low;

        // notch, peak and allpass are the three standard combinations of the same two states.
        return { low, band, bandQ, high, low + high, low - high, low + high - band };
    }

    /** Lowpass only, for a caller that wants one value and no struct. */
    [[nodiscard]] float processLowpass(float x) noexcept { return processSample(x).lowpass; }

private:
    void updateCoefficients() noexcept
    {
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    double sampleRate = 48000.0;
    float cutoffHz = 1000.0f;
    float q = kButterworthQ;
    float k = 1.0f / kButterworthQ;
    float g = 0.0f;

    float a1 = 1.0f;
    float a2 = 0.0f;
    float a3 = 0.0f;

    float ic1eq = 0.0f;
    float ic2eq = 0.0f;
};

} // namespace relic::dsp
