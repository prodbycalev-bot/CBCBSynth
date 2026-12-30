#include "PhaserEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 4> kStageNames{ "4", "6", "8", "12" };
constexpr std::array<int, 4> kStageCounts{ 4, 6, 8, 12 };
constexpr std::array<std::string_view, 2> kVoicingNames{ "Classic", "Deep" };

constexpr std::array<EffectParam, PhaserEffect::kNumParams> kParams{ {
    { .name = "Stages",
      .range = ParamRange::integral(0, 3),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kStageNames },
    { .name = "Rate",
      .range = ParamRange{ 0.02f, 10.0f, 0.3f, 0.0f },
      .defaultPlain = 0.4f,
      .unit = ParamUnit::Hertz },
    { .name = "Depth",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 70.0f,
      .unit = ParamUnit::Percent },
    { .name = "Centre",
      .range = ParamRange{ 100.0f, 4000.0f, 0.35f, 0.0f },
      .defaultPlain = 700.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Feedback",
      .range = ParamRange::linear(-95.0f, 95.0f),
      .defaultPlain = 30.0f,
      .unit = ParamUnit::Percent },
    { .name = "Voicing",
      .range = ParamRange::integral(0, 1),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kVoicingNames },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "phaser",
    .displayName = "Phaser",
    .category = "Modulation",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** Sweep range at full Depth, in octaves each side of Centre: the Classic voicing's pedal swept
    about two octaves in all, the Deep's wider. A design choice per voicing, to be confirmed by
    listening (docs/DSP_NOTES/Effects.md). */
constexpr float kClassicOctaves = 1.0f;
constexpr float kDeepOctaves = 2.0f;

/** Classic's feedback is a fixed, gentle resistor in its original; here it scales the control. */
constexpr float kClassicFeedbackScale = 0.5f;

/** Highest stage frequency, as a fraction of the sample rate: keeps tan() well away from pi/2. */
constexpr float kMaxStageFraction = 0.45f;

} // namespace

const EffectDescriptor& PhaserEffect::describe() noexcept
{
    return kDescriptor;
}

float PhaserEffect::coefficientFor(float hz, double rate) noexcept
{
    const auto limited = std::clamp(hz, 1.0f, kMaxStageFraction * static_cast<float>(rate));
    const auto t = std::tan(dsp::kPi * limited / static_cast<float>(rate));
    return (t - 1.0f) / (t + 1.0f);
}

void PhaserEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void PhaserEffect::reset() noexcept
{
    sides = {};
    phase = 0.0;
}

void PhaserEffect::process(std::span<const float> values,
                           const EffectContext& /*context*/,
                           std::span<float> left,
                           std::span<float> right) noexcept
{
    const auto stages =
        kStageCounts[static_cast<std::size_t>(std::clamp(static_cast<int>(values[kStages]), 0, 3))];
    const auto deep = values[kVoicing] >= 0.5f;
    const auto octaves = (deep ? kDeepOctaves : kClassicOctaves) * values[kDepth] * 0.01f;
    const auto feedback = values[kFeedback] * 0.01f * (deep ? 1.0f : kClassicFeedbackScale);
    const auto centre = values[kCentre];
    const auto widthShift = 0.5 * static_cast<double>(values[kWidth]) * 0.01;
    const auto inc = static_cast<double>(values[kRate]) / sampleRate;
    const auto n = std::min(left.size(), right.size());

    for (std::size_t i = 0; i < n; ++i)
    {
        for (std::size_t s = 0; s < sides.size(); ++s)
        {
            auto& side = sides[s];
            const auto lfo = std::sin(dsp::kTwoPi * static_cast<float>(phase + (s == 1 ? widthShift : 0.0)));
            const auto a = coefficientFor(centre * std::exp2(octaves * lfo), sampleRate);
            auto& sample = s == 0 ? left[i] : right[i];

            auto x = sample + feedback * std::tanh(side.last);
            for (int k = 0; k < stages; ++k)
            {
                auto& z = side.state[static_cast<std::size_t>(k)];
                const auto y = flushDenormal(a * x + z);
                z = flushDenormal(x - a * y);
                x = y;
            }

            side.last = x;
            sample = 0.5f * (sample + x);
        }

        phase += inc;
        phase -= std::floor(phase);
    }
}

RELIC_REGISTER_EFFECT(PhaserEffect)

} // namespace relic
