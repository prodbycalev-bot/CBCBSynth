// Saturator and ADAA tests.
//
// ADAA is exact mathematics wrapped around a numerically awkward formula, so the tests check it
// against a reference that shares none of its arithmetic: direct numerical integration of the
// curve itself, split at the curve's corners so the quadrature is exact on every smooth piece.
//
//   first order    y = mean of f along the segment from x[n-1] to x[n]
//   second order   y = f averaged against the hat function with knots x[n-2], x[n-1], x[n]
//                      (Hermite-Genocchi: twice the second divided difference of F2)
//
// Neither reference subtracts antiderivatives, so neither suffers the cancellation the operators
// have to manage. The difference between them is the operators' error, and the tolerance in
// Saturator.h is the one that measured lowest.
//
// The rest is what ADAA is for and what it costs, each against a prediction: aliasing against the
// naive curve, the half- and one-sample latency, and the high-frequency droop of the two- and
// three-tap averages it reduces to where the curve is linear.

#include "DspTestUtils.h"

#include "core/dsp/Saturator.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{

// ------------------------------------------------------------------------------- quadrature

/** Eight-point Gauss-Legendre on [-1, 1]: exact for polynomials up to degree 15, so exact on every
    piece of the piecewise-polynomial curves once the pieces are split at their corners. */
constexpr std::array<double, 4> kGaussNodes{
    0.1834346424956498, 0.5255324099163290, 0.7966664774136267, 0.9602898564975363
};
constexpr std::array<double, 4> kGaussWeights{
    0.3626837833783620, 0.3137066458778873, 0.2223810344533745, 0.1012285362903763
};

/** Integral of `g` over [lo, hi] in `panels` equal panels. */
template<typename Fn>
double integrate(const Fn& g, double lo, double hi, int panels)
{
    const auto width = (hi - lo) / static_cast<double>(panels);
    double sum = 0.0;

    for (int p = 0; p < panels; ++p)
    {
        const auto centre = lo + (static_cast<double>(p) + 0.5) * width;
        const auto half = 0.5 * width;

        for (std::size_t i = 0; i < kGaussNodes.size(); ++i)
            sum += kGaussWeights[i] * half *
                   (g(centre - half * kGaussNodes[i]) + g(centre + half * kGaussNodes[i]));
    }

    return sum;
}

// --------------------------------------------------------------------- what the tests know

/** Where each curve has corners, and whether its pieces are polynomial. Test-side knowledge,
    written down independently of the curve's code so a wrong corner in either shows up. */
template<typename Curve>
struct CurveFacts;

template<>
struct CurveFacts<TanhCurve>
{
    static constexpr std::string_view kName = "tanh";
    static constexpr bool kPolynomialPieces = false;

    static std::vector<double> cornersBetween(double, double) { return {}; }
};

template<>
struct CurveFacts<ExponentialClipCurve>
{
    static constexpr std::string_view kName = "exponential clip";
    static constexpr bool kPolynomialPieces = false;

    /** Smooth except at 0, where the second derivative steps. */
    static std::vector<double> cornersBetween(double lo, double hi)
    {
        return lo < 0.0 && hi > 0.0 ? std::vector<double>{ 0.0 } : std::vector<double>{};
    }
};

template<>
struct CurveFacts<HardClipCurve>
{
    static constexpr std::string_view kName = "hard clip";
    static constexpr bool kPolynomialPieces = true;

    static std::vector<double> cornersBetween(double lo, double hi)
    {
        std::vector<double> corners;
        for (const auto corner : { -1.0, 1.0 })
            if (corner > lo && corner < hi)
                corners.push_back(corner);
        return corners;
    }
};

template<>
struct CurveFacts<TriangleFoldCurve>
{
    static constexpr std::string_view kName = "triangle fold";
    static constexpr bool kPolynomialPieces = true;

    /** Corners at every odd integer. */
    static std::vector<double> cornersBetween(double lo, double hi)
    {
        std::vector<double> corners;
        const auto first = static_cast<long>(std::floor((lo - 1.0) / 2.0));
        const auto last = static_cast<long>(std::ceil((hi - 1.0) / 2.0));
        for (auto i = first; i <= last; ++i)
        {
            const auto corner = 2.0 * static_cast<double>(i) + 1.0;
            if (corner > lo && corner < hi)
                corners.push_back(corner);
        }
        return corners;
    }
};

/** Panels per piece: one is exact for polynomial pieces; tanh gets enough that the quadrature
    error is far below anything measured. */
template<typename Curve>
int panelsFor(double length)
{
    if constexpr (CurveFacts<Curve>::kPolynomialPieces)
        return 1;
    else
        return std::clamp(static_cast<int>(std::ceil(std::abs(length) * 8.0)), 4, 8192);
}

/** Integral over t in [0, 1] of g(t) * fn(a + t (b - a)), split where a + t (b - a) crosses a
    corner of `Curve`. Parameterised over t so a tiny segment never divides by its own length. */
template<typename Curve, typename Fn, typename Weight>
double integrateAlong(const Fn& fn, const Weight& weight, double a, double b)
{
    const auto lo = std::min(a, b);
    const auto hi = std::max(a, b);

    std::vector<double> breaks{ 0.0, 1.0 };
    for (const auto corner : CurveFacts<Curve>::cornersBetween(lo, hi))
        breaks.push_back((corner - a) / (b - a));
    std::sort(breaks.begin(), breaks.end());

    double sum = 0.0;
    for (std::size_t i = 0; i + 1 < breaks.size(); ++i)
    {
        const auto t0 = breaks[i];
        const auto t1 = breaks[i + 1];
        if (t1 <= t0)
            continue;

        sum += integrate([&](double t) { return weight(t) * fn(a + t * (b - a)); },
                         t0,
                         t1,
                         panelsFor<Curve>((t1 - t0) * (b - a)));
    }

    return sum;
}

/** Mean of `fn` along the segment from a to b. */
template<typename Curve, typename Fn>
double meanAlong(const Fn& fn, double a, double b)
{
    if (a == b)
        return fn(a);

    return integrateAlong<Curve>(fn, [](double) { return 1.0; }, a, b);
}

/** Reference first-order ADAA output. */
template<typename Curve>
double referenceFirstOrder(double current, double previous)
{
    return meanAlong<Curve>([](double x) { return Curve::value(x); }, previous, current);
}

/** Reference second-order ADAA output: the curve averaged against the linear B-spline (hat) with
    knots at the three samples. The hat has unit area, rises linearly from the lowest knot to the
    middle one and falls to the highest. */
template<typename Curve>
double referenceSecondOrder(double x0, double x1, double x2)
{
    std::array<double, 3> knots{ x0, x1, x2 };
    std::sort(knots.begin(), knots.end());
    const auto p = knots[0];
    const auto q = knots[1];
    const auto r = knots[2];

    if (r == p)
        return Curve::value(p);

    const auto f = [](double x) { return Curve::value(x); };
    double sum = 0.0;

    if (q > p)
        sum += integrateAlong<Curve>(f, [p, q, r](double t) { return 2.0 * t * (q - p) / (r - p); }, p, q);
    if (r > q)
        sum += integrateAlong<Curve>(
            f, [q, r, p](double t) { return 2.0 * (1.0 - t) * (r - q) / (r - p); }, q, r);

    return sum;
}

// ---------------------------------------------------------------------------- input sets

/** The largest input the precision claims cover: 36 dB above the knee. */
constexpr double kMaxTestedInput = 64.0;

/** Input as the operators actually see it: a float, widened. */
double asFloatInput(double x)
{
    return static_cast<double>(static_cast<float>(std::clamp(x, -kMaxTestedInput, kMaxTestedInput)));
}

/** Centres chosen to sit on, just inside and just outside every kind of corner, in the linear
    region, and at high drive where the antiderivatives are largest. */
constexpr std::array<double, 15> kCentres{ 0.0, 1.0e-3, 0.3,  0.999999, 1.0,  1.000001, 1.7, 2.9999,
                                           3.0, 5.5,    10.0, 31.3,     63.9, -0.62,    -7.0 };

/** Spacings from one float ulp to whole periods of the folder, including values just either side
    of every candidate tolerance, where a fallback's error is largest. */
std::vector<double> spacingsAround(double centre)
{
    const auto c = static_cast<float>(centre);
    const auto ulp = static_cast<double>(std::nextafter(c, std::numeric_limits<float>::infinity()) - c);

    std::vector<double> spacings{ ulp, 3.0 * ulp };
    for (int exponent = -8; exponent <= 1; ++exponent)
        for (const auto multiple : { 0.9, 1.1, 3.0 })
            spacings.push_back(multiple * std::pow(10.0, exponent));
    return spacings;
}

/** Points where some curve has a corner: the hard clip's knees and the folder's odd integers, up
    to the top of the tested range. Segments straddling these are where the fallbacks err most. */
constexpr std::array<double, 6> kCorners{ 1.0, -1.0, 3.0, -3.0, 7.0, 63.0 };

struct Pair
{
    double current;
    double previous;
};

struct Triple
{
    double x0;
    double x1;
    double x2;
};

std::vector<Pair> testPairs()
{
    std::vector<Pair> pairs;
    for (const auto centre : kCentres)
        for (const auto h : spacingsAround(centre))
            for (const auto sign : { -1.0, 1.0 })
                pairs.push_back({ asFloatInput(centre + sign * h), asFloatInput(centre) });

    for (const auto corner : kCorners)
        for (const auto h : spacingsAround(corner))
        {
            pairs.push_back({ asFloatInput(corner + 0.5 * h), asFloatInput(corner - 0.5 * h) });
            pairs.push_back({ asFloatInput(corner - 0.5 * h), asFloatInput(corner + 0.5 * h) });
        }
    return pairs;
}

/** Monotonic runs, turning points (the case where x[n] and x[n-2] nearly coincide, at every peak
    of a slow signal), coincident samples, and all of those straddling a corner. */
std::vector<Triple> testTriples()
{
    std::vector<Triple> triples;
    for (const auto centre : kCentres)
    {
        const auto spacings = spacingsAround(centre);
        for (const auto h1 : spacings)
            for (const auto h2 : spacings)
                for (const auto s1 : { -1.0, 1.0 })
                    for (const auto s2 : { -1.0, 1.0 })
                    {
                        const auto x2 = asFloatInput(centre);
                        const auto x1 = asFloatInput(centre + s1 * h1);
                        const auto x0 = asFloatInput(centre + s1 * h1 + s2 * h2);
                        triples.push_back({ x0, x1, x2 });
                    }

        triples.push_back({ asFloatInput(centre), asFloatInput(centre), asFloatInput(centre) });
    }

    for (const auto corner : kCorners)
    {
        const auto spacings = spacingsAround(corner);
        for (const auto h1 : spacings)
            for (const auto h2 : spacings)
                for (const auto s : { -1.0, 1.0 })
                {
                    // Turning point on the far side of the corner, and a run across it.
                    triples.push_back({ asFloatInput(corner - s * 0.5 * h1),
                                        asFloatInput(corner + s * 0.5 * h2),
                                        asFloatInput(corner - s * 0.5 * h1 * 0.97) });
                    triples.push_back({ asFloatInput(corner + s * (0.5 * h1 + h2)),
                                        asFloatInput(corner + s * 0.5 * h1),
                                        asFloatInput(corner - s * 0.5 * h1) });
                }
    }
    return triples;
}

/** A test input with its reference output, computed once and reused for every tolerance. */
template<typename Input>
struct Case
{
    Input input;
    double reference;
};

template<typename Curve>
std::vector<Case<Pair>> firstOrderCases()
{
    std::vector<Case<Pair>> cases;
    for (const auto& pair : testPairs())
        cases.push_back({ pair, referenceFirstOrder<Curve>(pair.current, pair.previous) });
    return cases;
}

template<typename Curve>
std::vector<Case<Triple>> secondOrderCases()
{
    std::vector<Case<Triple>> cases;
    for (const auto& triple : testTriples())
        cases.push_back({ triple, referenceSecondOrder<Curve>(triple.x0, triple.x1, triple.x2) });
    return cases;
}

template<typename Curve>
double worstFirstOrderError(const std::vector<Case<Pair>>& cases, double tolerance)
{
    double worst = 0.0;
    for (const auto& [pair, reference] : cases)
    {
        const auto y = adaa::firstOrder<Curve>(pair.current,
                                               pair.previous,
                                               Curve::firstAntiderivative(pair.current),
                                               Curve::firstAntiderivative(pair.previous),
                                               tolerance);
        worst = std::max(worst, std::abs(y - reference));
    }
    return worst;
}

template<typename Curve>
double worstSecondOrderError(const std::vector<Case<Triple>>& cases, double tolerance)
{
    double worst = 0.0;
    for (const auto& [triple, reference] : cases)
    {
        const auto [x0, x1, x2] = triple;
        const auto f2x0 = Curve::secondAntiderivative(x0);
        const auto f2x1 = Curve::secondAntiderivative(x1);
        const auto f2x2 = Curve::secondAntiderivative(x2);
        const auto d01 = adaa::firstDividedDifference<Curve>(x0, x1, f2x0, f2x1, tolerance);
        const auto d12 = adaa::firstDividedDifference<Curve>(x1, x2, f2x1, f2x2, tolerance);
        const auto y = adaa::secondOrder<Curve>(x0, x1, x2, d01, d12, f2x1, tolerance);

        worst = std::max(worst, std::abs(y - reference));
    }
    return worst;
}

constexpr std::array<double, 13> kToleranceCandidates{ 1.0e-9, 1.0e-8, 3.0e-8, 1.0e-7, 3.0e-7, 1.0e-6, 3.0e-6,
                                                       1.0e-5, 3.0e-5, 1.0e-4, 3.0e-4, 1.0e-3, 1.0e-2 };

/** Points from -70 to 70, past the tested range, at a step that lands on no corner. */
constexpr int kSymmetryPoints = 10218;

double symmetryPoint(int i)
{
    return -70.0 + 140.0 * static_cast<double>(i) / static_cast<double>(kSymmetryPoints);
}

// ------------------------------------------------------------------------------- rendering

constexpr double kSampleRate = 48000.0;

/** A sine through a per-sample processor, steady state, one FFT's worth. */
template<typename Process>
std::vector<float> renderSine(double sampleRate, double hz, double amplitude, Process&& process)
{
    long n = 0;
    return renderSteady(32768,
                        256,
                        [&]
                        {
                            const auto phase =
                                2.0 * std::numbers::pi * hz * static_cast<double>(n++) / sampleRate;
                            return process(static_cast<float>(amplitude * std::sin(phase)));
                        });
}

template<typename Curve>
float naive(float x)
{
    return static_cast<float>(Curve::value(static_cast<double>(x)));
}

} // namespace

// ================================================================================= curves

TEMPLATE_TEST_CASE("Curves are bounded, odd, unit slope at the origin, and zero-anchored",
                   "[dsp][saturator]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    CHECK(TestType::value(0.0) == 0.0);
    CHECK(TestType::firstAntiderivative(0.0) == 0.0);

    // Slope at 0 by Richardson extrapolation of the symmetric difference, D(h) = (f(h) - f(-h)) / 2h.
    // For a curve smooth at 0 (tanh), D(h) = 1 + O(h^2); for one whose second derivative steps at
    // 0 (the exponential clip), D(h) = 1 - h/2 + O(h^2). 2 D(h/2) - D(h) cancels the h term in
    // both, so one tight tolerance holds for every curve.
    constexpr double kStep = 1.0e-6;
    const auto symmetric = [](double h) { return (TestType::value(h) - TestType::value(-h)) / (2.0 * h); };
    CHECK(std::abs(2.0 * symmetric(0.5 * kStep) - symmetric(kStep) - 1.0) < 1.0e-9);

    for (int i = 0; i <= kSymmetryPoints; ++i)
    {
        const auto x = symmetryPoint(i);
        const auto y = TestType::value(x);
        REQUIRE(std::abs(y) <= 1.0);

        // Exact for tanh and the clip; the folder's period reduction rounds differently for x and
        // -x, so it is held to rounding of the reduced input.
        const auto slack = 1.0e-13 * std::max(1.0, std::abs(x));
        REQUIRE(std::abs(TestType::value(-x) + y) <= slack);
        REQUIRE(std::abs(TestType::firstAntiderivative(-x) - TestType::firstAntiderivative(x)) <= slack);
    }
}

TEMPLATE_TEST_CASE("First antiderivative integrates the curve",
                   "[dsp][saturator]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    // F1(b) - F1(a) against the quadrature of f, over segments of every length and position.
    double worst = 0.0;
    for (const auto& [b, a] : testPairs())
    {
        const auto expected =
            (b - a) * meanAlong<TestType>([](double x) { return TestType::value(x); }, a, b);
        const auto actual = TestType::firstAntiderivative(b) - TestType::firstAntiderivative(a);
        const auto scale = std::max(1.0, std::abs(TestType::firstAntiderivative(b)));
        worst = std::max(worst, std::abs(actual - expected) / scale);
    }

    WARN(CurveFacts<TestType>::kName << ": worst relative error of F1 differences " << worst);
    CHECK(worst < 1.0e-13);
}

TEMPLATE_TEST_CASE("Second antiderivative integrates the first",
                   "[dsp][saturator]",
                   HardClipCurve,
                   TriangleFoldCurve)
{
    CHECK(TestType::secondAntiderivative(0.0) == 0.0);

    double worst = 0.0;
    for (const auto& [b, a] : testPairs())
    {
        const auto expected =
            (b - a) * meanAlong<TestType>([](double x) { return TestType::firstAntiderivative(x); }, a, b);
        const auto actual = TestType::secondAntiderivative(b) - TestType::secondAntiderivative(a);
        const auto scale = std::max(1.0, std::abs(TestType::secondAntiderivative(b)));
        worst = std::max(worst, std::abs(actual - expected) / scale);
    }

    WARN(CurveFacts<TestType>::kName << ": worst relative error of F2 differences " << worst);
    CHECK(worst < 1.0e-13);

    for (int i = 0; i <= kSymmetryPoints; ++i)
    {
        const auto x = symmetryPoint(i);
        REQUIRE(std::abs(TestType::secondAntiderivative(-x) + TestType::secondAntiderivative(x)) <=
                1.0e-13 * std::max(1.0, std::abs(TestType::secondAntiderivative(x))));
    }
}

// ========================================================================== tolerance sweep

TEST_CASE("Tolerance sweep: first order", "[dsp][saturator][precision]")
{
    // The quotient's rounding error falls as the spacing grows; the midpoint fallback's error
    // rises with it, fastest where a segment straddles a corner. Report the worst case across
    // every curve for each candidate tolerance.
    const auto tanhCases = firstOrderCases<TanhCurve>();
    const auto clipCases = firstOrderCases<HardClipCurve>();
    const auto foldCases = firstOrderCases<TriangleFoldCurve>();

    double chosenWorst = 0.0;
    double bestWorst = 1.0;

    for (const auto tolerance : kToleranceCandidates)
    {
        const auto tanh = worstFirstOrderError<TanhCurve>(tanhCases, tolerance);
        const auto clip = worstFirstOrderError<HardClipCurve>(clipCases, tolerance);
        const auto fold = worstFirstOrderError<TriangleFoldCurve>(foldCases, tolerance);
        const auto worst = std::max({ tanh, clip, fold });

        WARN("first order, tolerance " << tolerance << ": tanh " << tanh << ", clip " << clip << ", fold "
                                       << fold << " -> worst " << 20.0 * std::log10(std::max(worst, 1.0e-300))
                                       << " dB");

        bestWorst = std::min(bestWorst, worst);
        if (tolerance == FirstOrderAdaa<TanhCurve>::kTolerance)
            chosenWorst = worst;
    }

    // The chosen tolerance is within a factor of two of the best candidate, and the error is far
    // below anything a float output can represent at full scale.
    CHECK(chosenWorst <= 2.0 * bestWorst);
    CHECK(chosenWorst < 1.0e-7);
}

TEST_CASE("Tolerance sweep: second order", "[dsp][saturator][precision]")
{
    const auto clipCases = secondOrderCases<HardClipCurve>();
    const auto foldCases = secondOrderCases<TriangleFoldCurve>();

    double chosenWorst = 0.0;
    double bestWorst = 1.0;

    for (const auto tolerance : kToleranceCandidates)
    {
        const auto clip = worstSecondOrderError<HardClipCurve>(clipCases, tolerance);
        const auto fold = worstSecondOrderError<TriangleFoldCurve>(foldCases, tolerance);
        const auto worst = std::max(clip, fold);

        WARN("second order, tolerance " << tolerance << ": clip " << clip << ", fold " << fold << " -> worst "
                                        << 20.0 * std::log10(std::max(worst, 1.0e-300)) << " dB");

        bestWorst = std::min(bestWorst, worst);
        if (tolerance == SecondOrderAdaa<HardClipCurve>::kTolerance)
            chosenWorst = worst;
    }

    CHECK(chosenWorst <= 2.0 * bestWorst);
    CHECK(chosenWorst < 1.0e-5);
}

// ===================================================================== the operator classes

TEMPLATE_TEST_CASE("First-order operator tracks the reference sample by sample",
                   "[dsp][saturator]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    // A signal that does everything: slow drifts (tiny steps), jumps, holds, peaks and folds.
    FirstOrderAdaa<TestType> op;
    Rng rng{ 7 };

    double previous = 0.0;
    double worst = 0.0;
    double value = 0.0;

    for (int i = 0; i < 20000; ++i)
    {
        switch (i / 2000 % 4)
        {
        case 0: value += 0.5e-4 * static_cast<double>(rng.nextBipolar()); break;
        case 1: value = 8.0 * std::sin(0.01 * i); break;
        case 2: value = static_cast<double>(rng.nextBipolar()) * kMaxTestedInput; break;
        default: break; // hold
        }

        const auto input = static_cast<float>(asFloatInput(value));
        const auto y = static_cast<double>(op.processSample(input));
        worst = std::max(worst, std::abs(y - referenceFirstOrder<TestType>(input, previous)));
        previous = input;
    }

    // Float output rounding is the floor here: half an ulp of a value near 1 is 6e-8.
    WARN(CurveFacts<TestType>::kName << ": first-order operator worst error " << worst);
    CHECK(worst < 1.0e-7);
}

TEMPLATE_TEST_CASE("Second-order operator tracks the reference sample by sample",
                   "[dsp][saturator]",
                   HardClipCurve,
                   TriangleFoldCurve)
{
    SecondOrderAdaa<TestType> op;
    Rng rng{ 11 };

    double x1 = 0.0;
    double x2 = 0.0;
    double worst = 0.0;
    double value = 0.0;

    for (int i = 0; i < 20000; ++i)
    {
        switch (i / 2000 % 4)
        {
        case 0: value += 0.5e-4 * static_cast<double>(rng.nextBipolar()); break;
        case 1: value = 8.0 * std::sin(0.01 * i); break;
        case 2: value = static_cast<double>(rng.nextBipolar()) * kMaxTestedInput; break;
        default: break;
        }

        const auto input = static_cast<float>(asFloatInput(value));
        const auto y = static_cast<double>(op.processSample(input));
        worst = std::max(worst, std::abs(y - referenceSecondOrder<TestType>(input, x1, x2)));
        x2 = x1;
        x1 = input;
    }

    WARN(CurveFacts<TestType>::kName << ": second-order operator worst error " << worst);
    CHECK(worst < 1.0e-5);
}

TEMPLATE_TEST_CASE("A held input comes out as the curve's value, exactly",
                   "[dsp][saturator]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    for (const auto level : { -40.0f, -5.0f, -1.0f, -0.3f, 0.0f, 0.7f, 1.0f, 1.5f, 3.0f, 40.0f })
    {
        const auto expected = static_cast<float>(TestType::value(static_cast<double>(level)));

        FirstOrderAdaa<TestType> first;
        first.reset(level);
        CHECK(first.processSample(level) == expected);

        // From silence: the step takes one sample to pass through, then the output is exact.
        first.reset();
        (void)first.processSample(level);
        CHECK(first.processSample(level) == expected);

        if constexpr (SecondOrderAdaaCurve<TestType>)
        {
            SecondOrderAdaa<TestType> second;
            second.reset(level);
            CHECK(second.processSample(level) == expected);

            second.reset();
            (void)second.processSample(level);
            (void)second.processSample(level);
            CHECK(second.processSample(level) == expected);
        }
    }
}

TEST_CASE("In the linear region ADAA is a two- or three-tap average", "[dsp][saturator]")
{
    // Hard clip is the identity inside +/-1, so a small impulse shows the operators' own response:
    // half a sample of delay and one sample of delay, as Saturator.h states.
    FirstOrderAdaa<HardClipCurve> first;
    SecondOrderAdaa<HardClipCurve> second;

    const std::array<float, 4> impulse{ 0.75f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> firstOut{};
    std::array<float, 4> secondOut{};
    for (std::size_t i = 0; i < impulse.size(); ++i)
    {
        firstOut[i] = first.processSample(impulse[i]);
        secondOut[i] = second.processSample(impulse[i]);
    }

    CHECK(firstOut == std::array<float, 4>{ 0.375f, 0.375f, 0.0f, 0.0f });
    CHECK(secondOut == std::array<float, 4>{ 0.25f, 0.25f, 0.25f, 0.0f });

    CHECK(FirstOrderAdaa<HardClipCurve>::kLatencySamples == 0.5);
    CHECK(SecondOrderAdaa<HardClipCurve>::kLatencySamples == 1.0);
}

TEST_CASE("High-frequency droop matches the two- and three-tap averages", "[dsp][saturator]")
{
    // |H1| = cos(pi f / fs) and |H2| = |1 + 2 cos(2 pi f / fs)| / 3, measured with a sine small
    // enough to stay inside the hard clip's linear region.
    constexpr double kAmplitude = 0.5;

    for (const auto hz : { 1000.0, 5000.0, 10000.0, 15000.0, 20000.0 })
    {
        FirstOrderAdaa<HardClipCurve> first;
        SecondOrderAdaa<HardClipCurve> second;

        const auto firstOut =
            renderSine(kSampleRate, hz, kAmplitude, [&](float x) { return first.processSample(x); });
        const auto secondOut =
            renderSine(kSampleRate, hz, kAmplitude, [&](float x) { return second.processSample(x); });

        const auto w = 2.0 * std::numbers::pi * hz / kSampleRate;
        const auto predictedFirst = 20.0 * std::log10(std::cos(0.5 * w));
        const auto predictedSecond = 20.0 * std::log10(std::abs(1.0 + 2.0 * std::cos(w)) / 3.0);
        const auto reference = 20.0 * std::log10(kAmplitude);

        const auto measuredFirst = analyse(firstOut, kSampleRate).levelDbAt(hz) - reference;
        const auto measuredSecond = analyse(secondOut, kSampleRate).levelDbAt(hz) - reference;

        WARN(hz << " Hz: first order " << measuredFirst << " dB (predicted " << predictedFirst
                << "), second order " << measuredSecond << " dB (predicted " << predictedSecond << ")");
        CHECK(std::abs(measuredFirst - predictedFirst) < 0.01);
        CHECK(std::abs(measuredSecond - predictedSecond) < 0.01);
    }
}

// =============================================================================== aliasing

namespace
{
struct AliasRow
{
    float naive;
    float first;
    float second; // NaN where the curve has no second order
};

template<typename Curve>
AliasRow measureCurve(double sampleRate, double hz, double amplitude, double bandLimitHz)
{
    const auto alias = [&](const std::vector<float>& out)
    { return measureAliasing(analyse(out, sampleRate), hz, 4, 20.0, bandLimitHz).aliasToSignalDb; };

    AliasRow row{};
    row.naive = alias(renderSine(sampleRate, hz, amplitude, naive<Curve>));

    FirstOrderAdaa<Curve> first;
    row.first = alias(renderSine(sampleRate, hz, amplitude, [&](float x) { return first.processSample(x); }));

    row.second = std::numeric_limits<float>::quiet_NaN();
    if constexpr (SecondOrderAdaaCurve<Curve>)
    {
        SecondOrderAdaa<Curve> second;
        row.second =
            alias(renderSine(sampleRate, hz, amplitude, [&](float x) { return second.processSample(x); }));
    }

    return row;
}

/** Below this the naive curve's aliasing is lost in the instrument's own floor (-92 dB, see
    SpectrumHarnessTests), and there is nothing for ADAA to improve on that can be measured. */
constexpr float kMeasurableDb = -85.0f;

/** Minimum improvement asserted, in dB, each a few dB under the smallest measured across every
    curve and condition (docs/DSP_MEASUREMENTS.md has the full tables). At 1x: first order over
    naive 15.6 dB, second over first 5.8 dB. At 2x: 13.2 dB and 13.1 dB. */
constexpr float kFirstOrderGainAt1x = 12.0f;
constexpr float kSecondOrderGainAt1x = 4.0f;
constexpr float kFirstOrderGainAt2x = 10.0f;
constexpr float kSecondOrderGainAt2x = 10.0f;

struct AliasCondition
{
    double hz;
    double amplitude;
};

/** Two fundamentals — a midrange note and one whose low harmonics already sit high — at a drive
    that saturates moderately and one that saturates hard. Neither frequency divides the sample
    rate, so folded partials land between harmonics where the measurement can see them. */
constexpr std::array<AliasCondition, 4> kAliasConditions{
    { { 1319.1, 4.0 }, { 1319.1, 16.0 }, { 4111.7, 4.0 }, { 4111.7, 16.0 } }
};

template<typename Curve>
void checkAliasing(double sampleRate, double bandLimitHz, float minFirstGainDb, float minSecondGainDb)
{
    for (const auto& [hz, amplitude] : kAliasConditions)
    {
        const auto row = measureCurve<Curve>(sampleRate, hz, amplitude, bandLimitHz);

        WARN(CurveFacts<Curve>::kName << ", " << sampleRate / 1000.0 << " kHz, " << hz << " Hz x "
                                      << amplitude << ", below " << bandLimitHz / 1000.0 << " kHz: naive "
                                      << row.naive << ", first " << row.first << ", second " << row.second);

        if (row.naive > kMeasurableDb)
            CHECK(row.first < row.naive - minFirstGainDb);

        if constexpr (SecondOrderAdaaCurve<Curve>)
            if (row.first > kMeasurableDb)
                CHECK(row.second < row.first - minSecondGainDb);
    }
}
} // namespace

TEMPLATE_TEST_CASE("ADAA reduces aliasing at 1x",
                   "[dsp][saturator][aliasing]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    // Below 8 kHz, where folded partials are most audible, as for the oscillators.
    checkAliasing<TestType>(kSampleRate, 8000.0, kFirstOrderGainAt1x, kSecondOrderGainAt1x);
}

TEMPLATE_TEST_CASE("ADAA at 2x: aliasing that lands below 20 kHz",
                   "[dsp][saturator][aliasing]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    // Running at 96 kHz stands in for 2x oversampling: what folds back below 20 kHz here is what
    // the decimation filter cannot remove. The architecture's claim that ADAA lets the default
    // factor stay at 2x rests on these numbers.
    checkAliasing<TestType>(96000.0, 20000.0, kFirstOrderGainAt2x, kSecondOrderGainAt2x);
}

// ============================================================================ robustness

TEMPLATE_TEST_CASE("Output stays bounded and finite",
                   "[dsp][saturator]",
                   TanhCurve,
                   ExponentialClipCurve,
                   HardClipCurve,
                   TriangleFoldCurve)
{
    // ADAA is a weighted average of the curve, so its output can never leave the curve's range;
    // anything outside [-1, 1] would be rounding error made visible.
    FirstOrderAdaa<TestType> first;
    Rng rng{ 3 };

    float worst = 0.0f;
    for (int i = 0; i < 200000; ++i)
    {
        const auto x = static_cast<float>(static_cast<double>(rng.nextBipolar()) * kMaxTestedInput);
        worst = std::max(worst, std::abs(first.processSample(x)));
    }
    CHECK(worst <= 1.0f + 1.0e-6f);

    // Far outside the tested range the precision claims no longer hold, but the output must stay a
    // number: nothing in either formula can overflow a double from a float input.
    for (const auto x : { 1.0e6f, -1.0e6f, 3.0e38f, -3.0e38f, 0.0f, 3.0e38f, 3.0e38f })
        CHECK(std::isfinite(first.processSample(x)));

    if constexpr (SecondOrderAdaaCurve<TestType>)
    {
        SecondOrderAdaa<TestType> second;
        worst = 0.0f;
        for (int i = 0; i < 200000; ++i)
        {
            const auto x = static_cast<float>(static_cast<double>(rng.nextBipolar()) * kMaxTestedInput);
            worst = std::max(worst, std::abs(second.processSample(x)));
        }
        CHECK(worst <= 1.0f + 1.0e-5f);

        for (const auto x : { 1.0e6f, -1.0e6f, 3.0e38f, -3.0e38f, 0.0f, 3.0e38f, 3.0e38f })
            CHECK(std::isfinite(second.processSample(x)));
    }
}

TEST_CASE("Saturators are RT-safe", "[dsp][saturator][rt-safety]")
{
    FirstOrderAdaa<TanhCurve> tanh;
    FirstOrderAdaa<HardClipCurve> clip1;
    SecondOrderAdaa<HardClipCurve> clip2;
    SecondOrderAdaa<TriangleFoldCurve> fold2;

    std::vector<float> out(512);
    {
        const RtGuard::Scope scope;

        for (std::size_t i = 0; i < out.size(); ++i)
        {
            const auto x = 4.0f * std::sin(0.05f * static_cast<float>(i));
            out[i] = tanh.processSample(x) + clip1.processSample(x) + clip2.processSample(x) +
                     fold2.processSample(x);
        }

        tanh.reset();
        clip2.reset(0.5f);
    }

    CHECK(allFinite(out));
}
