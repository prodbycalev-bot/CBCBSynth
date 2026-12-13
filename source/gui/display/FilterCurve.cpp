#include "FilterCurve.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace relic::gui
{

namespace
{
/** Feedback at full resonance, just short of each model's self-oscillation point, so the peak is
    tall but finite. Thresholds: ladder and OTA k = 4 (LadderFilter.h, OtaCascadeFilter.h);
    Sallen-Key K = 3 (SallenKeyFilter.h). */
constexpr float kLadderMaxK = 3.85f;
constexpr float kSallenKeyMaxExtraGain = 1.9f; ///< K = 1 + this at full resonance
constexpr float kSvfMinQ = 0.5f;
constexpr float kSvfMaxQ = 12.0f;

constexpr float kFloorDb = -200.0f;
} // namespace

float filterMagnitudeDb(FilterModel model, float frequencyHz, float cutoffHz, float resonance) noexcept
{
    resonance = std::clamp(resonance, 0.0f, 1.0f);
    const std::complex<float> s{ 0.0f, frequencyHz / std::max(cutoffHz, 1.0f) };
    std::complex<float> h;

    switch (model)
    {
    case FilterModel::Ladder24:
    case FilterModel::Ota24:
    {
        // H(s) = 1 / ((1 + s)^4 + k): four identical one-pole stages with global feedback k.
        const auto k = kLadderMaxK * resonance;
        const auto stage = 1.0f + s;
        h = 1.0f / (stage * stage * stage * stage + k);
        break;
    }
    case FilterModel::Snarl12:
    {
        // H(s) = K / (1 + (3 - K)s + s^2): the unity-gain-buffered Sallen-Key with gain K.
        const auto gain = 1.0f + kSallenKeyMaxExtraGain * resonance;
        h = gain / (1.0f + (3.0f - gain) * s + s * s);
        break;
    }
    case FilterModel::Morph12:
    {
        // H(s) = 1 / (1 + s/Q + s^2): the state-variable low-pass output.
        const auto q = kSvfMinQ + (kSvfMaxQ - kSvfMinQ) * resonance * resonance;
        h = 1.0f / (1.0f + s / q + s * s);
        break;
    }
    }

    const auto magnitude = std::abs(h);
    return magnitude > 0.0f ? std::max(kFloorDb, 20.0f * std::log10(magnitude)) : kFloorDb;
}

} // namespace relic::gui
