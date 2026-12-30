#include "SpringReverbEffect.h"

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

constexpr std::array<EffectParam, SpringReverbEffect::kNumParams> kParams{ {
    { .name = "Drip",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 60.0f,
      .unit = ParamUnit::Percent },
    { .name = "Length",
      .range = ParamRange::linear(50.0f, 150.0f),
      .defaultPlain = 100.0f,
      .unit = ParamUnit::Percent },
    { .name = "Decay",
      .range = ParamRange{ 0.5f, 6.0f, 0.5f, 0.0f },
      .defaultPlain = 2.0f,
      .unit = ParamUnit::Seconds },
    { .name = "Tone",
      .range = ParamRange{ 1500.0f, 8000.0f, 0.5f, 0.0f },
      .defaultPlain = 4000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Shake",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 70.0f,
      .unit = ParamUnit::Percent },
    { .name = "Low Cut",
      .range = ParamRange{ 20.0f, 1000.0f, 0.3f, 0.0f },
      .defaultPlain = 150.0f,
      .unit = ParamUnit::Hertz },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "springReverb",
    .displayName = "Spring Reverb",
    .category = "Reverb",
    .defaultMixPercent = 30.0f,
    .params = kParams,
};

/** The loop gain is set for Decay at this frequency, where the chain's delay is counted into the
    loop time: the middle of the band a spring tank passes. */
constexpr double kDecayReferenceHz = 1000.0;

/** Each spring's share of the input, and the mix of the three into left and right: the third spring
    goes to both sides in opposite polarity, so Width 0 (the mean) leaves it out. */
constexpr float kInputGain = 0.5f;
constexpr float kSharedSpringGain = 0.6f;

/** Shake: the burst's level per 100 % of rise, and how fast it dies. */
constexpr float kShakeLevel = 0.6f;
constexpr float kShakeMs = 40.0f;

constexpr float kLengthGlideMs = 200.0f;

} // namespace

const EffectDescriptor& SpringReverbEffect::describe() noexcept
{
    return kDescriptor;
}

double SpringReverbEffect::chainDelaySamples(float coefficient, double hz, double rate) noexcept
{
    const auto a = static_cast<double>(coefficient);
    const auto w = 2.0 * std::numbers::pi * hz / rate;
    return static_cast<double>(kStages) * (1.0 - a * a) / (1.0 + 2.0 * a * std::cos(w) + a * a);
}

void SpringReverbEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    for (std::size_t s = 0; s < springs.size(); ++s)
    {
        auto& spring = springs[s];
        spring.transitSamples = kTransitMs[s] * 0.001f * static_cast<float>(sampleRate);
        spring.transit.prepare(
            static_cast<int>(std::ceil(spring.transitSamples * SpringReverbEffect::kMaxLength)) + 4);
        spring.tone.prepare(sampleRate);
        spring.tone.setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    for (auto& filter : lowCut)
    {
        filter.prepare(sampleRate);
        filter.setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    lengthGlide =
        static_cast<float>(-std::expm1(-1.0 / (static_cast<double>(kLengthGlideMs) * 0.001 * sampleRate)));
    shakeDecay = static_cast<float>(std::exp(-1.0 / (static_cast<double>(kShakeMs) * 0.001 * sampleRate)));
    toneHz = 0.0f;
    lowCutHz = 0.0f;
    reset();
}

void SpringReverbEffect::reset() noexcept
{
    for (auto& spring : springs)
    {
        spring.state = {};
        spring.transit.reset();
        spring.tone.reset();
        spring.last = 0.0f;
    }

    for (auto& filter : lowCut)
        filter.reset();

    lengthNow = -1.0f;
    lastShake = -1.0f;
    shakeEnvelope = 0.0f;
    noise = Rng{ 0x5b12a6ULL };
}

void SpringReverbEffect::process(std::span<const float> values,
                                 const EffectContext& /*context*/,
                                 std::span<float> left,
                                 std::span<float> right) noexcept
{
    const auto a = coefficientFor(values[kDrip]);
    const auto decaySeconds = static_cast<double>(values[kDecay]);
    const auto chain = chainDelaySamples(a, kDecayReferenceHz, sampleRate);
    const auto width = values[kWidth] * 0.01f;
    const auto lengthTarget = values[kLength] * 0.01f;

    if (lengthNow < 0.0f)
        lengthNow = lengthTarget;

    std::array<float, kSprings> loopGain{};
    for (std::size_t s = 0; s < springs.size(); ++s)
    {
        // Set for the target length: while Length glides, the decay follows a little behind.
        const auto transit =
            static_cast<double>(springs[s].transitSamples) * static_cast<double>(lengthTarget);
        const auto loopSeconds = (transit + chain) / sampleRate;
        loopGain[s] = static_cast<float>(std::pow(10.0, -3.0 * loopSeconds / decaySeconds));
    }

    if (const auto hz = std::min(values[kTone], 0.45f * static_cast<float>(sampleRate));
        std::abs(hz - toneHz) > 0.5f)
    {
        toneHz = hz;
        for (auto& spring : springs)
            spring.tone.setCutoff(toneHz);
    }

    if (const auto hz = values[kLowCut]; std::abs(hz - lowCutHz) > 0.05f)
    {
        lowCutHz = hz;
        for (auto& filter : lowCut)
            filter.setCutoff(lowCutHz);
    }

    // Shake: a rise since the last block kicks the tank; the first block sets the reference.
    if (lastShake < 0.0f)
        lastShake = values[kShake];
    if (const auto rise = values[kShake] - lastShake; rise > 0.0f)
        shakeEnvelope += rise * 0.01f * kShakeLevel;
    lastShake = values[kShake];

    const auto n = std::min(left.size(), right.size());

    for (std::size_t i = 0; i < n; ++i)
    {
        lengthNow += lengthGlide * (lengthTarget - lengthNow);
        const auto kick = shakeEnvelope * noise.nextBipolar();
        shakeEnvelope = flushDenormal(shakeEnvelope * shakeDecay);
        const auto in = kInputGain * 0.5f * (left[i] + right[i]) + kick;

        std::array<float, kSprings> out{};

        for (std::size_t s = 0; s < springs.size(); ++s)
        {
            auto& spring = springs[s];
            auto x = in + loopGain[s] * spring.last;

            for (auto& z : spring.state)
            {
                const auto y = flushDenormal(a * x + z);
                z = flushDenormal(x - a * y);
                x = y;
            }

            spring.transit.push(x);
            spring.last = flushDenormal(
                spring.tone.processLowpass(spring.transit.read(spring.transitSamples * lengthNow)));
            out[s] = spring.last;
        }

        const auto l = out[0] + kSharedSpringGain * out[2];
        const auto r = out[1] - kSharedSpringGain * out[2];
        const auto mid = 0.5f * (l + r);
        left[i] = lowCut[0].processSample(mid + width * (l - mid)).highpass;
        right[i] = lowCut[1].processSample(mid + width * (r - mid)).highpass;
    }
}

RELIC_REGISTER_EFFECT(SpringReverbEffect)

} // namespace relic
