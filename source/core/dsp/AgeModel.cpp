#include "AgeModel.h"

#include "DspMath.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace relic::dsp
{

namespace
{

/** The golden-ratio constant used to combine hash inputs. Standard hash_combine practice: adding
    it scatters sequential inputs across the word before the generator's own mixing runs. */
constexpr std::uint64_t kGoldenRatio64 = 0x9e3779b97f4a7c15ULL;

/** Seed for one field of one voice of one unit.
 *
 *  `hashSeed` takes a name and two indices, and all three are already spoken for by the field
 *  name, the voice and the sub-index, so the unit seed is folded in here rather than by extending
 *  hashSeed — that function is frozen, because golden-file renders depend on its exact values, and
 *  giving it a third defaulted parameter would hash four extra zero bytes and change every value
 *  it has ever produced.
 *
 *  Adding the scaled unit seed is enough mixing on its own because Rng expands whatever it is
 *  given through SplitMix64, so a one-bit change here already avalanches across the state.
 */
[[nodiscard]] std::uint64_t
streamSeed(std::string_view field, std::uint32_t unitSeed, int voice, int subIndex) noexcept
{
    return hashSeed(field, static_cast<std::uint32_t>(voice), static_cast<std::uint32_t>(subIndex))
         + kGoldenRatio64 * static_cast<std::uint64_t>(unitSeed);
}

/** One independent stream per field, keyed by name, so adding a field later cannot shift the
    values of the fields already there. See the class comment. */
[[nodiscard]] float drawNormalised(std::string_view field, std::uint32_t unitSeed, int voice,
                                   int subIndex) noexcept
{
    Rng rng{ streamSeed(field, unitSeed, voice, subIndex) };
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
            deviations.oscTuning[static_cast<std::size_t>(osc)] = drawNormalised("age.oscTuning", seed, voice, osc);

        deviations.filterCutoff = drawNormalised("age.filterCutoff", seed, voice, 0);
        deviations.filterResonance = drawNormalised("age.filterResonance", seed, voice, 0);
        deviations.vcaGain = drawNormalised("age.vcaGain", seed, voice, 0);
        deviations.envelopeTime = drawNormalised("age.envelopeTime", seed, voice, 0);

        // Drift phase is a position on a circle, so it wants a uniform draw rather than a
        // gaussian: a normal distribution would cluster every voice near the same phase, which is
        // the opposite of what spreading them out is for.
        Rng phaseRng{ streamSeed("age.driftPhase", seed, voice, 0) };
        deviations.driftPhase = phaseRng.nextUnipolar();
    }
}

float AgeModel::oscTuningCents(int voice, int oscillator) const noexcept
{
    if (!validVoice(voice) || oscillator < 0 || oscillator >= kMaxOscillatorsPerVoice)
        return 0.0f;

    return voices[static_cast<std::size_t>(voice)].oscTuning[static_cast<std::size_t>(oscillator)]
         * kMaxOscTuningCents * age;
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

    return 1.0f
         + voices[static_cast<std::size_t>(voice)].filterResonance * kMaxFilterResonanceDeviation * age;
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

float AgeModel::driftPhaseOffset(int voice) const noexcept
{
    if (!validVoice(voice))
        return 0.0f;

    return voices[static_cast<std::size_t>(voice)].driftPhase;
}

} // namespace relic::dsp
