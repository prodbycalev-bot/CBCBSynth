#include "DuckerEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<EffectParam, DuckerEffect::kNumParams> kParams{ {
    { .name = "Depth",
      .range = ParamRange::linear(0.0f, 48.0f),
      .defaultPlain = 18.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Attack",
      .range = ParamRange{ 0.1f, 50.0f, 0.4f, 0.0f },
      .defaultPlain = 2.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Hold",
      .range = ParamRange{ 0.0f, 500.0f, 0.5f, 0.0f },
      .defaultPlain = 30.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Release",
      .range = ParamRange{ 10.0f, 2000.0f, 0.3f, 0.0f },
      .defaultPlain = 200.0f,
      .unit = ParamUnit::Milliseconds },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "ducker",
    .displayName = "Ducker",
    .category = "Dynamics",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** Below this the release has finished: -Depth x 1e-5 dB is inaudible at any Depth. */
constexpr float kIdleLevel = 1.0e-5f;

} // namespace

const EffectDescriptor& DuckerEffect::describe() noexcept
{
    return kDescriptor;
}

void DuckerEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void DuckerEffect::reset() noexcept
{
    stage = Stage::Idle;
    level = 0.0f;
    attackFrom = 0.0f;
    attackElapsed = 0;
    holdLeft = 0;
}

void DuckerEffect::process(std::span<const float> values,
                           const EffectContext& context,
                           std::span<float> left,
                           std::span<float> right) noexcept
{
    const auto depthDb = values[kDepth];
    const auto attackSamples = std::max(1.0, static_cast<double>(values[kAttack]) * 0.001 * sampleRate);
    const auto holdSamples =
        static_cast<int>(std::lround(static_cast<double>(values[kHold]) * 0.001 * sampleRate));
    const auto releaseCoefficient =
        static_cast<float>(-std::expm1(-1.0 / (static_cast<double>(values[kRelease]) * 0.001 * sampleRate)));

    const auto n = std::min(left.size(), right.size());

    // The note-ons that fall in this chunk, ascending: skip those before it.
    std::size_t next = 0;
    while (next < context.noteOns.size() && context.noteOns[next] < context.blockOffset)
        ++next;

    for (std::size_t i = 0; i < n; ++i)
    {
        const auto position = context.blockOffset + static_cast<int>(i);
        while (next < context.noteOns.size() && context.noteOns[next] == position)
        {
            // Attack from wherever the envelope is, at the slope that takes 0 to 1 in Attack.
            stage = Stage::Attack;
            attackFrom = level;
            attackElapsed = 0;
            ++next;
        }

        switch (stage)
        {
        case Stage::Idle: break;
        case Stage::Attack:
            // From the count, not by adding a step each sample, so the timing is exact.
            ++attackElapsed;
            level = std::min(1.0f, attackFrom + static_cast<float>(attackElapsed / attackSamples));
            if (level >= 1.0f)
            {
                stage = Stage::Hold;
                holdLeft = holdSamples;
            }
            break;
        case Stage::Hold:
            if (holdLeft > 0)
            {
                --holdLeft;
                break;
            }
            stage = Stage::Release;
            [[fallthrough]];
        case Stage::Release:
            level = flushDenormal(level - releaseCoefficient * level);
            if (level < kIdleLevel)
            {
                level = 0.0f;
                stage = Stage::Idle;
            }
            break;
        }

        const auto gain = level > 0.0f ? dsp::dbToGain(-depthDb * level) : 1.0f;
        left[i] *= gain;
        right[i] *= gain;
    }
}

RELIC_REGISTER_EFFECT(DuckerEffect)

} // namespace relic
