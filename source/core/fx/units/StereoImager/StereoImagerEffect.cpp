#include "StereoImagerEffect.h"

#include "core/dsp/DspMath.h"
#include "core/fx/EffectFactory.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

/** The widest setting, and why Output only cuts. A full-scale signal that is all side (left and
    right in opposite phase) is the imager's worst case: Width multiplies it, and Bass Mono's
    highpass passes each full-scale step whole and overshoots a little. With the rack's hardest test
    input that peaks at 3.85 at 175 %, under the rack's limit of 4, and 4.40 at 200 %; an Output that
    could boost would multiply either. Output is a trim, to take back what widening adds. */
constexpr float kMaxWidthPercent = 175.0f;

constexpr std::array<EffectParam, StereoImagerEffect::kNumParams> kParams{ {
    { .name = "Width",
      .range = ParamRange::linear(0.0f, kMaxWidthPercent),
      .defaultPlain = 100.0f,
      .unit = ParamUnit::Percent },
    { .name = "Bass Mono",
      .range = ParamRange::integral(0, 1),
      .defaultPlain = 0.0f,
      .type = ParamType::Bool },
    { .name = "Bass Freq",
      .range = ParamRange{ 20.0f, 500.0f, 0.4f, 0.0f },
      .defaultPlain = 120.0f,
      .unit = ParamUnit::Hertz },
    { .name = "Balance",
      .range = ParamRange::linear(-100.0f, 100.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Percent },
    { .name = "Output",
      .range = ParamRange::linear(-12.0f, 0.0f),
      .defaultPlain = 0.0f,
      .unit = ParamUnit::Decibels },
} };

constexpr EffectDescriptor kDescriptor{
    .id = "stereoImager",
    .displayName = "Stereo Imager",
    .category = "Utility",
    .defaultMixPercent = 100.0f,
    .params = kParams,
};

constexpr double kGlideMs = 20.0;

} // namespace

const EffectDescriptor& StereoImagerEffect::describe() noexcept
{
    return kDescriptor;
}

void StereoImagerEffect::prepare(double sampleRate, int /*maxBlockSize*/)
{
    const auto rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    bassCut.prepare(rate);
    bassCut.setQ(dsp::StateVariableFilter::kButterworthQ);
    glide = static_cast<float>(-std::expm1(-1.0 / (kGlideMs * 0.001 * rate)));
    bassHz = 0.0f;
    reset();
}

void StereoImagerEffect::reset() noexcept
{
    bassCut.reset();
    width = -1.0f;
}

void StereoImagerEffect::process(std::span<const float> values,
                                 const EffectContext& /*context*/,
                                 std::span<float> left,
                                 std::span<float> right) noexcept
{
    const auto widthTarget = values[kWidth] * 0.01f;
    const auto bassMono = values[kBassMono] >= 0.5f;
    const auto balance = values[kBalance] * 0.01f;
    const auto leftTarget = std::min(1.0f, 1.0f - balance);
    const auto rightTarget = std::min(1.0f, 1.0f + balance);
    const auto outputTarget = dsp::dbToGain(values[kOutput]);

    if (const auto hz = values[kBassFreq]; std::abs(hz - bassHz) > 0.01f)
    {
        bassHz = hz;
        bassCut.setCutoff(bassHz);
    }

    // The first block starts at its targets: nothing to glide from.
    if (width < 0.0f)
    {
        width = widthTarget;
        leftGain = leftTarget;
        rightGain = rightTarget;
        output = outputTarget;
    }

    const auto n = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        width += glide * (widthTarget - width);
        leftGain += glide * (leftTarget - leftGain);
        rightGain += glide * (rightTarget - rightGain);
        output += glide * (outputTarget - output);

        const auto mid = 0.5f * (left[i] + right[i]);
        auto side = 0.5f * (left[i] - right[i]);

        // The filter runs whether or not it is used, so switching Bass Mono on mid-note starts from
        // a settled state rather than a click.
        const auto highSide = bassCut.processSample(side).highpass;
        side = (bassMono ? highSide : side) * width;

        left[i] = (mid + side) * leftGain * output;
        right[i] = (mid - side) * rightGain * output;
    }
}

RELIC_REGISTER_EFFECT(StereoImagerEffect)

} // namespace relic
