#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"
#include "core/util/Rng.h"

#include <array>

namespace relic
{

/** A bucket-brigade chorus and ensemble: short swept delay lines between band-limiting filters,
    with the device's clock noise.

    Modes, by topology (the hardware each nods to is in docs/DSP_NOTES/Effects.md):
      - I:        one line per side, triangle sweep.
      - II:       one line per side, sine sweep, 1.6 x deeper.
      - I + II:   both of the above summed, the second sweeping 1.68 x faster.
      - Ensemble: three lines per side, sweeps 120 degrees apart, each with a fast vibrato added.
      - Dual:     two lines per side at rates 1 : 1.41, offset in delay.
    Width sets the right side's sweep phase from in step with the left (mono) to opposite (wide).

    A BBD passes its signal through an anti-aliasing filter before the line and a reconstruction
    filter after it; both are 12 dB/oct state-variable lowpasses at Tone, 24 dB/oct in all. Noise
    is the line's clock and thermal hiss, scaled by an envelope of the input: a compander, which
    every such chorus used to keep that hiss down, makes the hiss rise and fall with the signal.
*/
class BbdChorusEffect final : public Effect
{
public:
    enum Param
    {
        kMode,
        kRate,
        kDepth,
        kTone,
        kNoise,
        kWidth,
        kNumParams
    };

    enum class Mode
    {
        One,
        Two,
        OnePlusTwo,
        Ensemble,
        Dual
    };

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

private:
    static constexpr int kMaxTaps = 3;

    struct Side
    {
        dsp::DelayLine line;
        dsp::StateVariableFilter preFilter;
        dsp::StateVariableFilter postFilter;
    };

    std::array<Side, 2> sides;
    double sampleRate = 48000.0;
    std::array<double, kMaxTaps> phases{}; ///< each tap's sweep, in cycles
    double vibratoPhase = 0.0;             ///< Ensemble's fast vibrato, cycles
    float depthNow = 0.0f;                 ///< ramped across each block
    float envelope = 0.0f;                 ///< compander's level detector
    float tone = 0.0f;
    Rng noise{ 0x5eedbbdULL };
};

} // namespace relic
