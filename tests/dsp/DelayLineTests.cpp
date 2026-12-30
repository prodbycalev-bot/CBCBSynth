// Delay line tests: exact integer delays, Hermite accuracy on fractional ones, the first-sample
// fallback, and the clamp at the buffer's reach.

#include "core/dsp/DelayLine.h"
#include "core/dsp/DspMath.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace relic;
using Catch::Matchers::WithinAbs;

TEST_CASE("DelayLine: integer delays return the sample that many pushes ago", "[delay]")
{
    dsp::DelayLine line;
    line.prepare(100);

    for (int n = 1; n <= 300; ++n)
        line.push(static_cast<float>(n));

    // The latest push was 300.
    for (int d = 0; d <= 100; ++d)
    {
        CHECK(line.readInteger(d) == static_cast<float>(300 - d));
        CHECK(line.read(static_cast<float>(d)) == static_cast<float>(300 - d));
    }
}

TEST_CASE("DelayLine: fractional reads interpolate a band-limited signal accurately", "[delay]")
{
    // Hermite's error grows with frequency; at 1 kHz in 48 kHz (24 samples a cycle) it is well
    // under 1e-3 of full scale, and at 4 kHz it is still under 2 %.
    constexpr double kRate = 48000.0;

    struct Case
    {
        double hz;
        float tolerance;
    };

    for (const auto [hz, tolerance] : { Case{ 1000.0, 1.0e-3f }, Case{ 4000.0, 0.02f } })
    {
        dsp::DelayLine line;
        line.prepare(64);
        const auto w = 2.0 * std::numbers::pi * hz / kRate;

        float worst = 0.0f;

        for (int n = 0; n < 2000; ++n)
        {
            line.push(static_cast<float>(std::sin(w * n)));

            if (n < 64)
                continue;

            for (const auto d : { 1.25f, 10.37f, 33.5f, 47.9f })
            {
                const auto expected = static_cast<float>(std::sin(w * (n - static_cast<double>(d))));
                worst = std::max(worst, std::abs(line.read(d) - expected));
            }
        }

        INFO("hz " << hz << " worst error " << worst);
        CHECK(worst < tolerance);
    }
}

TEST_CASE("DelayLine: a delay under one sample is linear between the two newest samples", "[delay]")
{
    dsp::DelayLine line;
    line.prepare(8);
    line.push(2.0f);
    line.push(6.0f);

    CHECK_THAT(line.read(0.25f), WithinAbs(5.0, 1e-6));
    CHECK_THAT(line.read(0.5f), WithinAbs(4.0, 1e-6));
}

TEST_CASE("DelayLine: delays beyond the reach clamp, and reset clears", "[delay]")
{
    dsp::DelayLine line;
    line.prepare(10);

    for (int n = 1; n <= 50; ++n)
        line.push(static_cast<float>(n));

    CHECK(line.read(500.0f) == line.read(10.0f));
    CHECK(line.read(-3.0f) == 50.0f);
    CHECK(line.maxDelaySamples() == 10.0f);

    line.reset();
    for (int d = 0; d <= 10; ++d)
        CHECK(line.readInteger(d) == 0.0f);
}

TEST_CASE("DelayLine: linear reads are exact at whole samples and straight lines between them", "[delay]")
{
    dsp::DelayLine line;
    line.prepare(100);

    for (int n = 1; n <= 300; ++n)
        line.push(static_cast<float>(n * n));

    // The latest push was 300^2; d samples ago is (300 - d)^2.
    for (int d = 0; d < 100; ++d)
    {
        const auto at = [](int k) { return static_cast<float>((300 - k) * (300 - k)); };
        CHECK(line.readLinear(static_cast<float>(d)) == at(d));
        CHECK_THAT(line.readLinear(static_cast<float>(d) + 0.25f),
                   WithinAbs(0.75 * at(d) + 0.25 * at(d + 1), 1e-2));
    }

    // Beyond the reach it clamps, as read() does.
    CHECK(line.readLinear(1.0e6f) == line.readLinear(line.maxDelaySamples()));
    CHECK(line.readLinear(-5.0f) == line.readLinear(0.0f));
}

TEST_CASE("DelayLine: a linear read half a sample between is the expected cos(pi f / fs) lowpass", "[delay]")
{
    // Averaging two neighbours has gain cos(pi f / fs): 1 at DC, 0.7071 (-3 dB) at a quarter of
    // the sample rate. Hermite (read()) holds much more of the top octave; this is the cost the
    // plate's output taps accept (docs/PERFORMANCE.md "Effects").
    constexpr double kRate = 48000.0;

    for (const auto hz : { 1000.0, 6000.0, 12000.0 })
    {
        dsp::DelayLine line;
        line.prepare(64);
        const auto w = 2.0 * std::numbers::pi * hz / kRate;

        // Amplitude by correlation with sine and cosine over whole cycles (3840 samples is a whole
        // number of cycles of all three tones), not by the largest sample: at 12 kHz there are
        // only four samples a cycle, and none of them need land on a peak.
        constexpr int kSettle = 64;
        constexpr int kLength = 3840;
        double s = 0.0;
        double c = 0.0;

        for (int n = 0; n < kSettle + kLength; ++n)
        {
            line.push(static_cast<float>(std::sin(w * n)));
            if (n >= kSettle)
            {
                const auto y = static_cast<double>(line.readLinear(10.5f));
                s += y * std::sin(w * n);
                c += y * std::cos(w * n);
            }
        }

        const auto amplitude = 2.0 * std::hypot(s, c) / kLength;
        const auto expected = std::cos(std::numbers::pi * hz / kRate);
        INFO("hz " << hz << " amplitude " << amplitude << " expected " << expected);
        CHECK_THAT(amplitude, WithinAbs(expected, 1e-4));
    }
}
