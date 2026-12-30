#include "VintageEqEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 2> kModeNames{ "Program", "Console" };
constexpr std::array<std::string_view, 4> kLowNames{ "20", "30", "60", "100" };
constexpr std::array<std::string_view, 7> kHighNames{ "3k", "4k", "5k", "8k", "10k", "12k", "16k" };
constexpr std::array<std::string_view, 3> kAttenNames{ "5k", "10k", "20k" };

constexpr std::array<EffectParam, VintageEqEffect::kNumParams> kParams{ {
    { .name = "Mode",
      .range = ParamRange::integral(0, 1),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kModeNames },
    { .name = "Low Freq",
      .range = ParamRange::integral(0, 3),
      .defaultPlain = 2.0f,
      .type = ParamType::Choice,
      .choices = kLowNames },
    { .name = "Low Boost",
      .range = ParamRange::linear(0.0f, 10.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Low Atten",
      .range = ParamRange::linear(0.0f, 10.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "High Freq",
      .range = ParamRange::integral(0, 6),
      .defaultPlain = 4.0f,
      .type = ParamType::Choice,
      .choices = kHighNames },
    { .name = "High Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
    { .name = "High Boost",
      .range = ParamRange::linear(0.0f, 10.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Atten Freq",
      .range = ParamRange::integral(0, 2),
      .defaultPlain = 1.0f,
      .type = ParamType::Choice,
      .choices = kAttenNames },
    { .name = "High Atten",
      .range = ParamRange::linear(0.0f, 10.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Low",
      .range = ParamRange::linear(-15.0f, 15.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Mid Freq",
      .range = ParamRange{ 200.0f, 8000.0f, 0.3f, 0.0f },
      .defaultPlain = 1000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Mid",
      .range = ParamRange::linear(-15.0f, 15.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Mid Q",
      .range = ParamRange{ 0.5f, 4.0f, 0.5f, 0.0f },
      .defaultPlain = 1.0f,
      .unit = ParamUnit::Ratio },
    { .name = "High",
      .range = ParamRange::linear(-15.0f, 15.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Output",
      .range = ParamRange::linear(-12.0f, 6.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "vintageEq",
    .displayName = "Vintage EQ",
    .category = "EQ",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** Low Boost's shelf Q: above 0.707 it overshoots, the bump just above the corner. */
constexpr float kLowBoostQ = 1.0f;

/** High Atten's shelf Q: Butterworth, no overshoot. */
constexpr float kShelfQ = 0.70710678f;

/** High Width: Q from sharp to broad. */
constexpr float kSharpQ = 3.0f;
constexpr float kBroadQ = 0.5f;

/** The output stage's headroom: c tanh(x / c). */
constexpr float kHeadroom = 1.9f;

/** No band's frequency goes above this share of the sample rate. */
constexpr float kMaxShare = 0.45f;

struct Rbj
{
    double cosW;
    double alpha;
    double a;
};

[[nodiscard]] Rbj rbj(float hz, float gainDb, float q, double sampleRate) noexcept
{
    const auto f = std::min(static_cast<double>(hz), kMaxShare * sampleRate);
    const auto w = 2.0 * std::numbers::pi * f / sampleRate;
    return { std::cos(w),
             std::sin(w) / (2.0 * static_cast<double>(q)),
             std::pow(10.0, static_cast<double>(gainDb) / 40.0) };
}

[[nodiscard]] VintageEqEffect::Coefficients
normalise(double b0, double b1, double b2, double a0, double a1, double a2) noexcept
{
    return { static_cast<float>(b0 / a0),
             static_cast<float>(b1 / a0),
             static_cast<float>(b2 / a0),
             static_cast<float>(a1 / a0),
             static_cast<float>(a2 / a0) };
}

} // namespace

const EffectDescriptor& VintageEqEffect::describe() noexcept
{
    return kDescriptor;
}

// The three second-order designs are R. Bristow-Johnson's "Cookbook formulae for audio EQ biquad
// filter coefficients" (shelves in their Q form).

VintageEqEffect::Coefficients VintageEqEffect::lowShelf(float hz, float gainDb, float q, double rate) noexcept
{
    const auto [c, alpha, a] = rbj(hz, gainDb, q, rate);
    const auto s = 2.0 * std::sqrt(a) * alpha;
    return normalise(a * ((a + 1.0) - (a - 1.0) * c + s),
                     2.0 * a * ((a - 1.0) - (a + 1.0) * c),
                     a * ((a + 1.0) - (a - 1.0) * c - s),
                     (a + 1.0) + (a - 1.0) * c + s,
                     -2.0 * ((a - 1.0) + (a + 1.0) * c),
                     (a + 1.0) + (a - 1.0) * c - s);
}

VintageEqEffect::Coefficients
VintageEqEffect::highShelf(float hz, float gainDb, float q, double rate) noexcept
{
    const auto [c, alpha, a] = rbj(hz, gainDb, q, rate);
    const auto s = 2.0 * std::sqrt(a) * alpha;
    return normalise(a * ((a + 1.0) + (a - 1.0) * c + s),
                     -2.0 * a * ((a - 1.0) + (a + 1.0) * c),
                     a * ((a + 1.0) + (a - 1.0) * c - s),
                     (a + 1.0) - (a - 1.0) * c + s,
                     2.0 * ((a - 1.0) - (a + 1.0) * c),
                     (a + 1.0) - (a - 1.0) * c - s);
}

VintageEqEffect::Coefficients VintageEqEffect::peak(float hz, float gainDb, float q, double rate) noexcept
{
    const auto [c, alpha, a] = rbj(hz, gainDb, q, rate);
    return normalise(1.0 + alpha * a, -2.0 * c, 1.0 - alpha * a, 1.0 + alpha / a, -2.0 * c, 1.0 - alpha / a);
}

VintageEqEffect::Coefficients
VintageEqEffect::firstOrderLowShelf(float hz, float gainDb, double rate) noexcept
{
    // H(s) = (s + G w) / (s + w): DC gain G, unity at high frequencies; bilinear, prewarped at hz.
    const auto f = std::min(static_cast<double>(hz), kMaxShare * rate);
    const auto k = std::tan(std::numbers::pi * f / rate);
    const auto g = std::pow(10.0, static_cast<double>(gainDb) / 20.0);
    return normalise(1.0 + g * k, g * k - 1.0, 0.0, 1.0 + k, k - 1.0, 0.0);
}

void VintageEqEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    designed = false;
    reset();
}

void VintageEqEffect::reset() noexcept
{
    for (auto& band : bands)
    {
        band.s1 = {};
        band.s2 = {};
    }
}

void VintageEqEffect::design(std::span<const float> values) noexcept
{
    const auto choice = [&values](int param, int last)
    {
        return static_cast<std::size_t>(
            std::clamp(static_cast<int>(values[static_cast<std::size_t>(param)]), 0, last));
    };

    if (values[kMode] < 0.5f)
    {
        const auto low = kLowFrequencies[choice(kLowFreq, 3)];
        const auto width = values[kHighWidth] * 0.01f;
        const auto highQ = kSharpQ * std::pow(kBroadQ / kSharpQ, width);
        bands[0].c = lowShelf(low, values[kLowBoost], kLowBoostQ, sampleRate);
        bands[1].c = firstOrderLowShelf(low * kAttenCornerRatio, -values[kLowAtten], sampleRate);
        bands[2].c = peak(kHighFrequencies[choice(kHighFreq, 6)], values[kHighBoost], highQ, sampleRate);
        bands[3].c =
            highShelf(kAttenFrequencies[choice(kAttenFreq, 2)], -values[kHighAtten], kShelfQ, sampleRate);
    }
    else
    {
        bands[0].c = lowShelf(kConsoleLowHz, values[kConsoleLow], kShelfQ, sampleRate);
        bands[1].c = peak(values[kMidFreq], values[kMidGain], values[kMidQ], sampleRate);
        bands[2].c = highShelf(kConsoleHighHz, values[kConsoleHigh], kShelfQ, sampleRate);
        bands[3].c = Coefficients{};
    }
}

void VintageEqEffect::process(std::span<const float> values,
                              const EffectContext& /*context*/,
                              std::span<float> left,
                              std::span<float> right) noexcept
{
    if (!designed || !std::equal(designedFor.begin(), designedFor.end(), values.begin()))
    {
        design(values);
        std::copy_n(values.begin(), designedFor.size(), designedFor.begin());
        designed = true;
    }

    const auto output = dsp::dbToGain(values[kOutput]);
    const auto n = std::min(left.size(), right.size());

    for (std::size_t ch = 0; ch < 2; ++ch)
    {
        auto data = ch == 0 ? left : right;

        for (std::size_t i = 0; i < n; ++i)
        {
            auto x = data[i];

            for (auto& band : bands)
            {
                const auto& c = band.c;
                const auto y = c.b0 * x + band.s1[ch];
                band.s1[ch] = flushDenormal(c.b1 * x - c.a1 * y + band.s2[ch]);
                band.s2[ch] = flushDenormal(c.b2 * x - c.a2 * y);
                x = y;
            }

            data[i] = output * kHeadroom * std::tanh(x / kHeadroom);
        }
    }
}

RELIC_REGISTER_EFFECT(VintageEqEffect)

} // namespace relic
