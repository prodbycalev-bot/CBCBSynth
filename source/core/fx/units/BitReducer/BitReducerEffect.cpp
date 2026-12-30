#include "BitReducerEffect.h"

#include "core/fx/EffectFactory.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 2> kModeNames{ "Linear", "Companded" };

constexpr std::array<EffectParam, BitReducerEffect::kNumParams> kParams{ {
    { .name = "Bits", .range = ParamRange::linear(1.0f, 24.0f), .defaultPlain = 12.0f },
    { .name = "Rate",
      .range = ParamRange{ 1000.0f, 48000.0f, 0.3f, 0.0f },
      .defaultPlain = 26040.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Mode",
      .range = ParamRange::integral(0, 1),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kModeNames },
    { .name = "Filter", .range = ParamRange::integral(0, 1), .defaultPlain = 0.0f, .type = ParamType::Bool },
    { .name = "Jitter",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "bitReducer",
    .displayName = "Bit Reducer",
    .category = "Distortion",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** mu-law constant of ITU-T G.711. */
constexpr float kMu = 255.0f;

/** The converter filters' corner as a share of the target rate: 0.45, leaving a tenth of the band
    for the 24 dB/oct slope, as a sampler's input filter does. */
constexpr float kFilterShare = 0.45f;

} // namespace

const EffectDescriptor& BitReducerEffect::describe() noexcept
{
    return kDescriptor;
}

float BitReducerEffect::quantise(float x, float bits, Mode mode) noexcept
{
    // Mid-tread: 2^(bits - 1) steps per unit, so 1 bit is three levels, -1, 0, +1.
    const auto steps = std::exp2(std::clamp(bits, 1.0f, 24.0f) - 1.0f);
    const auto clamped = std::clamp(x, -1.0f, 1.0f);

    if (mode == Mode::Linear)
        return std::round(clamped * steps) / steps;

    const auto magnitude = std::log1p(kMu * std::abs(clamped)) / std::log1p(kMu);
    const auto q = std::round(magnitude * steps) / steps;
    return std::copysign(std::expm1(q * std::log1p(kMu)) / kMu, clamped);
}

void BitReducerEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    for (auto& side : sides)
    {
        for (auto& f : side.antiAlias)
        {
            f.prepare(sampleRate);
            f.setQ(dsp::StateVariableFilter::kButterworthQ);
        }
        for (auto& f : side.reconstruction)
        {
            f.prepare(sampleRate);
            f.setQ(dsp::StateVariableFilter::kButterworthQ);
        }
    }
    filterHz = 0.0f;
    reset();
}

void BitReducerEffect::reset() noexcept
{
    for (auto& side : sides)
    {
        for (auto& f : side.antiAlias)
            f.reset();
        for (auto& f : side.reconstruction)
            f.reset();
        side.held = 0.0f;
    }
    jitterRng = Rng{ 0x5a3b1e };
    phase = 1.0;
    nextJitter = 0.0;
}

void BitReducerEffect::process(std::span<const float> values,
                               const EffectContext& /*context*/,
                               std::span<float> left,
                               std::span<float> right) noexcept
{
    const auto bits = values[kBits];
    const auto rate = std::min(static_cast<double>(values[kRate]), sampleRate);
    const auto mode = values[kMode] >= 0.5f ? Mode::Companded : Mode::Linear;
    const auto filtered = values[kFilter] >= 0.5f;
    const auto jitter = static_cast<double>(values[kJitter]) * 0.01 * 0.5;
    const auto increment = rate / sampleRate;

    if (const auto hz = static_cast<float>(rate) * kFilterShare; filtered && std::abs(hz - filterHz) > 0.5f)
    {
        filterHz = hz;
        for (auto& side : sides)
        {
            for (auto& f : side.antiAlias)
                f.setCutoff(filterHz);
            for (auto& f : side.reconstruction)
                f.setCutoff(filterHz);
        }
    }

    const auto n = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        std::array<float, 2> x{ left[i], right[i] };

        if (filtered)
            for (std::size_t s = 0; s < 2; ++s)
                for (auto& f : sides[s].antiAlias)
                    x[s] = f.processLowpass(x[s]);

        // Sample when the accumulator passes 1 plus this period's jitter: on average every
        // 1 / increment host samples, and exactly so with no jitter.
        phase += increment;
        if (phase >= 1.0 + nextJitter)
        {
            phase -= 1.0;
            nextJitter = jitter * static_cast<double>(jitterRng.nextBipolar());
            for (std::size_t s = 0; s < 2; ++s)
                sides[s].held = quantise(x[s], bits, mode);
        }

        std::array<float, 2> y{ sides[0].held, sides[1].held };
        if (filtered)
            for (std::size_t s = 0; s < 2; ++s)
                for (auto& f : sides[s].reconstruction)
                    y[s] = f.processLowpass(y[s]);

        left[i] = y[0];
        right[i] = y[1];
    }
}

RELIC_REGISTER_EFFECT(BitReducerEffect)

} // namespace relic
