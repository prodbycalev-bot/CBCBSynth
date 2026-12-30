#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"
#include "core/util/Rng.h"

#include <array>

namespace relic
{

/** A bucket-brigade delay: the echo of a fixed chain of BBD stages clocked slower for longer
    delays, so its bandwidth falls as the time rises, and every repeat goes through it again.

    The chain has kStages stages and delays by stages / (2 x clock), so the clock is
    stages / (2 x delay). The anti-aliasing and reconstruction filters either side of it are
    12 dB/oct lowpasses tied to the clock at kClockShare of it, as a design sets them below the
    clock's Nyquist: at 600 ms the band ends near 2.7 kHz, at 100 ms it is wide open. Both filters
    are in the feedback loop, so each repeat is darker than the last.

    Low Cut and Tone are the repeats' own high-pass and low-pass, inside the loop after the chain,
    in the same places as the tape delay's (so the editor's DELAY panel drives both alike); Tone
    can only narrow the band further than the clock does.

    The loop saturates softly (a tanh, as a BBD's input stage clips), so Feedback above 100 %
    builds until the tanh holds it. Mod sweeps the delay slowly, the chorus of the hardware's
    modulation switch; a change of Time glides, as a clock change bends the pitch of the echoes.
    Noise is the chain's hiss, scaled by the input's envelope as a compander scales it.
*/
class BbdDelayEffect final : public Effect
{
public:
    enum Param
    {
        kTime,
        kSync,
        kFeedback,
        kLowCut,
        kTone,
        kMod,
        kNoise,
        kSpread,
        kNumParams
    };

    /** Two 4096-stage chips in series: the longest classic BBD delays. */
    static constexpr float kStages = 8192.0f;

    /** Filter corner as a share of the clock frequency. */
    static constexpr float kClockShare = 0.4f;

    static constexpr float kMaxDelaySeconds = 0.65f;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

    /** The delay in seconds for these values at @p bpm: Time, or Sync's note value. */
    [[nodiscard]] static float targetSeconds(std::span<const float> values, double bpm) noexcept;

    /** The filters' corner for a delay of @p seconds, before the sample rate's limit. */
    [[nodiscard]] static float bandwidthHz(float seconds) noexcept
    {
        return kClockShare * kStages / (2.0f * seconds);
    }

private:
    struct Side
    {
        dsp::DelayLine line;
        dsp::StateVariableFilter pre;
        dsp::StateVariableFilter post;
        dsp::StateVariableFilter lowCut;
        dsp::StateVariableFilter tone;
        float last = 0.0f;
    };

    std::array<Side, 2> sides;
    double sampleRate = 48000.0;
    float delayNow = -1.0f; ///< glided delay, seconds
    float glide = 1.0f;
    float cutoffNow = 0.0f;
    float lowCutHz = 0.0f;
    float toneHz = 0.0f;
    double modPhase = 0.0;
    float envelope = 0.0f;
    Rng noise{ 0xbbdde1a7ULL };
};

} // namespace relic
