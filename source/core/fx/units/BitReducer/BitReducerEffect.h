#pragma once

#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"
#include "core/util/Rng.h"

#include <array>

namespace relic
{

/** A vintage sampler's converter: the input resampled to Rate by sample-and-hold and quantised to
    Bits, as the early 12-bit drum samplers and 8-bit computers did.

    Rate is a phase accumulator, so any rate is exact on average: the held value changes Rate times
    a second. With Filter off, content above Rate / 2 folds back, the aliasing those machines are
    loved for (a 10 kHz tone at a 12 kHz rate sounds at 2 kHz). With Filter on, a 24 dB/oct lowpass
    (two Butterworth sections, -6 dB) at 0.45 x Rate goes before the hold and another after it, the anti-alias
   and reconstruction filters of a well-behaved converter. Jitter moves each sampling instant by up to half a
   period. Companded quantises in mu-law (mu = 255, ITU-T G.711) instead of linearly: finer steps for quiet
    signals, coarser for loud ones, as 8-bit telephone-grade converters did.
*/
class BitReducerEffect final : public Effect
{
public:
    enum Param
    {
        kBits,
        kRate,
        kMode,
        kFilter,
        kJitter,
        kNumParams
    };

    enum class Mode
    {
        Linear,
        Companded
    };

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    /** One sample quantised to @p bits (1 to 24) in @p mode: the converter's transfer curve. */
    [[nodiscard]] static float quantise(float x, float bits, Mode mode) noexcept;

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

private:
    struct Side
    {
        std::array<dsp::StateVariableFilter, 2> antiAlias;
        std::array<dsp::StateVariableFilter, 2> reconstruction;
        float held = 0.0f;
    };

    std::array<Side, 2> sides;
    Rng jitterRng{ 0x5a3b1e };
    double sampleRate = 48000.0;
    double phase = 1.0;
    double nextJitter = 0.0;
    float filterHz = 0.0f;
};

} // namespace relic
