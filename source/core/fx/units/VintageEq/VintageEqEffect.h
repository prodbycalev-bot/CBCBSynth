#pragma once

#include "core/fx/Effect.h"

#include <array>
#include <numbers>

namespace relic
{

/** A vintage equaliser with two faces.

    Program: the passive program equaliser's controls. Low Boost is a resonant second-order shelf
    at Low Freq (Q 1, so it bumps just above its corner); Low Atten is a first-order shelf cut a
    half octave higher. Used together they give the famous shape: a lift at the bottom and a dip
    just above it. High Boost is a peak at High Freq with High Width from sharp to broad; High Atten
    a second-order shelf cut at Atten Freq.

    Console: a three-band channel strip: a low shelf at 100 Hz, a peaking mid with its own frequency
    and Q, and a high shelf at 10 kHz.

    Both end in a gentle output stage, c tanh(x / c) with c = 1.9, the makeup amplifier running out
    of headroom: -0.05 dB at -12 dBFS, -0.2 dB at -6 dBFS, and bounded at +5.6 dBFS. Then Output.

    All bands are bilinear biquads, prewarped at their own frequency, so a peak's gain is exact at
    its centre and a shelf's midpoint is exactly half its gain in dB at its corner. Coefficients are
    recomputed once per block, when a value has changed.
*/
class VintageEqEffect final : public Effect
{
public:
    enum Param
    {
        kMode,
        kLowFreq,
        kLowBoost,
        kLowAtten,
        kHighFreq,
        kHighWidth,
        kHighBoost,
        kAttenFreq,
        kHighAtten,
        kConsoleLow,
        kMidFreq,
        kMidGain,
        kMidQ,
        kConsoleHigh,
        kOutput,
        kNumParams
    };

    static constexpr std::array<float, 4> kLowFrequencies{ 20.0f, 30.0f, 60.0f, 100.0f };
    static constexpr std::array<float, 7> kHighFrequencies{ 3000.0f,  4000.0f,  5000.0f, 8000.0f,
                                                            10000.0f, 12000.0f, 16000.0f };
    static constexpr std::array<float, 3> kAttenFrequencies{ 5000.0f, 10000.0f, 20000.0f };

    /** Low Atten's corner over Low Freq: half an octave up. */
    static constexpr float kAttenCornerRatio = std::numbers::sqrt2_v<float>;

    static constexpr float kConsoleLowHz = 100.0f;
    static constexpr float kConsoleHighHz = 10000.0f;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

    /** A biquad: b0..b2 over a0 = 1, a1, a2. Public so the tests can evaluate the same design. */
    struct Coefficients
    {
        float b0 = 1.0f;
        float b1 = 0.0f;
        float b2 = 0.0f;
        float a1 = 0.0f;
        float a2 = 0.0f;
    };

    [[nodiscard]] static Coefficients lowShelf(float hz, float gainDb, float q, double sampleRate) noexcept;
    [[nodiscard]] static Coefficients highShelf(float hz, float gainDb, float q, double sampleRate) noexcept;
    [[nodiscard]] static Coefficients peak(float hz, float gainDb, float q, double sampleRate) noexcept;
    [[nodiscard]] static Coefficients firstOrderLowShelf(float hz, float gainDb, double sampleRate) noexcept;

    static constexpr int kBands = 4;

private:
    struct Biquad
    {
        Coefficients c;
        std::array<float, 2> s1{}; ///< per channel, transposed direct form II
        std::array<float, 2> s2{};
    };

    void design(std::span<const float> values) noexcept;

    std::array<Biquad, kBands> bands;
    std::array<float, kNumParams> designedFor{};
    double sampleRate = 48000.0;
    bool designed = false;
};

} // namespace relic
