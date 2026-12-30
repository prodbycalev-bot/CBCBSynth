#pragma once

#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A mid/side stereo imager: the side signal scaled by Width, optionally high-passed so the bass
    stays mono, then a balance and an output gain.

    Mid = (L + R) / 2 and Side = (L - R) / 2; L' = Mid + Side', R' = Mid - Side'. Width scales Side
    from 0 (mono) through 100 % (unchanged) to 175 %; Mid is never touched, so the mono sum is the
    same at every width. Bass Mono puts a 12 dB/oct Butterworth highpass at Bass
    Freq on Side: below it the image narrows to the centre, as mastering engineers do to keep a
    record's low end in phase. Balance attenuates one side linearly, leaving the other at unity;
    Output is a trim, 0 to -12 dB.
    Width, Balance and Output glide over 20 ms so automation does not zip.
*/
class StereoImagerEffect final : public Effect
{
public:
    enum Param
    {
        kWidth,
        kBassMono,
        kBassFreq,
        kBalance,
        kOutput,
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
    dsp::StateVariableFilter bassCut;
    float glide = 1.0f;
    float width = -1.0f;
    float leftGain = 1.0f;
    float rightGain = 1.0f;
    float output = 1.0f;
    float bassHz = 0.0f;
};

} // namespace relic
