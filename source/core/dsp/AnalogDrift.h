#pragma once

#include "AgeModel.h"
#include "DriftSource.h"

#include <cstdint>
#include <vector>

namespace relic::dsp
{

/** The analog drift model from the brief §5: per-voice tuning tolerance, slow random pitch drift,
 *  and a temperature-style wander, all seeded from the unit.
 *
 *  Three parts, added in cents:
 *
 *  - **Tolerance**: AgeModel's static tuning error per oscillator. Drawn once per unit.
 *  - **Drift**: each oscillator's own wander (a DriftSource per voice and oscillator). Independent
 *    between oscillators, so two oscillators of one voice beat at a slowly changing rate, which is
 *    most of what an old polysynth's "life" is.
 *  - **Thermal**: one slower wander shared by every oscillator of the unit, as a warming room
 *    moves the whole instrument together. It never beats; it detunes against the rest of a mix.
 *
 *  Age scales the depths (AgeModel); the wanders themselves run at Age 0 too, at zero depth, so
 *  raising Age reveals a wander that was already in progress rather than starting one.
 *
 *  **Use.** Once per block: `advance (numSamples)`, then `pitchOffsetCents (age, voice, osc)` for
 *  each oscillator. A wander's slope is at most 2 per segment, so at Age 100 and 48 kHz the
 *  offset moves at most 0.0095 cents between blocks of 128 samples, and 0.3 cents between blocks
 *  of 4096. Neither is audible as a step, so per-sample evaluation would buy nothing.
 *
 *  **Determinism.** Every source is seeded from (unit, voice, oscillator) by name, and advances
 *  by integer samples, so a render is identical at any block size and the same unit always
 *  wanders the same way. It runs from `prepare` or `reset`, whatever the voices are doing.
 *
 *  Not modelled: warm-up after power-on (an instrument that starts badly out of tune and settles
 *  over minutes would make a session's first take sound different from its second), and the
 *  temperature dependence of the exponential converter's scale, which detunes high notes more
 *  than low ones. Either can be added as a further named stream without changing these.
 */
class AnalogDrift
{
public:
    /** Sizes the per-voice sources and seeds them for the unit. Allocates. */
    void prepare(double sampleRate, int numVoices, std::uint32_t unitSeed);

    /** Restarts every wander for a new unit. Does not allocate. Structural, like
        AgeModel::reseed: a different unit is a different instrument. */
    void reseed(std::uint32_t unitSeed) noexcept;

    /** Restarts every wander for the same unit, from the beginning. Does not allocate. */
    void reset() noexcept { reseed(seed); }

    /** Moves every wander on by @p numSamples. RT-safe. */
    void advance(int numSamples) noexcept;

    /** One oscillator's own wander, in -1..1. Out-of-range indices give 0. RT-safe. */
    [[nodiscard]] float oscillatorWander(int voice, int oscillator) const noexcept;

    /** The shared temperature-style wander, in -1..1. RT-safe. */
    [[nodiscard]] float thermalWander() const noexcept { return thermal.value(); }

    /** Tolerance + drift + thermal for one oscillator, in cents, scaled by @p age. RT-safe. */
    [[nodiscard]] float pitchOffsetCents(const AgeModel& age, int voice, int oscillator) const noexcept;

    [[nodiscard]] int numVoices() const noexcept
    {
        return static_cast<int>(wanders.size()) / AgeModel::kMaxOscillatorsPerVoice;
    }

    [[nodiscard]] std::uint32_t unitSeed() const noexcept { return seed; }

private:
    [[nodiscard]] bool valid(int voice, int oscillator) const noexcept
    {
        return voice >= 0 && voice < numVoices() && oscillator >= 0 &&
               oscillator < AgeModel::kMaxOscillatorsPerVoice;
    }

    /** One source per voice and oscillator, voice-major. */
    std::vector<DriftSource> wanders;
    DriftSource thermal;
    std::uint32_t seed = 0;
};

} // namespace relic::dsp
