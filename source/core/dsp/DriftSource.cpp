#include "DriftSource.h"

namespace relic::dsp
{

void DriftSource::advance(int numSamples) noexcept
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

float DriftSource::value() const noexcept
{
    const auto t = static_cast<float>(static_cast<double>(position) / static_cast<double>(segmentSamples));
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

} // namespace relic::dsp
