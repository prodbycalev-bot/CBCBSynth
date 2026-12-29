#include "BbdChorusEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 5> kModeNames{ "I", "II", "I + II", "Ensemble", "Dual" };

constexpr std::array<EffectParam, BbdChorusEffect::kNumParams> kParams{ {
    { .name = "Mode",
      .range = ParamRange::integral(0, 4),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::None,
      .type = ParamType::Choice,
      .choices = kModeNames },
    { .name = "Rate",
      .range = ParamRange{ 0.05f, 10.0f, 0.3f, 0.0f },
      .defaultPlain = 0.5f,
      .unit = ParamUnit::Hertz },
    { .name = "Depth",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 50.0f,
      .unit = ParamUnit::Percent },
    { .name = "Tone",
      .range = ParamRange{ 2000.0f, 16000.0f, 0.5f, 0.0f },
      .defaultPlain = 9000.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Noise",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 20.0f,
      .unit = ParamUnit::Percent },
    { .name = "Width",
      .range = ParamRange::linear(0.0f, 100.0f),
      .defaultPlain = 100.0f,
      .unit = ParamUnit::Percent },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "bbdChorus",
    .displayName = "BBD Chorus",
    .category = "Modulation",
    .defaultMixPercent = 50.0f,
    .params = kParams,
};

/** One swept line. Delays in milliseconds; the sweep at full depth is +/- sweepMs. The figures
    for I and II follow the published range of the classic two-mode chorus (about 1.7 to 5.3 ms);
    the rest are chosen by ear for their topology, as docs/DSP_NOTES/Effects.md records. */
struct TapSpec
{
    float centreMs;
    float sweepMs;
    float rateRatio;
    double phaseOffset;
    bool triangle;
};

struct ModeSpec
{
    int numTaps;
    std::array<TapSpec, 3> taps;
};

constexpr std::array<ModeSpec, 5> kModes{ {
    { 1, { { { 3.5f, 1.85f, 1.0f, 0.0, true }, {}, {} } } },
    { 1, { { { 3.5f, 2.96f, 1.0f, 0.0, false }, {}, {} } } },
    { 2, { { { 3.5f, 1.85f, 1.0f, 0.0, true }, { 3.5f, 2.96f, 1.68f, 0.25, false }, {} } } },
    { 3,
      { { { 5.0f, 1.5f, 1.0f, 0.0, false },
          { 5.0f, 1.5f, 1.0f, 1.0 / 3.0, false },
          { 5.0f, 1.5f, 1.0f, 2.0 / 3.0, false } } } },
    { 2, { { { 4.0f, 1.85f, 1.0f, 0.0, false }, { 6.0f, 1.85f, 1.41f, 0.5, false }, {} } } },
} };

/** Ensemble's fast vibrato, added to each of its lines: the second LFO of a string ensemble. */
constexpr double kVibratoHz = 6.5;
constexpr float kVibratoMs = 0.25f;

/** Longest delay any mode reaches (Dual: 6 + 1.85 ms), with room. */
constexpr float kMaxDelayMs = 12.0f;

/** Hiss at full Noise, before the compander: about -50 dBFS, the order of a BBD's noise floor
    without its compander. */
constexpr float kNoiseLevel = 0.003f;

/** The compander lets a little hiss through even with no signal. */
constexpr float kNoiseFloorShare = 0.1f;

/** Compander level detector, ms: fast enough to follow notes, slow enough not to ripple. */
constexpr float kEnvelopeAttackMs = 5.0f;
constexpr float kEnvelopeReleaseMs = 80.0f;

[[nodiscard]] float waveform(double phase, bool triangle) noexcept
{
    const auto x = static_cast<float>(phase - std::floor(phase));

    if (triangle)
        return x < 0.5f ? 4.0f * x - 1.0f : 3.0f - 4.0f * x;

    return std::sin(dsp::kTwoPi * x);
}

[[nodiscard]] float onePoleCoefficient(float ms, double sampleRate) noexcept
{
    return 1.0f - std::exp(-1.0f / (ms * 0.001f * static_cast<float>(sampleRate)));
}

} // namespace

const EffectDescriptor& BbdChorusEffect::describe() noexcept
{
    return kDescriptor;
}

void BbdChorusEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    for (auto& side : sides)
    {
        side.line.prepare(static_cast<int>(std::ceil(kMaxDelayMs * 0.001 * sampleRate)) + 4);
        side.preFilter.prepare(sampleRate);
        side.postFilter.prepare(sampleRate);
        side.preFilter.setQ(dsp::StateVariableFilter::kButterworthQ);
        side.postFilter.setQ(dsp::StateVariableFilter::kButterworthQ);
    }

    tone = 0.0f; // forces the filters to be set on the first block
    reset();
}

void BbdChorusEffect::reset() noexcept
{
    for (auto& side : sides)
    {
        side.line.reset();
        side.preFilter.reset();
        side.postFilter.reset();
    }

    phases = {};
    vibratoPhase = 0.0;
    depthNow = -1.0f; // snaps to the first block's Depth, so the first block is not a ramp
    envelope = 0.0f;
    noise = Rng{ 0x5eedbbdULL };
}

void BbdChorusEffect::process(std::span<const float> values,
                              const EffectContext& /*context*/,
                              std::span<float> left,
                              std::span<float> right) noexcept
{
    const auto mode = static_cast<std::size_t>(std::clamp(static_cast<int>(values[kMode]), 0, 4));
    const auto& spec = kModes[mode];
    const auto rate = static_cast<double>(values[kRate]);
    const auto depthTarget = values[kDepth] * 0.01f;
    const auto noiseAmount = values[kNoise] * 0.01f * kNoiseLevel;
    const auto widthShift = 0.5 * static_cast<double>(values[kWidth]) * 0.01;

    if (const auto newTone = values[kTone]; std::abs(newTone - tone) > 0.5f)
    {
        tone = newTone;
        const auto cutoff = std::min(tone, 0.45f * static_cast<float>(sampleRate));

        for (auto& side : sides)
        {
            side.preFilter.setCutoff(cutoff);
            side.postFilter.setCutoff(cutoff);
        }
    }

    const auto n = std::min(left.size(), right.size());

    if (n == 0)
        return;

    const auto msToSamples = static_cast<float>(sampleRate) * 0.001f;

    if (depthNow < 0.0f)
        depthNow = depthTarget;

    const auto depthStep = (depthTarget - depthNow) / static_cast<float>(n);
    const auto inc = rate / sampleRate;
    const auto vibratoInc = kVibratoHz / sampleRate;
    const auto attack = onePoleCoefficient(kEnvelopeAttackMs, sampleRate);
    const auto release = onePoleCoefficient(kEnvelopeReleaseMs, sampleRate);
    const auto tapGain = 1.0f / std::sqrt(static_cast<float>(spec.numTaps));
    const auto ensemble = mode == static_cast<std::size_t>(Mode::Ensemble);

    for (std::size_t i = 0; i < n; ++i)
    {
        depthNow += depthStep;

        // Mono in, as the hardware: the stereo image comes from the sweeps, not the source.
        const auto in = 0.5f * (left[i] + right[i]);
        const auto level = std::abs(in);
        envelope += (level > envelope ? attack : release) * (level - envelope);
        envelope = flushDenormal(envelope);
        const auto hiss = noiseAmount * (kNoiseFloorShare + envelope);

        const auto vibrato = ensemble ? kVibratoMs * waveform(vibratoPhase, false) : 0.0f;

        for (std::size_t s = 0; s < sides.size(); ++s)
        {
            auto& side = sides[s];
            side.line.push(side.preFilter.processLowpass(in + hiss * noise.nextBipolar()));

            const auto shift = s == 1 ? widthShift : 0.0;
            auto sum = 0.0f;

            for (int t = 0; t < spec.numTaps; ++t)
            {
                const auto& tap = spec.taps[static_cast<std::size_t>(t)];
                const auto sweep =
                    waveform(phases[static_cast<std::size_t>(t)] + tap.phaseOffset + shift, tap.triangle);
                const auto delayMs = tap.centreMs + depthNow * tap.sweepMs * sweep + vibrato;
                sum += side.line.read(delayMs * msToSamples);
            }

            const auto out = side.postFilter.processLowpass(sum * tapGain);

            if (s == 0)
                left[i] = out;
            else
                right[i] = out;
        }

        for (int t = 0; t < spec.numTaps; ++t)
        {
            auto& p = phases[static_cast<std::size_t>(t)];
            p += inc * static_cast<double>(spec.taps[static_cast<std::size_t>(t)].rateRatio);
            p -= std::floor(p);
        }

        vibratoPhase += vibratoInc;
        vibratoPhase -= std::floor(vibratoPhase);
    }

    depthNow = depthTarget;
}

RELIC_REGISTER_EFFECT(BbdChorusEffect)

} // namespace relic
