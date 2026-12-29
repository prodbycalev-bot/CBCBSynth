#include "TapeDelayEffect.h"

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

/** Each sync step's length in beats (quarter notes), index 0 unused. */
constexpr std::array<float, 10> kSyncBeats{ 0.0f,        0.25f, 1.0f / 3.0f, 0.5f, 0.75f,
                                            2.0f / 3.0f, 1.0f,  1.5f,        2.0f, 4.0f };

constexpr std::array<EffectParam, TapeDelayEffect::kNumParams> kParams{ {
    { .name = "Time",
      .range = ParamRange{ 10.0f, 2000.0f, 0.35f, 0.0f },
      .defaultPlain = 375.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Sync",
      .range = ParamRange::integral(0, 9),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::None,
      .type = ParamType::Choice,
      .choices = kSyncNames },
    { .name = "Feedback",
      .range = ParamRange::linear(0.0f, 110.0f),
      .defaultPlain = 40.0f,
      .unit = ParamUnit::Percent },
    { .name = "Low Cut",
      .range = ParamRange{ 20.0f, 2000.0f, 0.3f, 0.0f },
      .defaultPlain = 80.0f,
      .unit = ParamUnit::Hertz },
    { .name = "High Cut",
      .range = ParamRange{ 1000.0f, 20000.0f, 0.4f, 0.0f },
      .defaultPlain = 6000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Wow",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 15.0f,
      .unit = ParamUnit::Percent },
    { .name = "Flutter",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 10.0f,
      .unit = ParamUnit::Percent },
    { .name = "Saturation",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 25.0f,
      .unit = ParamUnit::Percent },
    { .name = "Head Bump",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 30.0f,
      .unit = ParamUnit::Percent },
    { .name = "Spread",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "tapeDelay",
    .displayName = "Tape Delay",
    .category = "Delay",
    .defaultMixPercent = 30.0f,
    .params = kParams,
};

/** Wow and flutter: rates of a worn capstan and pinch roller, and their delay excursion at full
    setting. Absolute excursions rather than a share of the delay, so a short slapback wobbles as
    much as a long echo, which is how they sound on a real transport. */
constexpr double kWowHz = 0.6;
constexpr double kFlutterHz = 7.0;
constexpr float kWowMs = 2.5f;
constexpr float kFlutterMs = 0.2f;

/** The right side's wow and flutter run at slightly different rates, as two heads on a real
    transport would not share a flutter, so the sides drift against each other. */
constexpr double kRightRateRatio = 1.07;

/** Head bump: centre, Q and gain at full setting (dB). */
constexpr float kBumpHz = 90.0f;
constexpr float kBumpQ = 1.0f;
constexpr float kBumpMaxDb = 4.0f;

/** Saturation drive: the tanh's input gain from 0 % to 100 %. At 0 % it is still a tanh, which is
    linear to within 0.03 dB at -20 dBFS and limits the loop above 100 % feedback. */
constexpr float kMinDrive = 1.0f;
constexpr float kMaxDrive = 4.0f;

constexpr float kMaxSpreadMs = 30.0f;

/** The time glide's time constant: how long the transport takes to change speed. */
constexpr float kGlideMs = 150.0f;

} // namespace

const EffectDescriptor& TapeDelayEffect::describe() noexcept
{
    return kDescriptor;
}

float TapeDelayEffect::targetSeconds(std::span<const float> values, double bpm) noexcept
{
    const auto sync = static_cast<std::size_t>(std::clamp(static_cast<int>(values[kSync]), 0, 9));

    if (sync == 0)
        return values[kTime] * 0.001f;

    const auto beatSeconds = 60.0f / static_cast<float>(std::clamp(bpm, 20.0, 999.0));
    return std::min(kSyncBeats[sync] * beatSeconds, kMaxDelaySeconds - 0.1f);
}

void TapeDelayEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    for (auto& side : sides)
    {
        side.line.prepare(static_cast<int>(std::ceil(kMaxDelaySeconds * sampleRate)));
        side.lowCut.prepare(sampleRate);
        side.highCut.prepare(sampleRate);
        side.bump.prepare(sampleRate);
        side.lowCut.setQ(dsp::StateVariableFilter::kButterworthQ);
        side.highCut.setQ(dsp::StateVariableFilter::kButterworthQ);
        side.bump.setCutoff(kBumpHz);
        side.bump.setQ(kBumpQ);
    }

    glide = 1.0f - std::exp(-1.0f / (kGlideMs * 0.001f * static_cast<float>(sampleRate)));
    lowCutHz = 0.0f;
    highCutHz = 0.0f;
    reset();
}

void TapeDelayEffect::reset() noexcept
{
    for (auto& side : sides)
    {
        side.line.reset();
        side.lowCut.reset();
        side.highCut.reset();
        side.bump.reset();
        side.delaySamples = 0.0f;
        side.wowPhase = 0.0;
        side.flutterPhase = 0.0;
    }

    sides[1].wowPhase = 0.25;
    sides[1].flutterPhase = 0.5;
    settled = false;
}

void TapeDelayEffect::process(std::span<const float> values,
                              const EffectContext& context,
                              std::span<float> left,
                              std::span<float> right) noexcept
{
    const auto nyquistGuard = 0.45f * static_cast<float>(sampleRate);

    if (std::abs(values[kLowCut] - lowCutHz) > 0.01f)
    {
        lowCutHz = values[kLowCut];
        for (auto& side : sides)
            side.lowCut.setCutoff(std::min(lowCutHz, nyquistGuard));
    }

    if (std::abs(values[kHighCut] - highCutHz) > 0.5f)
    {
        highCutHz = values[kHighCut];
        for (auto& side : sides)
            side.highCut.setCutoff(std::min(highCutHz, nyquistGuard));
    }

    const auto feedback = values[kFeedback] * 0.01f;
    const auto drive = kMinDrive + (kMaxDrive - kMinDrive) * values[kSaturation] * 0.01f;
    const auto bumpGain = dsp::dbToGain(kBumpMaxDb * values[kHeadBump] * 0.01f) - 1.0f;
    const auto msToSamples = static_cast<float>(sampleRate) * 0.001f;
    const auto wowSamples = kWowMs * values[kWow] * 0.01f * msToSamples;
    const auto flutterSamples = kFlutterMs * values[kFlutter] * 0.01f * msToSamples;
    const auto baseSamples = targetSeconds(values, context.bpm) * static_cast<float>(sampleRate);
    const auto spreadSamples = kMaxSpreadMs * values[kSpread] * 0.01f * msToSamples;
    const auto maxSamples = sides[0].line.maxDelaySamples() - 2.0f;

    const std::array<float, 2> target{ std::min(baseSamples, maxSamples),
                                       std::min(baseSamples + spreadSamples, maxSamples) };

    // A fresh start lands on the asked-for time at once; only changes after that glide.
    if (!settled)
    {
        sides[0].delaySamples = target[0];
        sides[1].delaySamples = target[1];
        settled = true;
    }

    const std::array<std::span<float>, 2> io{ left, right };
    const auto n = std::min(left.size(), right.size());

    for (std::size_t s = 0; s < sides.size(); ++s)
    {
        auto& side = sides[s];
        auto* data = io[s].data();
        const auto rateRatio = s == 1 ? kRightRateRatio : 1.0;
        const auto wowInc = kWowHz * rateRatio / sampleRate;
        const auto flutterInc = kFlutterHz * rateRatio / sampleRate;

        for (std::size_t i = 0; i < n; ++i)
        {
            side.delaySamples += glide * (target[s] - side.delaySamples);

            const auto wow =
                wowSamples * (0.5f + 0.5f * std::sin(dsp::kTwoPi * static_cast<float>(side.wowPhase)));
            const auto flutter =
                flutterSamples * std::sin(dsp::kTwoPi * static_cast<float>(side.flutterPhase));
            side.wowPhase += wowInc;
            side.wowPhase -= std::floor(side.wowPhase);
            side.flutterPhase += flutterInc;
            side.flutterPhase -= std::floor(side.flutterPhase);

            // The playback head. read(d) is d samples before the latest push, and this sample has
            // not been pushed yet, so the delay is d + 1.
            const auto tape = side.line.read(side.delaySamples + wow + flutter - 1.0f);

            // What the tape does to a repeat: bandwidth, head bump, saturation.
            auto played = side.highCut.processLowpass(side.lowCut.processSample(tape).highpass);
            played += bumpGain * side.bump.processSample(played).bandpass;
            played = dsp::fastTanh(drive * played) / drive;

            side.line.push(flushDenormal(data[i] + feedback * played));
            data[i] = played;
        }
    }
}

RELIC_REGISTER_EFFECT(TapeDelayEffect)

} // namespace relic
