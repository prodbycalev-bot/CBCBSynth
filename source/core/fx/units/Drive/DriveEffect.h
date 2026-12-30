#pragma once

#include "core/dsp/Saturator.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A drive stage: gain into one of five anti-aliased curves, a tone control, and a level.

    Modes, by curve (all first-order ADAA, docs/DSP_NOTES/Effects.md):
      - Tube:       tanh around a built-in operating point, so it clips its two half-waves
                    unequally and adds even harmonics, as a single-ended triode stage does.
      - Tape:       tanh between pre-emphasis and its exact inverse, so the highs saturate first.
      - Transistor: the hard rail.
      - Diode:      the exponential knee of a diode pair.
      - Fold:       the triangle wavefolder.
    Bias adds to the operating point of every mode. The curve's value at the operating point is
    subtracted, and a 10 Hz highpass removes what DC the asymmetry leaves, so silence stays at 0.

    Small-signal gain equals Drive in every mode: the curve's slope at the operating point is
    divided out. Level then sets the output; it stops at 0 dB, so the stage never boosts past what
    its curve can reach.

    ADAA delays the wet path by half a sample, so the slot's mix crossfades it against a dry path
    half a sample early. At a 50 % mix that is a gentle comb whose first notch is at the Nyquist
    frequency (-6 dB at 12 kHz at 48 kHz); a drive is normally used at 100 %.
*/
class DriveEffect final : public Effect
{
public:
    enum Param
    {
        kMode,
        kDrive,
        kBias,
        kTone,
        kLevel,
        kNumParams
    };

    enum class Mode
    {
        Tube,
        Tape,
        Transistor,
        Diode,
        Fold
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
    /** One channel's state for every mode, so a mode change needs no allocation. */
    struct Channel
    {
        dsp::FirstOrderAdaa<dsp::TanhCurve> tanh;
        dsp::FirstOrderAdaa<dsp::HardClipCurve> clip;
        dsp::FirstOrderAdaa<dsp::ExponentialClipCurve> diode;
        dsp::FirstOrderAdaa<dsp::TriangleFoldCurve> fold;
        dsp::StateVariableFilter tone;
        float preLow = 0.0f; ///< pre-emphasis one-pole state
        float deLow = 0.0f;  ///< de-emphasis one-pole state
        float dcIn = 0.0f;   ///< DC blocker state
        float dcOut = 0.0f;
    };

    [[nodiscard]] static float shape(Channel& channel, Mode mode, float x, float operatingPoint) noexcept;

    std::array<Channel, 2> channels;
    double sampleRate = 48000.0;
    float smoothing = 1.0f; ///< per-sample one-pole coefficient for gain, bias and level
    float driveGain = -1.0f;
    float bias = 0.0f;
    float level = 0.0f;
    float toneHz = 0.0f;
    float preG = 0.0f; ///< pre-emphasis one-pole coefficient
    float deG = 0.0f;  ///< de-emphasis one-pole coefficient
    float dcR = 0.0f;  ///< DC blocker pole
    Mode lastMode = Mode::Tube;
};

} // namespace relic
