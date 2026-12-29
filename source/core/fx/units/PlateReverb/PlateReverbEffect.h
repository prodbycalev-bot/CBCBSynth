#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A plate reverb: the figure-of-eight tank network J. Dattorro published as a plate model
    ("Effect Design, Part 1", JAES 45(9), 1997), with its delay lengths and output taps.

    Mono in (the sum of both sides, as the paper), through a pre-delay, a bandwidth lowpass and
    four input diffusers, into two cross-coupled tank halves. Each half is a modulated allpass, a
    delay, a damping lowpass, a gain of Decay, a second allpass and a delay. Fourteen taps across
    both halves make the left and right outputs, which is where the plate's dense, decorrelated
    stereo comes from.

    Size scales every length together, from half to one and a half times the paper's plate; it
    glides, with fractional reads, so turning it bends the tail instead of clicking. Width blends
    the outputs from mono to the full stereo of the taps; Low Cut thins the wet signal's lows.
*/
class PlateReverbEffect final : public Effect
{
public:
    enum Param
    {
        kPreDelay,
        kSize,
        kDecay,
        kDamping,
        kBandwidth,
        kModulation,
        kWidth,
        kLowCut,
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

    /** The tank's feedback gain for a Decay setting (0..100 %). */
    [[nodiscard]] static float decayGain(float decayPercent) noexcept;

private:
    /** A delay of `length` (in the paper's samples, scaled), read fractionally. */
    struct Delay
    {
        dsp::DelayLine line;
        float length = 0.0f;
    };

    /** A Schroeder allpass, v = x - g v[n-L], y = g v + v[n-L]: allpass for any g in (-1, 1). */
    struct Allpass
    {
        dsp::DelayLine line;
        float length = 0.0f;
        float gain = 0.0f;
    };

    [[nodiscard]] static float allpass(Allpass& a, float x, float scale, float extra = 0.0f) noexcept;

    double sampleRate = 48000.0;
    float rateScale = 1.0f; ///< this sample rate over the paper's 29761 Hz
    float scaleNow = 1.0f;  ///< glided Size x rateScale

    dsp::DelayLine preDelay;
    float bandwidthState = 0.0f;
    std::array<Allpass, 4> diffusers;

    std::array<Allpass, 2> modulated; ///< tank input allpasses, left and right halves
    std::array<Delay, 2> firstDelay;
    std::array<float, 2> damping{};
    std::array<Allpass, 2> decayDiffuser;
    std::array<Delay, 2> secondDelay;

    std::array<dsp::StateVariableFilter, 2> lowCut;
    float lowCutHz = 0.0f;
    double lfoPhase = 0.0;
};

} // namespace relic
