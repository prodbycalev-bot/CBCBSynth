#include "HallEffect.h"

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

/** The longest Decay. A sustained full-scale tone builds up in proportion to the tail's length;
    at 10 s the rack's hardest test input peaks at 3.76 (measured at 44.1-192 kHz), under the
    rack's limit of 4, where 12 s reaches 4.17 and 20 s 4.82. Longer tails are the plate's job. */
constexpr float kMaxDecaySeconds = 10.0f;

constexpr std::array<EffectParam, HallEffect::kNumParams> kParams{ {
    { .name = "Pre-Delay",
      .range = ParamRange{ 0.0f, 200.0f, 0.5f, 0.0f },
      .defaultPlain = 20.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Size",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
    { .name = "Decay",
      .range = ParamRange{ 0.3f, kMaxDecaySeconds, 0.3f, 0.0f },
      .defaultPlain = 2.5f,
      .unit = ParamUnit::Seconds },
    { .name = "Damping",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 40.0f,
      .unit = ParamUnit::Percent },
    { .name = "Diffusion",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 70.0f,
      .unit = ParamUnit::Percent },
    { .name = "Modulation",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 30.0f,
      .unit = ParamUnit::Percent },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 100.0f,
      .unit = ParamUnit::Percent },
    { .name = "Low Cut",
      .range = ParamRange{ 20.0f, 1000.0f, 0.3f, 0.0f },
      .defaultPlain = 80.0f,
      .unit = ParamUnit::Hertz },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "hall",
    .displayName = "Hall",
    .category = "Reverb",
    .defaultMixPercent = 25.0f,
    .params = kParams,
};

/** Input diffusers, ms at Size 100 %; their gain is Diffusion x kMaxDiffusion. */
constexpr std::array<std::array<float, 4>, 2> kDiffuserMs{ { { 4.7f, 3.6f, 12.7f, 9.3f },
                                                             { 4.9f, 3.4f, 13.1f, 8.9f } } };
constexpr float kMaxDiffusion = 0.7f;

/** Damping 100 %: the T60 at kDampingRefHz is this share of Decay. */
constexpr float kMinHighShare = 0.1f;

/** Where Damping's decay applies: a fixed frequency, so the same setting sounds the same at every
    sample rate. Jot's original design matches the loss at Nyquist instead, which at 192 kHz leaves
    the whole audible band undamped. */
constexpr double kDampingRefHz = 8000.0;

/** Modulation: four lines swept by up to this many ms, at these rates. */
constexpr float kModMs = 0.6f;
constexpr std::array<double, 4> kModHz{ 0.31, 0.43, 0.57, 0.71 };

constexpr float kSizeGlideMs = 200.0f;
constexpr float kMaxPreDelayMs = 200.0f;

/** Output scaling: the eight lines' energy spread over two outputs. */
constexpr float kOutputGain = 0.35f;

/** The one-pole lowpass y = (1 - b) x + b y[n-1] with gain @p ratio at kDampingRefHz: from
    (1 - b)^2 = ratio^2 (1 - 2 b cos w + b^2), the root in [0, 1). */
[[nodiscard]] double dampingCoefficient(double ratio, double sampleRate) noexcept
{
    if (ratio >= 1.0)
        return 0.0;

    const auto c = std::cos(2.0 * std::numbers::pi * kDampingRefHz / sampleRate);
    const auto r2 = ratio * ratio;
    const auto a = 1.0 - r2;
    const auto half = 1.0 - r2 * c;
    return (half - std::sqrt(std::max(0.0, half * half - a * a))) / a;
}

[[nodiscard]] float sizeScale(float percent) noexcept
{
    return HallEffect::kMinSize + percent * 0.01f * (HallEffect::kMaxSize - HallEffect::kMinSize);
}

/** In-place fast Walsh-Hadamard transform of 8 values, scaled by 1/sqrt 8: orthogonal. */
void hadamard(std::array<float, HallEffect::kLines>& v) noexcept
{
    for (std::size_t h = 1; h < v.size(); h *= 2)
        for (std::size_t i = 0; i < v.size(); i += 2 * h)
            for (std::size_t j = i; j < i + h; ++j)
            {
                const auto a = v[j];
                const auto b = v[j + h];
                v[j] = a + b;
                v[j + h] = a - b;
            }

    constexpr float kScale = 0.35355339f; // 1 / sqrt 8
    for (auto& x : v)
        x *= kScale;
}

} // namespace

const EffectDescriptor& HallEffect::describe() noexcept
{
    return kDescriptor;
}

void HallEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    const auto msToSamples = sampleRate * 0.001;

    for (std::size_t l = 0; l < lines.size(); ++l)
        lines[l].delay.prepare(static_cast<int>(std::ceil((kLineMs[l] * kMaxSize + kModMs) * msToSamples)) +
                               8);

    for (std::size_t s = 0; s < 2; ++s)
    {
        for (std::size_t d = 0; d < 4; ++d)
        {
            diffusers[s][d].line.prepare(
                static_cast<int>(std::ceil(kDiffuserMs[s][d] * kMaxSize * msToSamples)) + 8);
            diffusers[s][d].length = kDiffuserMs[s][d];
        }

        preDelay[s].prepare(static_cast<int>(std::ceil(kMaxPreDelayMs * msToSamples)) + 4);
        lowCut[s].prepare(sampleRate);
        lowCut[s].setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    sizeGlide = static_cast<float>(-std::expm1(-1.0 / (static_cast<double>(kSizeGlideMs) * msToSamples)));
    lowCutHz = 0.0f;
    reset();
}

void HallEffect::reset() noexcept
{
    for (auto& line : lines)
    {
        line.delay.reset();
        line.damping = 0.0f;
    }

    for (auto& side : diffusers)
        for (auto& d : side)
            d.line.reset();

    for (std::size_t s = 0; s < 2; ++s)
    {
        preDelay[s].reset();
        lowCut[s].reset();
    }

    modPhase = {};
    sizeNow = -1.0f;
}

void HallEffect::process(std::span<const float> values,
                         const EffectContext& /*context*/,
                         std::span<float> left,
                         std::span<float> right) noexcept
{
    const auto rate = static_cast<float>(sampleRate);
    const auto msToSamples = rate * 0.001f;
    const auto sizeTarget = sizeScale(values[kSize]);
    const auto decay = values[kDecay];
    const auto highShare = 1.0f - values[kDamping] * 0.01f * (1.0f - kMinHighShare);
    const auto diffusion = values[kDiffusion] * 0.01f * kMaxDiffusion;
    const auto modSamples = values[kModulation] * 0.01f * kModMs * msToSamples;
    const auto width = values[kWidth] * 0.01f;
    const auto preDelaySamples = values[kPreDelay] * msToSamples;

    if (const auto hz = values[kLowCut]; std::abs(hz - lowCutHz) > 0.05f)
    {
        lowCutHz = hz;
        for (auto& filter : lowCut)
            filter.setCutoff(lowCutHz);
    }

    if (sizeNow < 0.0f)
        sizeNow = sizeTarget;

    // Size glides slowly, so the lines' gains are set once per block for the block's mean size;
    // across a block of 4096 at 48 kHz the size moves by under 0.1 %, and its gains by less.
    const auto n = std::min(left.size(), right.size());
    std::array<float, kLines> lowGain{};
    std::array<float, kLines> dampCoefficient{};

    for (std::size_t l = 0; l < lines.size(); ++l)
    {
        const auto lengthSeconds = static_cast<double>(kLineMs[l] * sizeNow) * 0.001;
        const auto g = std::pow(10.0, -3.0 * lengthSeconds / static_cast<double>(decay));
        const auto gHigh = std::pow(10.0, -3.0 * lengthSeconds / static_cast<double>(decay * highShare));
        // The damping lowpass has DC gain 1, so the line decays at Decay at low frequencies and at
        // Damping x Decay at kDampingRefHz.
        lowGain[l] = static_cast<float>(g);
        dampCoefficient[l] = static_cast<float>(dampingCoefficient(gHigh / g, sampleRate));
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        sizeNow += sizeGlide * (sizeTarget - sizeNow);

        std::array<float, 2> diffused{};
        for (std::size_t s = 0; s < 2; ++s)
        {
            auto x = s == 0 ? left[i] : right[i];
            preDelay[s].push(x);
            x = preDelaySamples > 0.0f ? preDelay[s].readLinear(preDelaySamples) : x;

            for (auto& d : diffusers[s])
            {
                // Schroeder allpass: v = x - g v[n-L]; y = g v + v[n-L].
                const auto delayed = d.line.readLinear(d.length * sizeNow * msToSamples);
                const auto v = x - diffusion * delayed;
                d.line.push(flushDenormal(v));
                x = diffusion * v + delayed;
            }

            diffused[s] = x;
        }

        std::array<float, kLines> taps{};
        for (std::size_t l = 0; l < lines.size(); ++l)
        {
            auto length = kLineMs[l] * sizeNow * msToSamples;
            if (l < modPhase.size())
                length += modSamples * std::sin(dsp::kTwoPi * static_cast<float>(modPhase[l]));

            auto& line = lines[l];
            const auto out = line.delay.read(length);
            line.damping =
                flushDenormal((1.0f - dampCoefficient[l]) * out + dampCoefficient[l] * line.damping);
            taps[l] = lowGain[l] * line.damping;
        }

        const auto outLeft = kOutputGain * (taps[0] - taps[2] + taps[4] - taps[6]);
        const auto outRight = kOutputGain * (taps[1] - taps[3] + taps[5] - taps[7]);

        hadamard(taps);
        for (std::size_t l = 0; l < lines.size(); ++l)
            lines[l].delay.push(taps[l] + (l < 4 ? diffused[0] : diffused[1]));

        for (std::size_t m = 0; m < modPhase.size(); ++m)
        {
            modPhase[m] += kModHz[m] / sampleRate;
            modPhase[m] -= std::floor(modPhase[m]);
        }

        const auto mid = 0.5f * (outLeft + outRight);
        left[i] = lowCut[0].processSample(mid + width * (outLeft - mid)).highpass;
        right[i] = lowCut[1].processSample(mid + width * (outRight - mid)).highpass;
    }
}

RELIC_REGISTER_EFFECT(HallEffect)

} // namespace relic
