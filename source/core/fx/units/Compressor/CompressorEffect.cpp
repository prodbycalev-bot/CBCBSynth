#include "CompressorEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace relic
{

namespace
{

constexpr std::array<std::string_view, 3> kCharacterNames{ "Opto", "VCA", "FET" };

constexpr std::array<EffectParam, CompressorEffect::kNumParams> kParams{ {
    { .name = "Character",
      .range = ParamRange::integral(0, 2),
      .defaultPlain = 1.0f,
      .type = ParamType::Choice,
      .choices = kCharacterNames },
    { .name = "Threshold",
      .range = ParamRange::linear(-60.0f, 0.0f),
      .defaultPlain = -18.0f,
      .unit = ParamUnit::Decibels },
    { .name = "Ratio",
      .range = ParamRange{ 1.0f, 20.0f, 0.4f, 0.0f },
      .defaultPlain = 4.0f,
      .unit = ParamUnit::Ratio },
    { .name = "Attack",
      .range = ParamRange{ 0.1f, 100.0f, 0.35f, 0.0f },
      .defaultPlain = 10.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Release",
      .range = ParamRange{ 10.0f, 2000.0f, 0.35f, 0.0f },
      .defaultPlain = 150.0f,
      .unit = ParamUnit::Milliseconds },
    { .name = "Makeup",
      .range = ParamRange::linear(-12.0f, 12.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "compressor",
    .displayName = "Compressor",
    .category = "Dynamics",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

struct CharacterSpec
{
    bool rms;
    float rmsMs; ///< RMS averaging time constant
    float kneeDb;
};

constexpr std::array<CharacterSpec, 3> kCharacters{ {
    { true, 20.0f, 12.0f }, // Opto
    { true, 10.0f, 6.0f },  // VCA
    { false, 0.0f, 2.0f },  // FET
} };

/** Opto: at full memory the release is this many times longer. A design choice recorded here to
    be voiced by listening; the program-dependent shape is the point, not this exact figure. */
constexpr float kOptoReleaseStretch = 3.0f;

/** Opto memory: how fast it fills while compressing and empties while not, and the reduction that
    fills it completely. */
constexpr float kOptoMemoryMs = 1000.0f;
constexpr float kOptoMemoryFullDb = 12.0f;

/** A sine's RMS is its peak over sqrt 2: the RMS detectors report sqrt 2 times RMS, so that a
    sine reads its peak level in every character. */
constexpr float kSineCrest = std::numbers::sqrt2_v<float>;

/** Detected levels below this are treated as silence (the log of 0 is -inf). */
constexpr float kFloorDb = -120.0f;

constexpr float kMakeupSmoothingMs = 20.0f;

/** One-pole coefficient for a time constant: -expm1, not 1 - exp, which in float loses most of
    its digits for a long time constant (a 200 ms release was 2 samples short in 9600). */
[[nodiscard]] float coefficient(float ms, double sampleRate) noexcept
{
    const auto tauSamples = static_cast<double>(std::max(ms, 0.01f)) * 0.001 * sampleRate;
    return static_cast<float>(-std::expm1(-1.0 / tauSamples));
}

} // namespace

const EffectDescriptor& CompressorEffect::describe() noexcept
{
    return kDescriptor;
}

float CompressorEffect::gainReductionDb(float levelDb, float thresholdDb, float ratio, float kneeDb) noexcept
{
    const auto over = levelDb - thresholdDb;
    const auto slope = 1.0f / std::max(ratio, 1.0f) - 1.0f; // <= 0

    if (2.0f * over <= -kneeDb)
        return 0.0f;

    if (2.0f * over >= kneeDb)
        return slope * over;

    // Quadratic knee joining the two lines with matching slopes at +/- knee/2.
    const auto t = over + 0.5f * kneeDb;
    return slope * t * t / (2.0f * kneeDb);
}

void CompressorEffect::prepare(double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    smoothing = coefficient(kMakeupSmoothingMs, sampleRate);
    reset();
}

void CompressorEffect::reset() noexcept
{
    meanSquare = 0.0f;
    reductionDb = 0.0f;
    optoMemory = 0.0f;
    makeupGain = -1.0f;
}

void CompressorEffect::process(std::span<const float> values,
                               const EffectContext& /*context*/,
                               std::span<float> left,
                               std::span<float> right) noexcept
{
    const auto& spec =
        kCharacters[static_cast<std::size_t>(std::clamp(static_cast<int>(values[kCharacter]), 0, 2))];
    const auto opto = &spec == kCharacters.data();
    const auto threshold = values[kThreshold];
    const auto ratio = values[kRatio];
    const auto attack = coefficient(values[kAttack], sampleRate);
    const auto releaseMs = values[kRelease];
    const auto rmsCoefficient = spec.rms ? coefficient(spec.rmsMs, sampleRate) : 1.0f;
    const auto memoryCoefficient = coefficient(kOptoMemoryMs, sampleRate);
    const auto makeupTarget = dsp::dbToGain(values[kMakeup]);

    // The release coefficient for Opto depends on its memory, which moves slowly: recomputing it
    // every 32 samples is indistinguishable and saves an exp() per sample.
    constexpr std::size_t kReleaseUpdate = 32;
    auto release = coefficient(releaseMs, sampleRate);

    if (makeupGain < 0.0f)
        makeupGain = makeupTarget;

    const auto n = std::min(left.size(), right.size());

    for (std::size_t i = 0; i < n; ++i)
    {
        if (opto && i % kReleaseUpdate == 0)
            release = coefficient(releaseMs * (1.0f + (kOptoReleaseStretch - 1.0f) * optoMemory), sampleRate);

        const auto l = left[i];
        const auto r = right[i];
        float level = 0.0f;

        if (spec.rms)
        {
            meanSquare += rmsCoefficient * (std::max(l * l, r * r) - meanSquare);
            meanSquare = flushDenormal(meanSquare);
            level = kSineCrest * std::sqrt(meanSquare);
        }
        else
        {
            level = std::max(std::abs(l), std::abs(r));
        }

        const auto levelDb = level > 0.0f ? std::max(dsp::gainToDb(level), kFloorDb) : kFloorDb;
        const auto target = gainReductionDb(levelDb, threshold, ratio, spec.kneeDb);

        // Deeper reduction (more negative) follows Attack; recovery follows Release.
        reductionDb += (target < reductionDb ? attack : release) * (target - reductionDb);
        reductionDb = flushDenormal(reductionDb);

        if (opto)
        {
            const auto fill = std::min(-reductionDb / kOptoMemoryFullDb, 1.0f);
            optoMemory += memoryCoefficient * (fill - optoMemory);
            optoMemory = flushDenormal(optoMemory);
        }

        makeupGain += smoothing * (makeupTarget - makeupGain);
        const auto gain = makeupGain * dsp::dbToGain(reductionDb);
        left[i] = l * gain;
        right[i] = r * gain;
    }
}

RELIC_REGISTER_EFFECT(CompressorEffect)

} // namespace relic
