#include "Spectrum.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace relic::gui
{

namespace
{
/** Floor for the dB conversion: below anything the display shows. */
constexpr float kFloorDb = -160.0f;
} // namespace

Spectrum::Spectrum(int order)
    : window(static_cast<std::size_t>(1) << order)
    , buffer(window.size())
    , magnitudes(window.size() / 2 + 1)
{
    const auto n = window.size();
    float sum = 0.0f;

    for (std::size_t i = 0; i < n; ++i)
    {
        window[i] = 0.5f - 0.5f * std::cos(2.0f * std::numbers::pi_v<float> * static_cast<float>(i) /
                                           static_cast<float>(n));
        sum += window[i];
    }

    // A sine of amplitude A puts A/2 * sum(window) into its bin; scale so that reads as A.
    windowGain = 2.0f / sum;
}

void Spectrum::transform(std::vector<std::complex<float>>& data) noexcept
{
    const auto n = data.size();

    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        auto bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;

        if (i < j)
            std::swap(data[i], data[j]);
    }

    for (std::size_t length = 2; length <= n; length <<= 1)
    {
        const auto angle = -2.0f * std::numbers::pi_v<float> / static_cast<float>(length);
        const std::complex<float> step{ std::cos(angle), std::sin(angle) };

        for (std::size_t start = 0; start < n; start += length)
        {
            std::complex<float> w{ 1.0f, 0.0f };

            for (std::size_t k = 0; k < length / 2; ++k)
            {
                const auto even = data[start + k];
                const auto odd = data[start + k + length / 2] * w;
                data[start + k] = even + odd;
                data[start + k + length / 2] = even - odd;
                w *= step;
            }
        }
    }
}

std::span<const float> Spectrum::magnitudesDb(std::span<const float> input)
{
    const auto n = std::min(input.size(), window.size());

    for (std::size_t i = 0; i < window.size(); ++i)
        buffer[i] = { i < n ? input[i] * window[i] : 0.0f, 0.0f };

    transform(buffer);

    for (std::size_t bin = 0; bin < magnitudes.size(); ++bin)
    {
        const auto magnitude = std::abs(buffer[bin]) * windowGain;
        magnitudes[bin] = magnitude > 0.0f ? std::max(kFloorDb, 20.0f * std::log10(magnitude)) : kFloorDb;
    }

    return magnitudes;
}

} // namespace relic::gui
