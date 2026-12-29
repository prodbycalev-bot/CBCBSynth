#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A tape echo: one playback head per side over a loop of tape, feeding back through the
    record path.

    Each repeat passes through what the tape does to it: a low cut and a high cut (the heads' and
    the electronics' bandwidth), a low-frequency "head bump" (the playback head's resonance with the
    tape's wavelength, a few dB around 90 Hz) and tape saturation, a tanh that also keeps feedback
    above 100 % from running away. Wow (slow, ~0.6 Hz) and flutter (~7 Hz) sweep the delay time as
    an uneven transport does, and a change of Time glides to the new value as a tape speed change
    would, with the same pitch bend, rather than jumping.

    Sync replaces Time with a note value at the host's tempo. Spread delays the right side by up
    to 30 ms more than the left.

    TODO(phase-6): the multi-head mode (several playback heads at fixed ratios of the loop, as the
    hardware's head-selector patterns). Tracked as RELIC-038.
*/
class TapeDelayEffect final : public Effect
{
public:
    enum Param
    {
        kTime,
        kSync,
        kFeedback,
        kLowCut,
        kHighCut,
        kWow,
        kFlutter,
        kSaturation,
        kHeadBump,
        kSpread,
        kNumParams
    };

    /** The longest delay: Sync 1/1 at 60 bpm, with room for Spread and wow. */
    static constexpr float kMaxDelaySeconds = 4.5f;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

    /** The delay Time and Sync ask for, in seconds, before Spread and modulation. */
    [[nodiscard]] static float targetSeconds(std::span<const float> values, double bpm) noexcept;

private:
    struct Side
    {
        dsp::DelayLine line;
        dsp::StateVariableFilter lowCut;
        dsp::StateVariableFilter highCut;
        dsp::StateVariableFilter bump;
        float delaySamples = 0.0f; ///< glides towards the target
        double wowPhase = 0.0;
        double flutterPhase = 0.0;
    };

    std::array<Side, 2> sides;
    double sampleRate = 48000.0;
    float lowCutHz = 0.0f;
    float highCutHz = 0.0f;
    float glide = 0.0f; ///< one-pole coefficient of the time glide
    bool settled = false;
};

} // namespace relic
