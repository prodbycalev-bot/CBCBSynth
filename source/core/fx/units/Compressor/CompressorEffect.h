#pragma once

#include "core/fx/Effect.h"

namespace relic
{

/** A compressor with three characters, by how they detect level and how they let go.

      - Opto: RMS detection, a wide 12 dB knee, and a release that lengthens the longer and deeper
              it has been compressing, as a light cell's resistance recovers slowly after a long
              exposure.
      - VCA:  RMS detection, a 6 dB knee, release exactly as set.
      - FET:  peak detection and a 2 dB knee: fast and assertive.
    Detectors are calibrated to a sine's peak, so a sine of peak level L dBFS is detected as L in
    every character, and the static curve is the same for all three; only the knee and timing
    differ. Stereo is linked: both sides get the gain the louder one asks for.

    Gain reduction is smoothed in dB, with Attack while it deepens and Release while it recovers
    (the smooth decoupled detector in Giannoulis, Massberg and Reiss, "Digital Dynamic Range
    Compressor Design: A Tutorial and Analysis", JAES 2012).

    Not yet: an external sidechain input and the gain reduction as a mod source (RELIC-043).
*/
class CompressorEffect final : public Effect
{
public:
    enum Param
    {
        kCharacter,
        kThreshold,
        kRatio,
        kAttack,
        kRelease,
        kMakeup,
        kNumParams
    };

    enum class Character
    {
        Opto,
        Vca,
        Fet
    };

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

    /** The static curve: gain reduction in dB (<= 0) for a detected level, with a soft knee. */
    [[nodiscard]] static float
    gainReductionDb(float levelDb, float thresholdDb, float ratio, float kneeDb) noexcept;

    /** The current gain reduction in dB, for tests and, later, for a meter. */
    [[nodiscard]] float currentGainReductionDb() const noexcept { return reductionDb; }

private:
    double sampleRate = 48000.0;
    float meanSquare = 0.0f; ///< RMS detector state
    float reductionDb = 0.0f;
    float optoMemory = 0.0f; ///< Opto: how much it has been compressing lately, 0..1
    float makeupGain = -1.0f;
    float smoothing = 1.0f;
};

} // namespace relic
