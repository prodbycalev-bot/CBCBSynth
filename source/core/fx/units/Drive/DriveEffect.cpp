#include "DriveEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 5> kModeNames{ "Tube", "Tape", "Transistor", "Diode", "Fold" };

constexpr std::array<EffectParam, DriveEffect::kNumParams> kParams{ {
    { .name = "Mode",
      .range = ParamRange::integral(0, 4),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kModeNames },
    { .name = "Drive",
      .range = ParamRange::linear(0.0f, 36.0f),
      .defaultPlain = 12.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Bias",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
    { .name = "Tone",
      .range = ParamRange{ 1000.0f, 20000.0f, 0.4f, 0.0f },
      .defaultPlain = 12000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Level",
      .range = ParamRange::linear(-24.0f, 0.0f),
      .defaultPlain = -6.0f,
      .unit = ParamUnit::Decibels },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "drive",
    .displayName = "Drive",
    .category = "Distortion",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** Tube's own operating point: enough asymmetry for a clear second harmonic (the test measures
    it) without a large DC shift. A design choice, voiced by listening. */
constexpr float kTubeOperatingPoint = 0.3f;

/** Bias at 100 %: the operating point it adds. Kept below 1 so the hard rail and the folder stay
    on their unit-slope segment at rest, and their slope correction stays 1. */
constexpr float kMaxBias = 0.5f;

/** Tape's emphasis: a first-order shelf from 1 kHz up to +6 dB, about the treble lift a tape
    machine's record equalisation gives before the head. */
constexpr float kEmphasisHz = 1000.0f;
constexpr float kEmphasisGain = 2.0f;

/** DC blocker corner: below the audio band, high enough to settle in well under a second. */
constexpr float kDcBlockHz = 10.0f;

/** Gain, bias and level glide to a new setting with this time constant, so automation is clean. */
constexpr float kSmoothingMs = 20.0f;

/** One-pole lowpass coefficient, without prewarping: the emphasis and de-emphasis then use the
    same bilinear mapping, so in the linear region they cancel exactly (see process()). */
[[nodiscard]] float onePoleG(float hz, double sampleRate) noexcept
{
    const auto g = dsp::kPi * hz / static_cast<float>(sampleRate);
    return g / (1.0f + g);
}

[[nodiscard]] float slopeAt(DriveEffect::Mode mode, float x) noexcept
{
    switch (mode)
    {
    case DriveEffect::Mode::Tube:
    case DriveEffect::Mode::Tape:
    {
        const auto t = std::tanh(x);
        return 1.0f - t * t;
    }
    case DriveEffect::Mode::Diode: return std::exp(-std::abs(x));
    case DriveEffect::Mode::Transistor:
    case DriveEffect::Mode::Fold: return 1.0f; // |x| <= kMaxBias < 1: on the unit-slope segment
    }
    return 1.0f;
}

[[nodiscard]] float valueAt(DriveEffect::Mode mode, float x) noexcept
{
    const auto d = static_cast<double>(x);
    switch (mode)
    {
    case DriveEffect::Mode::Tube:
    case DriveEffect::Mode::Tape: return static_cast<float>(dsp::TanhCurve::value(d));
    case DriveEffect::Mode::Transistor: return static_cast<float>(dsp::HardClipCurve::value(d));
    case DriveEffect::Mode::Diode: return static_cast<float>(dsp::ExponentialClipCurve::value(d));
    case DriveEffect::Mode::Fold: return static_cast<float>(dsp::TriangleFoldCurve::value(d));
    }
    return 0.0f;
}

} // namespace

const EffectDescriptor& DriveEffect::describe() noexcept
{
    return kDescriptor;
}

void DriveEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    smoothing = 1.0f - std::exp(-1.0f / (kSmoothingMs * 0.001f * static_cast<float>(sampleRate)));
    preG = onePoleG(kEmphasisHz, sampleRate);
    deG = onePoleG(kEmphasisHz / kEmphasisGain, sampleRate);
    dcR = std::exp(-dsp::kTwoPi * kDcBlockHz / static_cast<float>(sampleRate));

    for (auto& channel : channels)
    {
        channel.tone.prepare(sampleRate);
        channel.tone.setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    toneHz = 0.0f;
    reset();
}

void DriveEffect::reset() noexcept
{
    for (auto& channel : channels)
    {
        channel.tanh.reset();
        channel.clip.reset();
        channel.diode.reset();
        channel.fold.reset();
        channel.tone.reset();
        channel.preLow = 0.0f;
        channel.deLow = 0.0f;
        channel.dcIn = 0.0f;
        channel.dcOut = 0.0f;
    }

    driveGain = -1.0f; // snaps the smoothed values to the first block's settings
}

float DriveEffect::shape(Channel& channel, Mode mode, float x, float operatingPoint) noexcept
{
    const auto input = x + operatingPoint;
    switch (mode)
    {
    case Mode::Tube:
    case Mode::Tape: return channel.tanh.processSample(input);
    case Mode::Transistor: return channel.clip.processSample(input);
    case Mode::Diode: return channel.diode.processSample(input);
    case Mode::Fold: return channel.fold.processSample(input);
    }
    return 0.0f;
}

void DriveEffect::process(std::span<const float> values,
                          const EffectContext& /*context*/,
                          std::span<float> left,
                          std::span<float> right) noexcept
{
    const auto mode = static_cast<Mode>(std::clamp(static_cast<int>(values[kMode]), 0, 4));
    const auto gainTarget = dsp::dbToGain(values[kDrive]);
    const auto biasTarget =
        values[kBias] * 0.01f * kMaxBias + (mode == Mode::Tube ? kTubeOperatingPoint : 0.0f);
    const auto levelTarget = dsp::dbToGain(values[kLevel]);

    if (const auto hz = std::min(values[kTone], 0.45f * static_cast<float>(sampleRate));
        std::abs(hz - toneHz) > 0.5f)
    {
        toneHz = hz;
        for (auto& channel : channels)
            channel.tone.setCutoff(toneHz);
    }

    if (driveGain < 0.0f || mode != lastMode)
    {
        // A first block, or a new curve: start the curve's history at its operating point, so the
        // ADAA quotient does not straddle the old curve's last input and the new curve.
        driveGain = gainTarget;
        bias = biasTarget;
        level = levelTarget;
        for (auto& channel : channels)
        {
            channel.tanh.reset(bias);
            channel.clip.reset(bias);
            channel.diode.reset(bias);
            channel.fold.reset(bias);
        }
        lastMode = mode;
    }

    const auto n = std::min(left.size(), right.size());
    const auto tape = mode == Mode::Tape;

    for (std::size_t i = 0; i < n; ++i)
    {
        driveGain += smoothing * (gainTarget - driveGain);
        bias += smoothing * (biasTarget - bias);
        level += smoothing * (levelTarget - level);

        const auto rest = valueAt(mode, bias);
        const auto scale = level / slopeAt(mode, bias);

        for (std::size_t c = 0; c < channels.size(); ++c)
        {
            auto& channel = channels[c];
            auto& sample = c == 0 ? left[i] : right[i];
            auto x = sample * driveGain;

            if (tape)
            {
                // Pre-emphasis LP + G*HP at kEmphasisHz; its inverse is LP' + HP'/G at
                // kEmphasisHz / G. With one bilinear mapping for both they cancel exactly.
                const auto v = preG * (x - channel.preLow);
                const auto low = v + channel.preLow;
                channel.preLow = flushDenormal(low + v);
                x = low + kEmphasisGain * (x - low);
            }

            auto y = shape(channel, mode, x, bias) - rest;

            if (tape)
            {
                const auto v = deG * (y - channel.deLow);
                const auto low = v + channel.deLow;
                channel.deLow = flushDenormal(low + v);
                y = low + (y - low) / kEmphasisGain;
            }

            // DC blocker: y[n] = x[n] - x[n-1] + R y[n-1].
            const auto blocked = y - channel.dcIn + dcR * channel.dcOut;
            channel.dcIn = y;
            channel.dcOut = flushDenormal(blocked);

            sample = scale * channel.tone.processLowpass(blocked);
        }
    }
}

RELIC_REGISTER_EFFECT(DriveEffect)

} // namespace relic
