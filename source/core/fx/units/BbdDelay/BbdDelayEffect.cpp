#include "BbdDelayEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 10> kSyncNames{ "Off",  "1/16", "1/8T", "1/8", "1/8D",
                                                       "1/4T", "1/4",  "1/4D", "1/2", "1/1" };

/** Each sync step's length in beats, index 0 unused (the tape delay's table). */
constexpr std::array<float, 10> kSyncBeats{ 0.0f,        0.25f, 1.0f / 3.0f, 0.5f, 0.75f,
                                            2.0f / 3.0f, 1.0f,  1.5f,        2.0f, 4.0f };

constexpr std::array<EffectParam, BbdDelayEffect::kNumParams> kParams{ {
    { .name = "Time",
      .range = ParamRange{ 20.0f, 600.0f, 0.5f, 0.0f },
      .defaultPlain = 300.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Sync",
      .range = ParamRange::integral(0, 9),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kSyncNames },
    { .name = "Feedback",
      .range = ParamRange::linear(0.0f, 110.0f),
      .defaultPlain = 45.0f,
      .unit = ParamUnit::Percent },
    { .name = "Low Cut",
      .range = ParamRange{ 20.0f, 2000.0f, 0.3f, 0.0f },
      .defaultPlain = 60.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Tone",
      .range = ParamRange{ 1000.0f, 20000.0f, 0.4f, 0.0f },
      .defaultPlain = 20000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Mod",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 20.0f,
      .unit = ParamUnit::Percent },
    { .name = "Noise",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 20.0f,
      .unit = ParamUnit::Percent },
    { .name = "Spread",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "bbdDelay",
    .displayName = "BBD Delay",
    .category = "Delay",
    .defaultMixPercent = 30.0f,
    .params = kParams,
};

/** The corner never goes above this share of the sample rate (the SVF's prewarp limit). */
constexpr float kMaxCornerShare = 0.45f;

/** Mod: a slow sine, sweeping the delay by up to this share of itself, a pitch wobble of about
    ±7 cents at 0.5 Hz on any delay (the share sets the pitch, whatever the time). */
constexpr double kModHz = 0.5;
constexpr float kModShare = 0.004f;

/** The loop's soft clip: tanh(d x) / d, linear at small signal, holding the loop at 1 / d. */
constexpr float kLoopDrive = 1.5f;

/** Hiss at full Noise, and the share left when the compander has nothing to track: as the
    chorus's (BbdChorusEffect). */
constexpr float kNoiseLevel = 0.003f;
constexpr float kNoiseFloorShare = 0.1f;
constexpr float kEnvelopeMs = 30.0f;

constexpr float kMaxSpreadMs = 30.0f;

/** The clock's glide when Time changes. */
constexpr float kGlideMs = 100.0f;

[[nodiscard]] float coefficient(float ms, double sampleRate) noexcept
{
    return static_cast<float>(-std::expm1(-1.0 / (static_cast<double>(ms) * 0.001 * sampleRate)));
}

} // namespace

const EffectDescriptor& BbdDelayEffect::describe() noexcept
{
    return kDescriptor;
}

float BbdDelayEffect::targetSeconds(std::span<const float> values, double bpm) noexcept
{
    const auto sync = static_cast<std::size_t>(std::clamp(static_cast<int>(values[kSync]), 0, 9));

    if (sync == 0)
        return values[kTime] * 0.001f;

    const auto beatSeconds = 60.0f / static_cast<float>(std::clamp(bpm, 20.0, 999.0));
    return std::clamp(kSyncBeats[sync] * beatSeconds, 0.02f, 0.6f);
}

void BbdDelayEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    const auto capacity =
        static_cast<int>(std::ceil((kMaxDelaySeconds + kMaxSpreadMs * 0.001f) * sampleRate)) + 8;

    for (auto& side : sides)
    {
        side.line.prepare(capacity);
        side.pre.prepare(sampleRate);
        side.post.prepare(sampleRate);
        side.pre.setQ(dsp::StateVariableFilter::kButterworthQ);
        side.post.setQ(dsp::StateVariableFilter::kButterworthQ);
        side.lowCut.prepare(sampleRate);
        side.tone.prepare(sampleRate);
        side.lowCut.setQ(dsp::StateVariableFilter::kButterworthQ);
        side.tone.setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    lowCutHz = 0.0f;
    toneHz = 0.0f;
    glide = coefficient(kGlideMs, sampleRate);
    reset();
}

void BbdDelayEffect::reset() noexcept
{
    for (auto& side : sides)
    {
        side.line.reset();
        side.pre.reset();
        side.post.reset();
        side.lowCut.reset();
        side.tone.reset();
        side.last = 0.0f;
    }

    delayNow = -1.0f;
    cutoffNow = 0.0f;
    modPhase = 0.0;
    envelope = 0.0f;
    noise = Rng{ 0xbbdde1a7ULL };
}

void BbdDelayEffect::process(std::span<const float> values,
                             const EffectContext& context,
                             std::span<float> left,
                             std::span<float> right) noexcept
{
    const auto target = targetSeconds(values, context.bpm);
    const auto feedback = values[kFeedback] * 0.01f;
    const auto modDepth = values[kMod] * 0.01f * kModShare;
    const auto noiseAmount = values[kNoise] * 0.01f * kNoiseLevel;
    const auto spreadSamples =
        values[kSpread] * 0.01f * kMaxSpreadMs * 0.001f * static_cast<float>(sampleRate);
    const auto rate = static_cast<float>(sampleRate);
    const auto maxCorner = kMaxCornerShare * rate;
    const auto envelopeCoefficient = coefficient(kEnvelopeMs, sampleRate);
    const auto modIncrement = kModHz / sampleRate;

    if (delayNow < 0.0f)
        delayNow = target;

    if (const auto hz = values[kLowCut]; std::abs(hz - lowCutHz) > 0.05f)
    {
        lowCutHz = hz;
        for (auto& side : sides)
            side.lowCut.setCutoff(lowCutHz);
    }

    if (const auto hz = std::min(values[kTone], maxCorner); std::abs(hz - toneHz) > 0.5f)
    {
        toneHz = hz;
        for (auto& side : sides)
            side.tone.setCutoff(toneHz);
    }

    const auto n = std::min(left.size(), right.size());

    for (std::size_t i = 0; i < n; ++i)
    {
        delayNow += glide * (target - delayNow);

        // The filters follow the clock; retuning an SVF costs a tan(), so only when it has moved.
        if (const auto corner = std::min(bandwidthHz(delayNow), maxCorner);
            std::abs(corner - cutoffNow) > 0.001f * cutoffNow)
        {
            cutoffNow = corner;
            for (auto& side : sides)
            {
                side.pre.setCutoff(cutoffNow);
                side.post.setCutoff(cutoffNow);
            }
        }

        const auto mod = 1.0f + modDepth * std::sin(dsp::kTwoPi * static_cast<float>(modPhase));
        modPhase += modIncrement;
        modPhase -= std::floor(modPhase);

        const auto in = 0.5f * (left[i] + right[i]);
        envelope += envelopeCoefficient * (std::abs(in) - envelope);
        envelope = flushDenormal(envelope);
        const auto hiss = noiseAmount * (kNoiseFloorShare + envelope);

        for (std::size_t s = 0; s < sides.size(); ++s)
        {
            auto& side = sides[s];
            auto& sample = s == 0 ? left[i] : right[i];
            const auto loop = std::tanh(kLoopDrive * side.last) / kLoopDrive;
            side.line.push(side.pre.processLowpass(sample + feedback * loop + hiss * noise.nextBipolar()));

            const auto delay = delayNow * mod * rate + (s == 1 ? spreadSamples : 0.0f);
            const auto chain = side.post.processLowpass(side.line.read(delay));
            side.last = flushDenormal(side.lowCut.processSample(side.tone.processLowpass(chain)).highpass);
            sample = side.last;
        }
    }
}

RELIC_REGISTER_EFFECT(BbdDelayEffect)

} // namespace relic
