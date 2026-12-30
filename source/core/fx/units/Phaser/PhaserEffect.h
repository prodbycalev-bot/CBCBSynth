#pragma once

#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A phaser: a cascade of first-order allpass stages swept by an LFO, mixed back with its input
    so the stages' phase shift cuts notches that move with the sweep.

    Stages sets 4, 6, 8 or 12 stages: two notches per four stages. The two voicings follow the two
    best-known pedal designs (docs/DSP_NOTES/Effects.md): Classic sweeps a narrower range and keeps
    its feedback gentle, as the four-stage script-logo pedal; Deep sweeps wider and lets feedback
    reach full strength, as the colour control of the four-stage OTA pedal.
    Feedback goes through a soft limiter, so the output stays bounded at any setting.

    The output already holds the dry signal (half input, half cascade), so the slot's mix blends
    the phased sound with the untouched input, as a phaser's blend knob does.
*/
class PhaserEffect final : public Effect
{
public:
    enum Param
    {
        kStages,
        kRate,
        kDepth,
        kCentre,
        kFeedback,
        kVoicing,
        kWidth,
        kNumParams
    };

    static constexpr int kMaxStages = 12;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

    /** The allpass coefficient for a stage whose phase shift is -90 degrees at @p hz. */
    [[nodiscard]] static float coefficientFor(float hz, double sampleRate) noexcept;

private:
    struct Side
    {
        std::array<float, kMaxStages> state{};
        float last = 0.0f; ///< the cascade's last output, for feedback
    };

    std::array<Side, 2> sides;
    double sampleRate = 48000.0;
    double phase = 0.0; ///< LFO, cycles
};

} // namespace relic
