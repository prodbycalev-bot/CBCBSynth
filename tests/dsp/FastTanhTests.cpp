// fastTanh: the rational tanh the nonlinear filters use (DspMath.h, fitted by tools/dsp/fit_tanh.py).
//
// The filters' own tests check what the substitution does to their sound. These check the function
// itself against std::tanh in double precision, at the properties the filters rely on: a small
// absolute error, a smaller relative error near zero (the ladders divide by drive, down to 0.01),
// exact odd symmetry, monotonicity, a bound below 1, and a derivative the Newton solves can take
// as 1 - t^2.

#include "core/dsp/DspMath.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

using relic::dsp::fastTanh;

namespace
{

/** Every float in [-limit, limit] at this spacing; dense enough to find the worst case. */
constexpr int kSteps = 4'000'000;
constexpr float kLimit = 20.0f;

float sweepPoint(int i)
{
    return -kLimit + 2.0f * kLimit * static_cast<float>(i) / static_cast<float>(kSteps);
}

} // namespace

TEST_CASE("fastTanh is within 1.5e-6 of tanh everywhere", "[dsp][fasttanh]")
{
    double worst = 0.0;
    float worstAt = 0.0f;

    for (int i = 0; i <= kSteps; ++i)
    {
        const auto x = sweepPoint(i);
        const auto error = std::fabs(static_cast<double>(fastTanh(x)) - std::tanh(static_cast<double>(x)));
        if (error > worst)
        {
            worst = error;
            worstAt = x;
        }
    }

    WARN("fastTanh worst absolute error " << worst << " (" << 20.0 * std::log10(worst)
                                          << " dB) at x = " << worstAt);
    // The fit's own worst error is 1.03e-6 (tools/dsp/fit_tanh.py); evaluating it in float adds a few
    // units in the last place, measured at 1.30e-6 in all.
    CHECK(worst < 1.5e-6);
}

TEST_CASE("fastTanh is accurate relative to its value near zero", "[dsp][fasttanh]")
{
    // tanh(drive * z) / drive at drive 0.01 turns a relative error into the filter's linear-response
    // error, so this is the figure that keeps the ladders' frequency-response tests exact.
    double worst = 0.0;
    // Geometric steps from 1e-7 to 0.1, 0.1 % apart.
    constexpr int kRelativeSteps = 13'830;
    for (int i = 0; i < kRelativeSteps; ++i)
    {
        const auto x = static_cast<float>(1.0e-7 * std::pow(1.001, i));
        const auto exact = std::tanh(static_cast<double>(x));
        worst = std::max(worst, std::fabs(static_cast<double>(fastTanh(x)) - exact) / exact);
    }

    WARN("fastTanh worst relative error below 0.1: " << worst);
    // A few float ulps: the fit itself is 6.6e-8 here, the rest is float rounding (measured 2.17e-7).
    CHECK(worst < 4.0e-7);
    CHECK(fastTanh(0.0f) == 0.0f);
}

TEST_CASE("fastTanh is odd, bounded below 1, and monotonic to within rounding", "[dsp][fasttanh]")
{
    // The fit is monotonic; its float evaluation is not quite. Walking every float from 0 to 7.5 finds
    // backward steps of up to 4.8e-7 (8 ulps near x = 3.2), all from rounding in the division. The
    // filters take their slope from the value (1 - t^2), never from differences, so this cannot
    // disturb their solvers.
    auto previous = fastTanh(-kLimit);
    float largestBackwardStep = 0.0f;
    for (int i = 0; i <= kSteps; ++i)
    {
        const auto x = sweepPoint(i);
        const auto t = fastTanh(x);
        REQUIRE(fastTanh(-x) == -t);
        REQUIRE(std::fabs(t) < 1.0f);
        largestBackwardStep = std::max(largestBackwardStep, previous - t);
        previous = t;
    }

    WARN("fastTanh largest backward step on the sweep: " << largestBackwardStep);
    CHECK(largestBackwardStep < 5.0e-7f);

    const auto infinity = std::numeric_limits<float>::infinity();
    CHECK(fastTanh(infinity) == fastTanh(kLimit));
    CHECK(fastTanh(-infinity) == -fastTanh(kLimit));
}

TEST_CASE("1 - fastTanh^2 matches fastTanh's own slope", "[dsp][fasttanh]")
{
    // The Newton solves use 1 - t^2 as the derivative. For std::tanh that is exact; for the fit it is
    // the derivative of tanh, not of the fit, so measure how far apart they are. A small difference
    // only slows convergence a little; the filters' convergence tests check it still converges.
    double worst = 0.0;
    constexpr double kStep = 1.0e-3;
    constexpr int kSlopeSteps = 13'800;
    for (int i = 0; i < kSlopeSteps; ++i)
    {
        const auto x = -6.9 + 0.001 * static_cast<double>(i);
        const auto slope = (static_cast<double>(fastTanh(static_cast<float>(x + kStep))) -
                            static_cast<double>(fastTanh(static_cast<float>(x - kStep)))) /
                           (2.0 * kStep);
        const auto t = static_cast<double>(fastTanh(static_cast<float>(x)));
        worst = std::max(worst, std::fabs(slope - (1.0 - t * t)));
    }

    WARN("worst difference between fastTanh's slope and 1 - t^2: " << worst);
    // Measured 1.78e-4, which includes the finite-difference estimate's own error.
    CHECK(worst < 2.5e-4);
}
