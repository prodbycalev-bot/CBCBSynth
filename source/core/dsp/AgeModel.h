#pragma once

#include "core/util/Rng.h"

#include <array>
#include <cstdint>
#include <vector>

namespace relic::dsp
{

/** Component variance: the "Age" and "Unit" model from the brief §5.
 *
 *  Two controls drive it. `global.unit` is a seed that picks one reproducible set of component
 *  deviations — one physical instrument off the production line. `global.age` scales how far those
 *  deviations reach, from a factory-fresh unit at 0% to a badly drifted one at 100%.
 *
 *  Deviations are drawn once, when the unit seed changes, and stored normalised to -1..1. The age
 *  scaling is applied in the accessors as a single multiply, so automating or modulating Age costs
 *  nothing per block and never redraws. That matters: redrawing would make Age a value that
 *  changes the instrument's identity rather than how worn it is, and sweeping it would sound like
 *  random retuning instead of ageing.
 *
 *  Each field draws from its own seeded stream, keyed by a name. Adding a field later therefore
 *  leaves every existing field's values untouched — with one shared stream, inserting a draw would
 *  shift everything after it and silently change every existing preset's character.
 *
 *  Accessors are RT-safe: no allocation, no locks, one multiply and an array read. `prepare`
 *  allocates and belongs on the message thread.
 */
class AgeModel
{
public:
    /** Oscillators per voice that get an independent tuning error. Four covers the widest engine
        in the roster (the PS-3300-style divide-down engine is modelled per voice, not per
        oscillator), and the array is small enough to keep inline. */
    static constexpr int kMaxOscillatorsPerVoice = 4;

    // ------------------------------------------------------------------------------- magnitudes
    //
    // These are the physical deviations at Age = 100%. They are design targets, chosen to be
    // clearly audible without sounding broken, NOT measurements of any original instrument — I
    // have no measured data for these machines, and inventing a provenance comment would be worse
    // than admitting that. Phase 4 onward revises them per engine against listening tests, and
    // DSP_NOTES records any that come to rest on a real measurement.

    /** Oscillator tuning error. Two oscillators 8 cents apart beat slowly and audibly, which is
        most of what an aged polysynth sounds like; much more reads as a broken instrument. */
    static constexpr float kMaxOscTuningCents = 8.0f;

    /** Filter cutoff spread between voices, as a ratio. 12% is about two semitones, enough that
        voices answer a chord slightly differently. */
    static constexpr float kMaxFilterCutoffDeviation = 0.12f;

    /** Resonance spread. Kept smaller than cutoff: a resonance deviation near self-oscillation is
        the difference between a voice that rings and one that does not. */
    static constexpr float kMaxFilterResonanceDeviation = 0.06f;

    /** Per-voice VCA gain. 0.8 dB, expressed as a ratio, keeps a chord from sounding gated. */
    static constexpr float kMaxVcaGainDeviation = 0.096f; // ~0.8 dB

    /** Envelope timing spread. Discrete RC components vary more than anything else on an old
        board, and it is what makes a chord's attack sound human rather than quantised. */
    static constexpr float kMaxEnvelopeTimeDeviation = 0.15f;

    /** Noise floor at Age 0 and Age 100, in dBFS. Age 0 is effectively silent; Age 100 is audible
        under a quiet passage without being a hiss. */
    static constexpr float kNoiseFloorAtZeroDb = -120.0f;
    static constexpr float kNoiseFloorAtFullDb = -78.0f;

    /** Channel crosstalk at Age 100, as a linear ratio (-48 dB). */
    static constexpr float kMaxCrosstalkRatio = 0.004f;

    /** Slow pitch drift at Age 100: depth in cents and rate in Hz. A period of roughly 12 seconds
        is slow enough to be felt as instability rather than heard as vibrato. */
    static constexpr float kMaxDriftDepthCents = 4.0f;
    static constexpr float kDriftRateHz = 0.08f;

    // ------------------------------------------------------------------------------- lifecycle

    /** Sizes the per-voice table and draws deviations for the current seed. Allocates. */
    void prepare(int numVoices, std::uint32_t newSeed);

    /** Redraws every deviation for a new unit. Does not allocate: `prepare` already sized the
        table. Structural — a different unit is a different instrument, so this goes through the
        command FIFO rather than being called from the audio thread. */
    void reseed(std::uint32_t newSeed) noexcept;

    /** Age as the parameter expresses it, 0–100%. Clamped. RT-safe. */
    void setAgePercent(float agePercent) noexcept;

    [[nodiscard]] float agePercent() const noexcept { return age * 100.0f; }

    [[nodiscard]] int numVoices() const noexcept { return static_cast<int>(voices.size()); }

    [[nodiscard]] std::uint32_t unitSeed() const noexcept { return seed; }

    // ------------------------------------------------------------------------------- accessors
    //
    // All RT-safe. Out-of-range indices return the neutral value rather than reading out of
    // bounds: a voice allocator bug should not become a crash in release.

    /** Additive tuning error in cents for one oscillator of one voice. */
    [[nodiscard]] float oscTuningCents(int voice, int oscillator) const noexcept;

    /** Multiplicative factor on the voice's filter cutoff. 1.0 at Age 0. */
    [[nodiscard]] float filterCutoffRatio(int voice) const noexcept;

    /** Multiplicative factor on the voice's filter resonance. 1.0 at Age 0. */
    [[nodiscard]] float filterResonanceRatio(int voice) const noexcept;

    /** Multiplicative factor on the voice's output gain. 1.0 at Age 0. */
    [[nodiscard]] float vcaGainRatio(int voice) const noexcept;

    /** Multiplicative factor on the voice's envelope times. 1.0 at Age 0. */
    [[nodiscard]] float envelopeTimeRatio(int voice) const noexcept;

    /** Noise floor as a linear amplitude, interpolated in dB between the two constants above. */
    [[nodiscard]] float noiseFloorGain() const noexcept;

    /** Crosstalk between channels as a linear ratio. 0 at Age 0. */
    [[nodiscard]] float crosstalkRatio() const noexcept;

    /** Depth of the slow drift in cents. 0 at Age 0. The drift oscillator itself lives with the
        oscillator that uses it; this is only how far it may reach. */
    [[nodiscard]] float driftDepthCents() const noexcept;

    /** Per-voice drift phase offset in turns (0–1), so voices do not drift in lockstep. Does not
        scale with Age: the phases are a property of the unit, and the depth is what Age scales. */
    [[nodiscard]] float driftPhaseOffset(int voice) const noexcept;

private:
    /** One voice's deviations, each normalised to roughly -1..1. */
    struct Deviations
    {
        std::array<float, kMaxOscillatorsPerVoice> oscTuning{};
        float filterCutoff = 0.0f;
        float filterResonance = 0.0f;
        float vcaGain = 0.0f;
        float envelopeTime = 0.0f;
        float driftPhase = 0.0f;
    };

    void draw() noexcept;

    [[nodiscard]] bool validVoice(int voice) const noexcept
    {
        return voice >= 0 && voice < static_cast<int>(voices.size());
    }

    std::vector<Deviations> voices;
    std::uint32_t seed = 0;

    /** Age as 0–1, which is what every accessor multiplies by. */
    float age = 0.0f;
};

} // namespace relic::dsp
