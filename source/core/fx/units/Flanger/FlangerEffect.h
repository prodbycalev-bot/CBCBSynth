#pragma once

#include "core/dsp/DelayLine.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A flanger: the input mixed with a copy whose short delay sweeps, a comb filter whose teeth
    move. Feedback sharpens the teeth; it passes through a soft limiter so they ring but never run
    away.

    Through-zero mode delays the dry path too, by Manual, and sweeps the wet one from zero to twice
    Manual: as the two delays cross, the comb's notches sweep all the way up and cancel, the sound
    of two tape machines with a hand on one reel's flange. At Depth 0 the two paths are then the
    same, and the output is the input delayed by Manual with no comb at all.
*/
class FlangerEffect final : public Effect
{
public:
    enum Param
    {
        kRate,
        kDepth,
        kManual,
        kFeedback,
        kThroughZero,
        kWidth,
        kNumParams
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
    struct Side
    {
        dsp::DelayLine wet;
        dsp::DelayLine dry; ///< through-zero's reference path
        float last = 0.0f;
    };

    std::array<Side, 2> sides;
    double sampleRate = 48000.0;
    double phase = 0.0;
};

} // namespace relic
