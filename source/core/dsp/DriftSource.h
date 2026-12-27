#pragma once

#include "core/util/Rng.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace relic::dsp
{

/** One slow, smooth, seeded random wander, in -1..1.
 *
 *  A uniform cubic B-spline through control points drawn uniformly from -1..1, one new point per
 *  segment. That shape was chosen for three properties the drift needs and simpler choices lack:
 *
 *  - **Bounded.** A B-spline stays inside the hull of its control points, so the output never
 *    leaves -1..1 and a depth in cents is a hard ceiling, not a typical value. (Catmull-Rom and
 *    filtered gaussian noise both overshoot.)
 *  - **Smooth.** Continuous in value, slope and curvature, so the pitch never turns a corner.
 *  - **Predictable.** Its statistics follow from the basis functions alone, so the tests check
 *    measured numbers against derived ones rather than against themselves:
 *    RMS sqrt(151/945) = 0.3997; autocorrelation 0.840 at half a segment, 0.493 at one, 0.050 at
 *    two and exactly 0 from four on (tools/dsp/drift_bspline.py derives all of them).
 *
 *  **Rate.** `rateHz` is how often the wander crosses its centre going up, on average: one
 *  wander per 1/rate seconds. A B-spline of iid uniform points makes kUpCrossingsPerSegment such
 *  crossings per segment, so the segment is that many seconds over the rate.
 *
 *  **Time, not blocks.** The position is an integer count of samples, so the value at a given
 *  sample is the same however the host divides the stream into blocks: a golden render does not
 *  change with buffer size. The source advances with time, not with notes; nothing about it
 *  depends on whether a voice is sounding.
 *
 *  RT-safe after `prepare`: `advance` does no allocation, and its loop runs at most once per
 *  segment crossed, which is bounded by the block length.
 */
class DriftSource
{
public:
    /** Mean upward zero crossings per segment of a uniform cubic B-spline through iid points
        uniform on -1..1. Measured, not derived: the process is not gaussian, so Rice's formula
        (0.1877) is only approximate. 0.19522 +- 0.00014 over 2 million segments in
        tools/dsp/drift_bspline.py; the C++ test re-measures it. */
    static constexpr double kUpCrossingsPerSegment = 0.19522;

    /** Sets the segment length for a rate and sample rate. Keeps the seed and position. */
    void prepare(double sampleRate, float rateHz) noexcept
    {
        const auto rate = std::max(static_cast<double>(rateHz), 1.0e-6);
        const auto samples = kUpCrossingsPerSegment / rate * std::max(sampleRate, 1.0);
        segmentSamples = std::max<std::int64_t>(1, std::llround(samples));
        position = std::min(position, segmentSamples - 1);
    }

    /** Starts a fresh wander from this seed, at the beginning of a segment. */
    void seed(std::uint64_t newSeed) noexcept
    {
        rng = Rng{ newSeed };
        for (auto& point : points)
            point = rng.nextBipolar();
        position = 0;
    }

    /** Moves the wander on by @p numSamples. Negative counts are ignored. */
    void advance(int numSamples) noexcept
    {
        position += std::max(0, numSamples);
        while (position >= segmentSamples)
        {
            position -= segmentSamples;
            points[0] = points[1];
            points[1] = points[2];
            points[2] = points[3];
            points[3] = rng.nextBipolar();
        }
    }

    /** The wander now, in -1..1. */
    [[nodiscard]] float value() const noexcept
    {
        const auto t =
            static_cast<float>(static_cast<double>(position) / static_cast<double>(segmentSamples));
        const auto t2 = t * t;
        const auto t3 = t2 * t;
        const auto u = 1.0f - t;

        constexpr float kSixth = 1.0f / 6.0f;
        const auto b0 = u * u * u * kSixth;
        const auto b1 = (3.0f * t3 - 6.0f * t2 + 4.0f) * kSixth;
        const auto b2 = (-3.0f * t3 + 3.0f * t2 + 3.0f * t + 1.0f) * kSixth;
        const auto b3 = t3 * kSixth;

        return b0 * points[0] + b1 * points[1] + b2 * points[2] + b3 * points[3];
    }

    /** Samples per segment, for tests and for anyone sizing a control rate against it. */
    [[nodiscard]] std::int64_t segmentLength() const noexcept { return segmentSamples; }

private:
    Rng rng{ 0 };
    std::array<float, 4> points{};
    std::int64_t segmentSamples = 1;
    std::int64_t position = 0;
};

} // namespace relic::dsp
