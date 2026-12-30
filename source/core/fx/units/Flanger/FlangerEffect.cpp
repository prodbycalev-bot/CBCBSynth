#include "FlangerEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<EffectParam, FlangerEffect::kNumParams> kParams{ {
    { .name = "Rate",
      .range = ParamRange{ 0.02f, 10.0f, 0.3f, 0.0f },
      .defaultPlain = 0.25f,
      .unit = ParamUnit::Hertz },
    { .name = "Depth",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 60.0f,
      .unit = ParamUnit::Percent },
    { .name = "Manual",
      .range = ParamRange{ 0.1f, 10.0f, 0.4f, 0.0f },
      .defaultPlain = 2.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Feedback",
      .range = ParamRange::linear(-95.0f, 95.0f),
      .defaultPlain = 40.0f,
      .unit = ParamUnit::Percent },
    { .name = "Through Zero",
      .range = ParamRange::integral(0, 1),
      .defaultPlain = 0.0f,
      .type = ParamType::Bool },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "flanger",
    .displayName = "Flanger",
    .category = "Modulation",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** The longest delay: through-zero's sweep reaches twice the largest Manual. */
constexpr float kMaxDelayMs = 21.0f;

/** The sweep never goes below this, in samples, so the wet read stays one sample behind the write
    and the line's interpolator always has a sample on both sides. */
constexpr float kMinDelaySamples = 1.0f;

} // namespace

const EffectDescriptor& FlangerEffect::describe() noexcept
{
    return kDescriptor;
}

void FlangerEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    const auto length = static_cast<int>(std::ceil(kMaxDelayMs * 0.001 * sampleRate)) + 4;

    for (auto& side : sides)
    {
        side.wet.prepare(length);
        side.dry.prepare(length);
    }

    reset();
}

void FlangerEffect::reset() noexcept
{
    for (auto& side : sides)
    {
        side.wet.reset();
        side.dry.reset();
        side.last = 0.0f;
    }

    phase = 0.0;
}

void FlangerEffect::process(std::span<const float> values,
                            const EffectContext& /*context*/,
                            std::span<float> left,
                            std::span<float> right) noexcept
{
    const auto msToSamples = static_cast<float>(sampleRate) * 0.001f;
    const auto manual = values[kManual] * msToSamples;
    const auto depth = values[kDepth] * 0.01f;
    const auto feedback = values[kFeedback] * 0.01f;
    const auto throughZero = values[kThroughZero] >= 0.5f;
    const auto widthShift = 0.5 * static_cast<double>(values[kWidth]) * 0.01;
    const auto inc = static_cast<double>(values[kRate]) / sampleRate;
    const auto n = std::min(left.size(), right.size());

    for (std::size_t i = 0; i < n; ++i)
    {
        for (std::size_t s = 0; s < sides.size(); ++s)
        {
            auto& side = sides[s];
            auto& sample = s == 0 ? left[i] : right[i];
            const auto x = sample;

            // Triangle sweep from 0 to 1, as the flanger's classic linear-in-time sweep.
            const auto p = phase + (s == 1 ? widthShift : 0.0);
            const auto f = static_cast<float>(p - std::floor(p));
            const auto tri = f < 0.5f ? 2.0f * f : 2.0f - 2.0f * f;

            // Normal: the delay sweeps down from Manual by Depth. Through-zero: from Manual by
            // up to Manual either side, crossing the dry path's fixed Manual.
            const auto delay = throughZero ? manual * (1.0f + depth * (2.0f * tri - 1.0f))
                                           : manual * (1.0f - 0.9f * depth * tri);

            side.wet.push(x + feedback * std::tanh(side.last));
            side.dry.push(x);
            const auto wet = side.wet.read(std::max(delay, kMinDelaySamples));
            const auto dry = throughZero ? side.dry.read(std::max(manual, kMinDelaySamples)) : x;
            side.last = flushDenormal(wet);
            sample = 0.5f * (dry + wet);
        }

        phase += inc;
        phase -= std::floor(phase);
    }
}

RELIC_REGISTER_EFFECT(FlangerEffect)

} // namespace relic
