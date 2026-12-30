#pragma once

#include <cmath>
#include <concepts>
#include <numbers>

/** Memoryless saturators with antiderivative anti-aliasing (ADAA).
 *
 *  ## The problem
 *
 *  A memoryless nonlinearity `y = f(x)` applied sample by sample creates harmonics, and at 1x
 *  nothing stops those above Nyquist folding back into the audio band as inharmonic tones.
 *  Oversampling pushes Nyquist up; ADAA attacks the cause instead.
 *
 *  ## First order
 *
 *  Treat the input as the straight line between consecutive samples and output the average of `f`
 *  along that line rather than `f` at its end:
 *
 *      y[n] = 1/(x[n] - x[n-1]) * integral from x[n-1] to x[n] of f(u) du
 *           = (F1(x[n]) - F1(x[n-1])) / (x[n] - x[n-1])            F1' = f
 *
 *  Averaging over the segment is a lowpass applied to `f`'s output before it is sampled, which is
 *  what suppresses the aliases. When consecutive samples nearly coincide, the quotient divides one
 *  tiny difference by another, so below a tolerance the operator uses `f` at the segment's
 *  midpoint, which is the limit the quotient tends to.
 *
 *  ## Second order
 *
 *  Twice the second divided difference of the second antiderivative (Bilbao, Esqueda, Parker and
 *  Välimäki, "Antiderivative antialiasing for memoryless nonlinearities", IEEE SPL 2017):
 *
 *      y[n] = 2 / (x[n] - x[n-2]) * ( D(x[n], x[n-1]) - D(x[n-1], x[n-2]) )
 *      D(a, b) = (F2(a) - F2(b)) / (a - b)                         F2' = F1
 *
 *  By the Hermite-Genocchi formula this is `f` averaged against the hat function whose knots are
 *  the three samples, which is how the tests check it without trusting `F2`. Its fallbacks for
 *  coincident samples are the limits of the same expression, in the paper's form.
 *
 *  ## What ADAA costs
 *
 *  Measured and asserted in `SaturatorTests.cpp`; the numbers are in `docs/DSP_MEASUREMENTS.md`.
 *
 *  - **Latency.** First order delays by half a sample, second order by one. A dry/wet mix around a
 *    saturator has to delay its dry path to match, or the two comb-filter at high frequencies.
 *  - **High-frequency droop.** In the region where `f` is linear, first order is the two-tap
 *    average `(x[n] + x[n-1]) / 2`, with response `cos(pi f / fs)`, and second order the three-tap
 *    average, with response `(1 + 2 cos(2 pi f / fs)) / 3`. At 1x that is a large loss near
 *    Nyquist, which is why ADAA is paired with 2x oversampling rather than replacing it
 *    (ARCHITECTURE §7).
 *  - **Precision.** Both formulas subtract nearly equal antiderivative values, so they run in
 *    `double` even though the audio is `float`. The tolerances below were chosen by measuring the
 *    worst error against direct numerical integration, not by convention.
 *
 *  ## What is not here
 *
 *  The saturation inside the filters' feedback loops (ladder, OTA, Sallen-Key) is not memoryless,
 *  and ADAA in this form does not apply to it: those are resolved by the filters' own Newton
 *  solves, and their aliasing is oversampling's job.
 *
 *  Diode and triode curves are deferred to the Drive effect (Phase 6). Unlike the three here, their
 *  shape is the circuit's — which diode, what series resistance, one diode or an antiparallel pair;
 *  which tube stage at what bias — and choosing it before the effect's voicing would be inventing
 *  character. Both fit the operators without change: the resistor-diode clipper's output and both
 *  its antiderivatives have closed forms in the Wright omega function, so it can take either
 *  order. See ROADMAP RELIC-017.
 *  TODO(phase-6): diode and triode curves, chosen with the Drive effect's voicing (RELIC-017).
 */
namespace relic::dsp
{

// -------------------------------------------------------------------------------------- curves

/** A memoryless curve that first-order ADAA can use: the curve and its first antiderivative.
 *
 *  Conventions every curve here follows, and `SaturatorTests` checks: unit slope at the origin,
 *  output bounded to [-1, 1], and antiderivatives that are zero at the origin. The constant of
 *  integration cancels in every divided difference, but the second-order fallback mixes `F1` and
 *  `F2` and is only correct when `F2' = F1` exactly, constants included.
 */
template<typename Curve>
concept AdaaCurve = requires(double x) {
    { Curve::value(x) } noexcept -> std::same_as<double>;
    { Curve::firstAntiderivative(x) } noexcept -> std::same_as<double>;
};

/** A curve that second-order ADAA can use: it also has a closed-form second antiderivative. */
template<typename Curve>
concept SecondOrderAdaaCurve = AdaaCurve<Curve> && requires(double x) {
    { Curve::secondAntiderivative(x) } noexcept -> std::same_as<double>;
};

/** Hyperbolic tangent: the symmetric soft clip of a differential transistor pair.
 *
 *      F1(x) = log(cosh(x)) = |x| + log1p(exp(-2|x|)) - log(2)
 *
 *  written in the second form because `cosh` overflows past |x| of about 710 and `log(cosh(x))`
 *  loses everything to rounding well before that.
 *
 *  No second antiderivative: integrating `log(cosh(x))` needs the dilogarithm, and evaluating that
 *  per sample costs more than the second order is likely to buy over first order plus 2x
 *  oversampling. The concept makes `SecondOrderAdaa<TanhCurve>` a compile error rather than a
 *  silent fallback.
 */
struct TanhCurve
{
    [[nodiscard]] static double value(double x) noexcept { return std::tanh(x); }

    [[nodiscard]] static double firstAntiderivative(double x) noexcept
    {
        const auto magnitude = std::abs(x);
        return magnitude + std::log1p(std::exp(-2.0 * magnitude)) - std::numbers::ln2;
    }
};

/** A diode pair's soft rail: exponential approach to +/-1.
 *
 *      f(x)  = sign(x) (1 - e^-|x|)
 *      F1(x) = |x| + e^-|x| - 1
 *
 *  A forward-biased diode's current grows exponentially with voltage, so a pair across the signal
 *  path clips with an exponential knee: softer than the hard rail, harder than tanh, which reaches
 *  its limit as e^-2|x| rather than e^-|x|. This is the shape, not a fitted model of one part; the
 *  circuit-specific curves (a chosen diode and resistor) are RELIC-017. Unit slope at the origin
 *  and bounded by 1, like the others. The second derivative steps at 0, a corner the tests know.
 */
struct ExponentialClipCurve
{
    [[nodiscard]] static double value(double x) noexcept
    {
        return std::copysign(-std::expm1(-std::abs(x)), x);
    }

    [[nodiscard]] static double firstAntiderivative(double x) noexcept
    {
        const auto magnitude = std::abs(x);
        return magnitude + std::expm1(-magnitude);
    }
};

/** Hard clip at +/-1: the ideal rail. Identity inside, constant outside.
 *
 *      F1(x) = x^2 / 2                     |x| <= 1
 *            = |x| - 1/2                   otherwise
 *
 *      F2(x) = x^3 / 6                     |x| <= 1
 *            = sign(x) (x^2/2 - |x|/2 + 1/6)   otherwise
 *
 *  The naive form is the worst case for aliasing — its derivative jumps at the knee, so its
 *  spectrum falls at only 12 dB per octave — which is what makes it the clearest test of ADAA.
 */
struct HardClipCurve
{
    [[nodiscard]] static double value(double x) noexcept { return std::fmax(-1.0, std::fmin(1.0, x)); }

    [[nodiscard]] static double firstAntiderivative(double x) noexcept
    {
        const auto magnitude = std::abs(x);
        return magnitude <= 1.0 ? 0.5 * x * x : magnitude - 0.5;
    }

    [[nodiscard]] static double secondAntiderivative(double x) noexcept
    {
        const auto magnitude = std::abs(x);
        if (magnitude <= 1.0)
            return x * x * x * (1.0 / 6.0);

        const auto outside = 0.5 * magnitude * magnitude - 0.5 * magnitude + 1.0 / 6.0;
        return std::copysign(outside, x);
    }
};

/** Triangle wavefolder: reflects the input back into [-1, 1] every time it reaches a rail.
 *
 *  Identity on [-1, 1], then slope -1 up to 3, then +1 again: a triangle wave of period 4 in the
 *  input. Drive sets how many times a signal folds. The smooth folders of the West Coast designs
 *  are built from stages like this one; which stages, and how they are shaped, is the Easel
 *  engine's decision, not this building block's.
 *
 *  With `r` the input reduced to one period, `r = mod(x + 1, 4) - 1` in [-1, 3):
 *
 *      f(x)  = r                       r <= 1
 *            = 2 - r                   otherwise
 *
 *      F1(x) = r^2 / 2                 r <= 1
 *            = 2r - r^2/2 - 1          otherwise           (periodic, mean 1/2)
 *
 *      F2(x) = x/2 + P(r)
 *      P(r)  = r^3/6 - r/2             r <= 1
 *            = r^2 - r^3/6 - 3r/2 + 1/3   otherwise         (periodic)
 *
 *  `F2` grows only linearly however hard the input is driven, because `F1` is periodic: its mean
 *  over a period is pulled out as the `x/2` term. That keeps the subtraction in the second-order
 *  formula well conditioned at high drive, where an antiderivative growing like x^2 would lose
 *  precision.
 */
struct TriangleFoldCurve
{
    [[nodiscard]] static double value(double x) noexcept
    {
        const auto r = reduce(x);
        return r <= 1.0 ? r : 2.0 - r;
    }

    [[nodiscard]] static double firstAntiderivative(double x) noexcept
    {
        const auto r = reduce(x);
        return r <= 1.0 ? 0.5 * r * r : 2.0 * r - 0.5 * r * r - 1.0;
    }

    [[nodiscard]] static double secondAntiderivative(double x) noexcept
    {
        const auto r = reduce(x);
        const auto r3 = r * r * r * (1.0 / 6.0);
        const auto periodic = r <= 1.0 ? r3 - 0.5 * r : r * r - r3 - 1.5 * r + 1.0 / 3.0;
        return 0.5 * x + periodic;
    }

private:
    static constexpr double kPeriod = 4.0;

    /** The input reduced to one period, in [-1, 3). */
    [[nodiscard]] static double reduce(double x) noexcept
    {
        const auto shifted = x + 1.0;
        return shifted - kPeriod * std::floor(shifted / kPeriod) - 1.0;
    }
};

// ------------------------------------------------------------------------------------ operators

/** The ADAA formulas as free functions, so the tests can sweep the tolerance and the operator
 *  classes cannot drift from what was measured. */
namespace adaa
{

/** First-order ADAA from `previous` to `current`, given the first antiderivative at both. */
template<AdaaCurve Curve>
[[nodiscard]] double firstOrder(double current,
                                double previous,
                                double integralCurrent,
                                double integralPrevious,
                                double tolerance) noexcept
{
    const auto delta = current - previous;
    if (std::abs(delta) > tolerance)
        return (integralCurrent - integralPrevious) / delta;

    return Curve::value(0.5 * (current + previous));
}

/** `(F2(a) - F2(b)) / (a - b)`, or its limit `F1` at the midpoint when `a` and `b` coincide. */
template<SecondOrderAdaaCurve Curve>
[[nodiscard]] double
firstDividedDifference(double a, double b, double f2a, double f2b, double tolerance) noexcept
{
    const auto delta = a - b;
    if (std::abs(delta) > tolerance)
        return (f2a - f2b) / delta;

    return Curve::firstAntiderivative(0.5 * (a + b));
}

/** Second-order ADAA over the samples `x0` (newest), `x1`, `x2` (oldest).
 *
 *  `d01` and `d12` are `firstDividedDifference` over (x0, x1) and (x1, x2); the operator keeps
 *  `d12` from the previous sample, so each sample costs one new divided difference. `f2x1` is
 *  `F2(x1)`, needed by the fallback.
 */
template<SecondOrderAdaaCurve Curve>
[[nodiscard]] double
secondOrder(double x0, double x1, double x2, double d01, double d12, double f2x1, double tolerance) noexcept
{
    const auto span = x0 - x2;
    if (std::abs(span) > tolerance)
        return 2.0 * (d01 - d12) / span;

    // x0 and x2 coincide: the hat function's outer knots merge. The limit of the divided
    // difference with a repeated knot, from the paper.
    const auto mid = 0.5 * (x0 + x2);
    const auto delta = mid - x1;
    if (std::abs(delta) > tolerance)
        return (2.0 / delta) *
               (Curve::firstAntiderivative(mid) + (f2x1 - Curve::secondAntiderivative(mid)) / delta);

    return Curve::value(0.5 * (mid + x1));
}

} // namespace adaa

/** First-order ADAA around a curve. Half a sample of latency.
 *
 *  One antiderivative evaluation per sample: the previous one is kept.
 */
template<AdaaCurve Curve>
class FirstOrderAdaa
{
public:
    /** Below this spacing between consecutive inputs the quotient is replaced by its limit.
     *
     *  Chosen by measurement (`SaturatorTests`, "Tolerance sweep: first order"). The quotient's
     *  rounding error grows as the spacing shrinks; the midpoint fallback's error grows as it
     *  widens, fastest for a segment straddling a corner. Because the input is a float, two
     *  different samples are never closer than one float ulp apart, so the quotient stays well
     *  conditioned down to far smaller spacings than a double input would allow, and the best
     *  tolerance is correspondingly small: worst error 1.9e-9 (-175 dB) over every curve, across
     *  inputs up to +/-64.
     */
    static constexpr double kTolerance = 1.0e-7;

    /** Group delay in samples, for whoever has to align a dry path with this one. */
    static constexpr double kLatencySamples = 0.5;

    FirstOrderAdaa() noexcept { reset(); }

    /** Forget the history, as if the input had been `input` forever. The next sample of that same
        value then comes out as exactly `f(input)`, with no start-up transient. */
    void reset(float input = 0.0f) noexcept
    {
        previous = static_cast<double>(input);
        integralPrevious = Curve::firstAntiderivative(previous);
    }

    [[nodiscard]] float processSample(float input) noexcept
    {
        const auto current = static_cast<double>(input);
        const auto integralCurrent = Curve::firstAntiderivative(current);

        const auto y =
            adaa::firstOrder<Curve>(current, previous, integralCurrent, integralPrevious, kTolerance);

        previous = current;
        integralPrevious = integralCurrent;
        return static_cast<float>(y);
    }

private:
    double previous = 0.0;
    double integralPrevious = 0.0;
};

/** Second-order ADAA around a curve. One sample of latency.
 *
 *  One second-antiderivative evaluation per sample in the common case; the first antiderivative
 *  and the curve itself are evaluated only on the fallback paths.
 */
template<SecondOrderAdaaCurve Curve>
class SecondOrderAdaa
{
public:
    /** As `FirstOrderAdaa::kTolerance`, measured separately ("Tolerance sweep: second order").
     *
     *  The second-order formula divides by the spacing twice, so rounding grows as its square
     *  shrinks, and the balance with the fallbacks' corner error sits far higher: worst error
     *  7.4e-6 (-103 dB) across inputs up to +/-64, on isolated samples where the input turns or
     *  holds within this distance of a corner. A tenth of this tolerance or ten times it are both
     *  at least 10 dB worse.
     */
    static constexpr double kTolerance = 3.0e-5;

    static constexpr double kLatencySamples = 1.0;

    SecondOrderAdaa() noexcept { reset(); }

    /** As `FirstOrderAdaa::reset`. */
    void reset(float input = 0.0f) noexcept
    {
        previous = static_cast<double>(input);
        previous2 = previous;
        f2Previous = Curve::secondAntiderivative(previous);
        dPrevious = Curve::firstAntiderivative(previous);
    }

    [[nodiscard]] float processSample(float input) noexcept
    {
        const auto current = static_cast<double>(input);
        const auto f2Current = Curve::secondAntiderivative(current);
        const auto dCurrent =
            adaa::firstDividedDifference<Curve>(current, previous, f2Current, f2Previous, kTolerance);

        const auto y = adaa::secondOrder<Curve>(
            current, previous, previous2, dCurrent, dPrevious, f2Previous, kTolerance);

        previous2 = previous;
        previous = current;
        f2Previous = f2Current;
        dPrevious = dCurrent;
        return static_cast<float>(y);
    }

private:
    double previous = 0.0;
    double previous2 = 0.0;
    double f2Previous = 0.0;
    double dPrevious = 0.0;
};

} // namespace relic::dsp
