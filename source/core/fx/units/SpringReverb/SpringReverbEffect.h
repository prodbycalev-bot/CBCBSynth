#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"
#include "core/util/Rng.h"

#include <array>

namespace relic
{

/** A spring reverb: three springs, each a dispersive delay loop.

    A wave on a coiled spring travels at a speed that rises with frequency, so an impulse arrives
    as a falling chirp, and returns every trip along the spring: the "drip". Each spring here is a
    loop of a chain of kStages first-order allpasses with coefficient -Drip (a spectral delay filter,
    after Välimäki, Parker and Abel, "Parametric spring reverberation effect", JAES 58(7), 2010), a
    transit delay, and a Tone lowpass, fed back with the gain that gives a T60 of Decay.

    A first-order allpass with coefficient a delays by (1 - a^2) / (1 + 2 a cos w + a^2) samples;
    with a negative, low frequencies are delayed more than high, kStages times over. That is what
    makes the chirp: at Drip 100 % the lows trail the highs by about 15 ms on every trip.

    Length scales the three springs' transit times together, from half to one and a half times;
    it glides, so turning it bends the tail rather than clicking. The order of the parameters puts
    Length, Decay and Tone where the plate has Size, Decay and Damping, so the editor's REVERB panel
    drives each reverb alike.

    Shake kicks the tank: whenever it rises, a short burst of noise, as large as the rise, excites
    all three springs, as a knock on the amplifier does. Map an envelope or a macro to it to play
    the crash.
*/
class SpringReverbEffect final : public Effect
{
public:
    enum Param
    {
        kDrip,
        kLength,
        kDecay,
        kTone,
        kShake,
        kWidth,
        kLowCut,
        kNumParams
    };

    static constexpr int kSprings = 3;
    static constexpr int kStages = 100;

    /** Drip's coefficient range: a = -(kMinDrip + Drip x (kMaxDrip - kMinDrip)). */
    static constexpr float kMinDrip = 0.4f;
    static constexpr float kMaxDrip = 0.8f;

    /** Each spring's transit time, ms: unequal so their trips do not line up. */
    static constexpr std::array<float, kSprings> kTransitMs{ 33.7f, 39.1f, 45.3f };

    static constexpr float kMaxLength = 1.5f;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

    /** The dispersion chain's coefficient for a Drip setting. */
    [[nodiscard]] static float coefficientFor(float dripPercent) noexcept
    {
        return -(kMinDrip + dripPercent * 0.01f * (kMaxDrip - kMinDrip));
    }

    /** The chain's group delay in samples at @p hz, from its coefficient. */
    [[nodiscard]] static double chainDelaySamples(float coefficient, double hz, double sampleRate) noexcept;

private:
    struct Spring
    {
        std::array<float, kStages> state{};
        dsp::DelayLine transit;
        dsp::StateVariableFilter tone;
        float last = 0.0f;
        float transitSamples = 0.0f; ///< at Length 100 %
    };

    std::array<Spring, kSprings> springs;
    std::array<dsp::StateVariableFilter, 2> lowCut;
    double sampleRate = 48000.0;
    float toneHz = 0.0f;
    float lowCutHz = 0.0f;
    float lengthNow = -1.0f;
    float lengthGlide = 1.0f;
    float lastShake = -1.0f;
    float shakeEnvelope = 0.0f;
    float shakeDecay = 0.0f;
    Rng noise{ 0x5b12a6ULL };
};

} // namespace relic
