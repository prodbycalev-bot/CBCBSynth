#include "RotaryEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 3> kSpeedNames{ "Slow", "Fast", "Stop" };

constexpr std::array<EffectParam, RotaryEffect::kNumParams> kParams{ {
    { .name = "Speed",
      .range = ParamRange::integral(0, 2),
      .defaultPlain = 0.0f,
      .type = ParamType::Choice,
      .choices = kSpeedNames },
    { .name = "Ramp",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
    { .name = "Drive",
      .range = ParamRange::linear(0.0f, 24.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Balance",
      .range = ParamRange::linear(-100.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 70.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "rotary",
    .displayName = "Rotary",
    .category = "Modulation",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

/** A fixed path to the microphones, ms, so the Doppler swing never needs a negative delay. */
constexpr float kBaseDelayMs = 1.0f;

constexpr double kDriveGlideMs = 20.0;

/** The amplifier's headroom: at Drive 0 dB a full-scale input reaches tanh(0.25), 0.2 dB of
    compression, so the cabinet is clean; Drive 24 dB pushes it to tanh(4), hard. */
constexpr float kDriveHeadroom = 0.25f;

/** Ramp 0 to 100 % scales the time constants from half to twice. */
[[nodiscard]] double rampScale(float rampPercent) noexcept
{
    return std::exp2((static_cast<double>(rampPercent) - 50.0) / 50.0);
}

/** One rotor seen from a microphone at angle @p offset (in turns): delay in samples and gain. */
struct Path
{
    float delay;
    float gain;
};

[[nodiscard]] Path path(double phase, double offset, float baseSamples, float depthSamples, float am) noexcept
{
    const auto c = static_cast<float>(std::cos(2.0 * std::numbers::pi * (phase - offset)));
    return { baseSamples - depthSamples * c, 1.0f - am * (1.0f - c) * 0.5f };
}

} // namespace

const EffectDescriptor& RotaryEffect::describe() noexcept
{
    return kDescriptor;
}

void RotaryEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    for (std::size_t k = 0; k < 2; ++k)
    {
        lowpass[k].prepare(sampleRate);
        highpass[k].prepare(sampleRate);
        lowpass[k].setQ(dsp::StateVariableFilter::kButterworthQ);
        highpass[k].setQ(dsp::StateVariableFilter::kButterworthQ);
        lowpass[k].setCutoff(kCrossoverHz);
        highpass[k].setCutoff(kCrossoverHz);
    }

    const auto capacity =
        static_cast<int>(
            std::ceil((kBaseDelayMs + std::max(kHornDopplerMs, kDrumDopplerMs)) * 0.001 * sampleRate)) +
        8;
    for (auto& mic : mics)
    {
        mic.horn.prepare(capacity);
        mic.drum.prepare(capacity);
    }

    driveGlide = static_cast<float>(-std::expm1(-1.0 / (kDriveGlideMs * 0.001 * sampleRate)));
    reset();
}

void RotaryEffect::reset() noexcept
{
    for (std::size_t k = 0; k < 2; ++k)
    {
        lowpass[k].reset();
        highpass[k].reset();
    }
    for (auto& mic : mics)
    {
        mic.horn.reset();
        mic.drum.reset();
    }
    drive.reset();
    hornHz = kHornHz[0];
    drumHz = kDrumHz[0];
    hornPhase = 0.0;
    drumPhase = 0.25;
    driveNow = -1.0f;
}

void RotaryEffect::process(std::span<const float> values,
                           const EffectContext& /*context*/,
                           std::span<float> left,
                           std::span<float> right) noexcept
{
    const auto speed = static_cast<Speed>(std::clamp(static_cast<int>(std::lround(values[kSpeed])), 0, 2));
    const auto hornTarget = speed == Speed::Stop ? 0.0 : kHornHz[speed == Speed::Fast ? 1 : 0];
    const auto drumTarget = speed == Speed::Stop ? 0.0 : kDrumHz[speed == Speed::Fast ? 1 : 0];

    const auto scale = rampScale(values[kRamp]);
    const auto hornCoefficient = -std::expm1(-1.0 / (kHornTau * scale * sampleRate));
    const auto drumCoefficient = -std::expm1(-1.0 / (kDrumTau * scale * sampleRate));

    const auto driveTarget = dsp::dbToGain(values[kDrive]) * kDriveHeadroom;
    if (driveNow < 0.0f)
        driveNow = driveTarget;

    const auto balance = values[kBalance] * 0.01f;
    const auto hornLevel = std::min(1.0f, 1.0f + balance);
    const auto drumLevel = std::min(1.0f, 1.0f - balance);

    // Microphones at +/- half the spread, in turns.
    const auto spread = static_cast<double>(values[kWidth]) * 0.01 * 0.5;
    const std::array<double, 2> offsets{ -0.5 * spread, 0.5 * spread };

    const auto msToSamples = static_cast<float>(sampleRate) * 0.001f;
    const auto base = kBaseDelayMs * msToSamples;
    const auto hornDepth = kHornDopplerMs * msToSamples;
    const auto drumDepth = kDrumDopplerMs * msToSamples;

    const auto n = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        hornHz += hornCoefficient * (hornTarget - hornHz);
        drumHz += drumCoefficient * (drumTarget - drumHz);
        hornPhase += hornHz / sampleRate;
        drumPhase += drumHz / sampleRate;
        hornPhase -= std::floor(hornPhase);
        drumPhase -= std::floor(drumPhase);

        driveNow += driveGlide * (driveTarget - driveNow);
        const auto in = drive.processSample(0.5f * (left[i] + right[i]) * driveNow) / driveNow;

        auto low = in;
        auto high = in;
        for (std::size_t k = 0; k < 2; ++k)
        {
            low = lowpass[k].processLowpass(low);
            high = highpass[k].processSample(high).highpass;
        }

        std::array<float, 2> out{};
        for (std::size_t m = 0; m < 2; ++m)
        {
            auto& mic = mics[m];
            mic.horn.push(high);
            mic.drum.push(low);
            const auto h = path(hornPhase, offsets[m], base, hornDepth, kHornAm);
            const auto d = path(drumPhase, offsets[m], base, drumDepth, kDrumAm);
            out[m] =
                hornLevel * h.gain * mic.horn.read(h.delay) + drumLevel * d.gain * mic.drum.read(d.delay);
        }

        left[i] = out[0];
        right[i] = out[1];
    }
}

RELIC_REGISTER_EFFECT(RotaryEffect)

} // namespace relic
