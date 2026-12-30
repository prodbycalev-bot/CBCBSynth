#include "PlateReverbEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<EffectParam, PlateReverbEffect::kNumParams> kParams{ {
    { .name = "Pre-Delay",
      .range = ParamRange{ 0.0f, 250.0f, 0.5f, 0.0f },
      .defaultPlain = 10.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Size",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
    { .name = "Decay",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 55.0f,
      .unit = ParamUnit::Percent },
    { .name = "Damping",
      .range = ParamRange{ 1000.0f, 18000.0f, 0.4f, 0.0f },
      .defaultPlain = 6000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Bandwidth",
      .range = ParamRange{ 1000.0f, 20000.0f, 0.4f, 0.0f },
      .defaultPlain = 12000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Modulation",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 30.0f,
      .unit = ParamUnit::Percent },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 100.0f,
      .unit = ParamUnit::Percent },
    { .name = "Low Cut",
      .range = ParamRange{ 20.0f, 1000.0f, 0.4f, 0.0f },
      .defaultPlain = 40.0f,
      .unit = ParamUnit::Hertz },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "plateReverb",
    .displayName = "Plate",
    .category = "Reverb",
    .defaultMixPercent = 25.0f,
    .params = kParams,
};

// Dattorro 1997, figure 1 and table 2: lengths in samples at the paper's 29761 Hz.
constexpr float kPaperRate = 29761.0f;

constexpr std::array<float, 4> kDiffuserLengths{ 142.0f, 107.0f, 379.0f, 277.0f };
constexpr std::array<float, 4> kDiffuserGains{ 0.75f, 0.75f, 0.625f, 0.625f };

constexpr std::array<float, 2> kModulatedLengths{ 672.0f, 908.0f };
constexpr std::array<float, 2> kFirstDelayLengths{ 4453.0f, 4217.0f };
constexpr std::array<float, 2> kDecayDiffuserLengths{ 1800.0f, 2656.0f };
constexpr std::array<float, 2> kSecondDelayLengths{ 3720.0f, 3163.0f };

/** Decay diffusion 1 and 2. The first is negative in the tank, as the paper's figure draws it. */
constexpr float kModulatedGain = -0.7f;
constexpr float kDecayDiffuserGain = 0.5f;

/** The modulated allpasses' excursion at full Modulation (the paper's 16 samples) and rate. */
constexpr float kExcursion = 16.0f;
constexpr double kLfoHz = 1.0;

/** The paper's output gain. */
constexpr float kOutputGain = 0.6f;

/** Size's range of scale, and how fast a change of it glides. */
constexpr float kMinScale = 0.5f;
constexpr float kMaxScale = 1.5f;
constexpr float kSizeGlideMs = 120.0f;

/** One output tap: which line (0 first delay, 1 decay allpass, 2 second delay), which half, how
    far into it (paper samples), and its sign. Table 2 of the paper, left then right. */
struct Tap
{
    int line;
    int half;
    float position;
    float sign;
};

constexpr std::array<Tap, 7> kLeftTaps{ {
    { 0, 1, 266.0f, 1.0f },
    { 0, 1, 2974.0f, 1.0f },
    { 1, 1, 1913.0f, -1.0f },
    { 2, 1, 1996.0f, 1.0f },
    { 0, 0, 1990.0f, -1.0f },
    { 1, 0, 187.0f, -1.0f },
    { 2, 0, 1066.0f, -1.0f },
} };

constexpr std::array<Tap, 7> kRightTaps{ {
    { 0, 0, 353.0f, 1.0f },
    { 0, 0, 3627.0f, 1.0f },
    { 1, 0, 1228.0f, -1.0f },
    { 2, 0, 2673.0f, 1.0f },
    { 0, 1, 2111.0f, -1.0f },
    { 1, 1, 335.0f, -1.0f },
    { 2, 1, 121.0f, -1.0f },
} };

[[nodiscard]] float onePole(float hz, double sampleRate) noexcept
{
    return 1.0f - std::exp(-dsp::kTwoPi * hz / static_cast<float>(sampleRate));
}

[[nodiscard]] int capacity(float paperLength, float rateScale) noexcept
{
    // The modulated allpasses sweep up to twice the excursion (the LFO term is excursion x (1 + lfo)).
    return static_cast<int>(std::ceil((paperLength * kMaxScale + 2.0f * kExcursion) * rateScale)) + 8;
}

} // namespace

const EffectDescriptor& PlateReverbEffect::describe() noexcept
{
    return kDescriptor;
}

float PlateReverbEffect::decayGain(float decayPercent) noexcept
{
    // 0.2 to 0.97: from a short room to a tail of tens of seconds, stopping short of a tank that
    // would ring for ever.
    return 0.2f + 0.77f * std::clamp(decayPercent, 0.0f, 100.0f) * 0.01f;
}

void PlateReverbEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    rateScale = static_cast<float>(sampleRate) / kPaperRate;

    preDelay.prepare(static_cast<int>(std::ceil(0.26 * sampleRate)));

    for (std::size_t i = 0; i < diffusers.size(); ++i)
    {
        diffusers[i].line.prepare(capacity(kDiffuserLengths[i], rateScale));
        diffusers[i].length = kDiffuserLengths[i];
        diffusers[i].gain = kDiffuserGains[i];
    }

    for (std::size_t h = 0; h < 2; ++h)
    {
        modulated[h].line.prepare(capacity(kModulatedLengths[h], rateScale));
        modulated[h].length = kModulatedLengths[h];
        modulated[h].gain = kModulatedGain;
        firstDelay[h].line.prepare(capacity(kFirstDelayLengths[h], rateScale));
        firstDelay[h].length = kFirstDelayLengths[h];
        decayDiffuser[h].line.prepare(capacity(kDecayDiffuserLengths[h], rateScale));
        decayDiffuser[h].length = kDecayDiffuserLengths[h];
        decayDiffuser[h].gain = kDecayDiffuserGain;
        secondDelay[h].line.prepare(capacity(kSecondDelayLengths[h], rateScale));
        secondDelay[h].length = kSecondDelayLengths[h];
        lowCut[h].prepare(sampleRate);
        lowCut[h].setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    lowCutHz = 0.0f;
    reset();
}

void PlateReverbEffect::reset() noexcept
{
    preDelay.reset();
    bandwidthState = 0.0f;

    for (auto& d : diffusers)
        d.line.reset();

    for (std::size_t h = 0; h < 2; ++h)
    {
        modulated[h].line.reset();
        firstDelay[h].line.reset();
        decayDiffuser[h].line.reset();
        secondDelay[h].line.reset();
        lowCut[h].reset();
    }

    damping = {};
    lfoPhase = 0.0;
    scaleNow = -1.0f; // snaps to the first block's Size
}

float PlateReverbEffect::allpass(Allpass& a, float x, float scale, float extra) noexcept
{
    // read(d) is d samples before the latest push; this sample is not pushed yet, so a delay of
    // L is read(L - 1).
    const auto delayed = a.line.read(a.length * scale + extra - 1.0f);
    const auto v = x - a.gain * delayed;
    a.line.push(flushDenormal(v));
    return a.gain * v + delayed;
}

void PlateReverbEffect::process(std::span<const float> values,
                                const EffectContext& /*context*/,
                                std::span<float> left,
                                std::span<float> right) noexcept
{
    const auto n = std::min(left.size(), right.size());

    if (n == 0)
        return;

    if (std::abs(values[kLowCut] - lowCutHz) > 0.01f)
    {
        lowCutHz = values[kLowCut];
        for (auto& f : lowCut)
            f.setCutoff(lowCutHz);
    }

    const auto targetScale =
        rateScale * (kMinScale + (kMaxScale - kMinScale) * std::clamp(values[kSize], 0.0f, 100.0f) * 0.01f);

    if (scaleNow < 0.0f)
        scaleNow = targetScale;

    const auto sizeGlide = onePole(1000.0f / (dsp::kTwoPi * kSizeGlideMs), sampleRate);
    const auto decay = decayGain(values[kDecay]);
    const auto bandwidth =
        onePole(std::min(values[kBandwidth], 0.45f * static_cast<float>(sampleRate)), sampleRate);
    const auto damp = onePole(std::min(values[kDamping], 0.45f * static_cast<float>(sampleRate)), sampleRate);
    const auto excursion = kExcursion * rateScale * values[kModulation] * 0.01f;
    const auto preDelaySamples = values[kPreDelay] * 0.001f * static_cast<float>(sampleRate);
    const auto width = values[kWidth] * 0.01f;
    const auto lfoInc = kLfoHz / sampleRate;

    // The tank halves feed each other: each reads the other's output from the previous sample.
    const auto tankOut = [this](std::size_t h, float scale) noexcept
    { return secondDelay[h].line.read(secondDelay[h].length * scale - 1.0f); };

    const auto tap = [this](const Tap& t, float scale) noexcept
    {
        const auto h = static_cast<std::size_t>(t.half);
        const dsp::DelayLine* line = &secondDelay[h].line;
        if (t.line == 0)
            line = &firstDelay[h].line;
        else if (t.line == 1)
            line = &decayDiffuser[h].line;
        // Linear: these positions move only while Size glides, and a tap's top octave is lost in
        // the sum of fourteen of them.
        return t.sign * line->readLinear(t.position * scale);
    };

    for (std::size_t i = 0; i < n; ++i)
    {
        scaleNow += sizeGlide * (targetScale - scaleNow);
        const auto scale = scaleNow;

        // Pre-delay, bandwidth and input diffusion, on the mono sum.
        preDelay.push(0.5f * (left[i] + right[i]));
        const auto delayed = preDelay.read(preDelaySamples);
        bandwidthState = flushDenormal(bandwidthState + bandwidth * (delayed - bandwidthState));

        auto x = bandwidthState;
        for (auto& d : diffusers)
            x = allpass(d, x, scale);

        // The tank. Both halves take the other's last output before either is updated.
        const std::array<float, 2> feed{ decay * tankOut(1, scale), decay * tankOut(0, scale) };
        const auto lfo = std::sin(dsp::kTwoPi * static_cast<float>(lfoPhase));
        const std::array<float, 2> sweep{ excursion * (1.0f + lfo), excursion * (1.0f - lfo) };

        for (std::size_t h = 0; h < 2; ++h)
        {
            auto v = allpass(modulated[h], x + feed[h], scale, sweep[h]);

            firstDelay[h].line.push(v);
            v = firstDelay[h].line.read(firstDelay[h].length * scale);

            damping[h] = flushDenormal(damping[h] + damp * (v - damping[h]));
            v = allpass(decayDiffuser[h], decay * damping[h], scale);

            secondDelay[h].line.push(v);
        }

        lfoPhase += lfoInc;
        lfoPhase -= std::floor(lfoPhase);

        auto outL = 0.0f;
        auto outR = 0.0f;

        for (const auto& t : kLeftTaps)
            outL += tap(t, scale);

        for (const auto& t : kRightTaps)
            outR += tap(t, scale);

        outL *= kOutputGain;
        outR *= kOutputGain;

        // Width: mid kept, side scaled.
        const auto mid = 0.5f * (outL + outR);
        const auto side = 0.5f * (outL - outR) * width;

        left[i] = lowCut[0].processSample(mid + side).highpass;
        right[i] = lowCut[1].processSample(mid - side).highpass;
    }
}

RELIC_REGISTER_EFFECT(PlateReverbEffect)

} // namespace relic
