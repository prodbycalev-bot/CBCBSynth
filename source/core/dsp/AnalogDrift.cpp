#include "AnalogDrift.h"

#include <algorithm>

namespace relic::dsp
{

void AnalogDrift::prepare(double sampleRate, int numVoices, std::uint32_t unitSeed)
{
    wanders.assign(static_cast<std::size_t>(std::max(0, numVoices)) * AgeModel::kMaxOscillatorsPerVoice,
                   DriftSource{});
    for (auto& wander : wanders)
        wander.prepare(sampleRate, AgeModel::kDriftRateHz);

    thermal.prepare(sampleRate, AgeModel::kThermalRateHz);
    reseed(unitSeed);
}

void AnalogDrift::reseed(std::uint32_t unitSeed) noexcept
{
    seed = unitSeed;

    // Each stream is keyed by name, voice and oscillator, so adding a stream later (a warm-up,
    // say) leaves every existing wander exactly as it was.
    for (std::size_t i = 0; i < wanders.size(); ++i)
    {
        const auto voice = static_cast<int>(i) / AgeModel::kMaxOscillatorsPerVoice;
        const auto oscillator = static_cast<int>(i) % AgeModel::kMaxOscillatorsPerVoice;
        wanders[i].seed(unitStreamSeed("drift.oscillator", seed, voice, oscillator));
    }

    thermal.seed(unitStreamSeed("drift.thermal", seed, 0, 0));
}

void AnalogDrift::advance(int numSamples) noexcept
{
    for (auto& wander : wanders)
        wander.advance(numSamples);

    thermal.advance(numSamples);
}

float AnalogDrift::oscillatorWander(int voice, int oscillator) const noexcept
{
    if (!valid(voice, oscillator))
        return 0.0f;

    const auto index = (static_cast<std::size_t>(voice) * AgeModel::kMaxOscillatorsPerVoice) +
                       static_cast<std::size_t>(oscillator);
    return wanders[index].value();
}

float AnalogDrift::pitchOffsetCents(const AgeModel& age, int voice, int oscillator) const noexcept
{
    return age.oscTuningCents(voice, oscillator) +
           age.driftDepthCents() * oscillatorWander(voice, oscillator) +
           age.thermalDepthCents() * thermal.value();
}

} // namespace relic::dsp
