#include "AgeModel.h"

#include "DspMath.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace relic::dsp
{

namespace
{

/** One independent stream per field, keyed by name, so adding a field later cannot shift the
    values of the fields already there. See the class comment. */
[[nodiscard]] float
drawNormalised(std::string_view field, std::uint32_t unitSeed, int voice, int subIndex) noexcept
{
    Rng rng{ unitStreamSeed(field, unitSeed, voice, subIndex) };
    return rng.nextGaussianApprox() / Rng::kGaussianBound;
}

} // namespace

void AgeModel::prepare(int numVoices, std::uint32_t newSeed)
{
    voices.assign(static_cast<std::size_t>(std::max(0, numVoices)), Deviations{});
    seed = newSeed;
    draw();
}

void AgeModel::reseed(std::uint32_t newSeed) noexcept
{
    seed = newSeed;
    draw();
}

void AgeModel::setAgePercent(float agePercent) noexcept
{
    age = std::clamp(agePercent, 0.0f, 100.0f) * 0.01f;
}

void AgeModel::draw() noexcept
{
    for (std::size_t v = 0; v < voices.size(); ++v)
    {
        auto& deviations = voices[v];
        const auto voice = static_cast<int>(v);

        for (int osc = 0; osc < kMaxOscillatorsPerVoice; ++osc)
            deviations.oscTuning[static_cast<std::size_t>(osc)] =
                drawNormalised("age.oscTuning", seed, voice, osc);

        deviations.filterCutoff = drawNormalised("age.filterCutoff", seed, voice, 0);
        deviations.filterResonance = drawNormalised("age.filterResonance", seed, voice, 0);
        deviations.vcaGain = drawNormalised("age.vcaGain", seed, voice, 0);
        deviations.envelopeTime = drawNormalised("age.envelopeTime", seed, voice, 0);
    }
}

float AgeModel::oscTuningCents(int voice, int oscillator) const noexcept
{
    if (!validVoice(voice) || oscillator < 0 || oscillator >= kMaxOscillatorsPerVoice)
        return 0.0f;

    return voices[static_cast<std::size_t>(voice)].oscTuning[static_cast<std::size_t>(oscillator)] *
           kMaxOscTuningCents * age;
}

float AgeModel::filterCutoffRatio(int voice) const noexcept
{
    if (!validVoice(voice))
        return 1.0f;

    return 1.0f + voices[static_cast<std::size_t>(voice)].filterCutoff * kMaxFilterCutoffDeviation * age;
}

float AgeModel::filterResonanceRatio(int voice) const noexcept
{
    if (!validVoice(voice))
        return 1.0f;

    return 1.0f +
           voices[static_cast<std::size_t>(voice)].filterResonance * kMaxFilterResonanceDeviation * age;
}

float AgeModel::vcaGainRatio(int voice) const noexcept
{
    if (!validVoice(voice))
        return 1.0f;

    return 1.0f + voices[static_cast<std::size_t>(voice)].vcaGain * kMaxVcaGainDeviation * age;
}

float AgeModel::envelopeTimeRatio(int voice) const noexcept
{
    if (!validVoice(voice))
        return 1.0f;

    return 1.0f + voices[static_cast<std::size_t>(voice)].envelopeTime * kMaxEnvelopeTimeDeviation * age;
}

float AgeModel::noiseFloorGain() const noexcept
{
    // Interpolated in dB rather than in amplitude: halfway up the Age control should sound halfway
    // between the two floors, and loudness follows dB.
    const auto db = lerp(kNoiseFloorAtZeroDb, kNoiseFloorAtFullDb, age);
    return dbToGain(db);
}

float AgeModel::crosstalkRatio() const noexcept
{
    return kMaxCrosstalkRatio * age;
}

float AgeModel::driftDepthCents() const noexcept
{
    return kMaxDriftDepthCents * age;
}

float AgeModel::thermalDepthCents() const noexcept
{
    return kMaxThermalDepthCents * age;
}

} // namespace relic::dsp
