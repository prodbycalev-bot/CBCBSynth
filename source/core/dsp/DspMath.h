#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

/** Small numeric helpers shared across the DSP library.

    Everything here is constexpr or a single expression, header-only and free of state, so it
    inlines into inner loops. Nothing here allocates, locks or throws.
*/
namespace relic::dsp
{

// ------------------------------------------------------------------------------------- constants

inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr float kTwoPi = 2.0f * kPi;
inline constexpr float kHalfPi = 0.5f * kPi;

/** Reference pitch. A4 = 440 Hz is the modern standard; engines that modelled a different
    reference express it as a tuning offset rather than by changing this. */
inline constexpr float kA4Hz = 440.0f;

/** MIDI note number of A4. Fixed by the MIDI specification. */
inline constexpr int kA4Note = 69;

/** Cents per octave, by definition. */
inline constexpr float kCentsPerOctave = 1200.0f;

/** Semitones per octave, by definition. */
inline constexpr float kSemitonesPerOctave = 12.0f;

// ------------------------------------------------------------------------------- pitch and gain

/** MIDI note (fractional allowed, so pitch modulation goes through here) to frequency in Hz. */
[[nodiscard]] inline float noteToHz(float midiNote) noexcept
{
    return kA4Hz * std::exp2((midiNote - static_cast<float>(kA4Note)) / kSemitonesPerOctave);
}

/** Inverse of noteToHz. Undefined for frequencies at or below zero. */
[[nodiscard]] inline float hzToNote(float hz) noexcept
{
    return static_cast<float>(kA4Note) + kSemitonesPerOctave * std::log2(hz / kA4Hz);
}

/** Multiplicative factor for a pitch offset in cents. */
[[nodiscard]] inline float centsToRatio(float cents) noexcept
{
    return std::exp2(cents / kCentsPerOctave);
}

/** Pitch difference between two frequencies, in cents. Used by the pitch-tracking tests. */
[[nodiscard]] inline float ratioToCents(float ratio) noexcept
{
    return kCentsPerOctave * std::log2(ratio);
}

/** Decibels to a linear amplitude factor. */
[[nodiscard]] inline float dbToGain(float db) noexcept
{
    return std::exp2(db * (1.0f / 6.020599913279624f)); // 20*log10(2) = 6.0206 dB per octave of gain
}

/** Linear amplitude to decibels. Values at or below `floorGain` report `floorDb`, so a silent
    buffer measures as a number rather than -inf. */
[[nodiscard]] inline float gainToDb(float gain, float floorDb = -200.0f) noexcept
{
    const auto magnitude = std::fabs(gain);
    const auto floorGain = std::exp2(floorDb * (1.0f / 6.020599913279624f));
    return magnitude <= floorGain ? floorDb : 6.020599913279624f * std::log2(magnitude);
}

// -------------------------------------------------------------------------------------- mapping

/** Linear interpolation. `t` is not clamped: callers that need clamping do it themselves, because
    most inner loops already know `t` is in range. */
[[nodiscard]] constexpr float lerp(float a, float b, float t) noexcept
{
    return a + (b - a) * t;
}

/** Cutoff frequency as a fraction of the sample rate, clamped below Nyquist.

    Every filter here needs this, and getting the clamp wrong is the usual cause of a filter that
    explodes under audio-rate modulation. The ceiling is a little under 0.5 because the bilinear
    and TPT prewarp both tend to infinity at Nyquist.
*/
[[nodiscard]] inline float normalisedCutoff(float cutoffHz, double sampleRate) noexcept
{
    constexpr float kMaxNormalised = 0.49f;
    constexpr float kMinNormalised = 1.0e-6f;

    const auto normalised = cutoffHz / static_cast<float>(sampleRate);
    return std::clamp(normalised, kMinNormalised, kMaxNormalised);
}

/** Input beyond which fastTanh() returns its value at the clamp, 0.99999936. */
inline constexpr float kFastTanhClamp = 7.0f;

/** fastTanh()'s coefficients, from tools/dsp/fit_tanh.py (clamp 7.0): tanh(x) ~ x * P(x^2) / Q(x^2)
    with P = 1 + kP1 y + kP2 y^2 + kP3 y^3 and Q likewise. Shared with the SIMD version in
    LadderFilterLanes.h so the two cannot drift apart. */
struct FastTanhFit
{
    static constexpr float kP1 = 0.12321694325920909f;
    static constexpr float kP2 = 0.0022926654027448558f;
    static constexpr float kP3 = 3.9937022007753586e-06f;
    static constexpr float kQ1 = 0.45654356557523468f;
    static constexpr float kQ2 = 0.021149834650238748f;
    static constexpr float kQ3 = 0.0001439357312289984f;
};

/** tanh(x) as an odd rational, cubic over cubic in x^2, for the nonlinear filters' inner loops.
 *
 *  Fitted by tools/dsp/fit_tanh.py to the smallest worst-case absolute error over [0, 7], with the
 *  slope at zero held at exactly 1. The fit's worst error is 1.03e-6. Measured in float against
 *  std::tanh in double (FastTanhTests): worst absolute error 1.30e-6 (-118 dB), relative error near
 *  zero 2.2e-7, exactly odd, and always below 1 in magnitude, so a saturator built on it cannot
 *  overshoot. The fit is monotonic; in float, rounding in the division makes it step back by up to
 *  4.8e-7 here and there, which nothing that uses it can hear or is disturbed by.
 *
 *  Why not std::tanh: in a ladder, eight tanh calls per sample run in series, each waiting for the
 *  last, so their latency is the filter's cost (docs/PERFORMANCE.md). This is six multiply-adds and
 *  one division with no branches, and it vectorises.
 *
 *  Not for the ADAA saturators: their antiderivatives are of tanh itself, and a different curve
 *  would break the identity they rely on.
 */
[[nodiscard]] inline float fastTanh(float x) noexcept
{
    const auto c = std::clamp(x, -kFastTanhClamp, kFastTanhClamp);
    const auto y = c * c;
    const auto p = 1.0f + y * (FastTanhFit::kP1 + y * (FastTanhFit::kP2 + y * FastTanhFit::kP3));
    const auto q = 1.0f + y * (FastTanhFit::kQ1 + y * (FastTanhFit::kQ2 + y * FastTanhFit::kQ3));
    return c * p / q;
}

/** Prewarped tangent for a TPT/ZDF one-pole: g = tan(pi * fc / fs).

    This is the `g` coefficient in Zavalishin's topology-preserving transform designs, and it is
    shared by every filter in the library so that "cutoff" means the same thing in all of them.
*/
[[nodiscard]] inline float tptCoefficient(float cutoffHz, double sampleRate) noexcept
{
    return std::tan(kPi * normalisedCutoff(cutoffHz, sampleRate));
}

} // namespace relic::dsp
