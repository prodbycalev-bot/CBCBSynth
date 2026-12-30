#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** An algorithmic hall: an eight-line feedback delay network (Jot and Chaigne, "Digital delay
    networks for designing artificial reverberators", AES 90th Convention, 1991).

    Each line's output passes through a damping lowpass and a gain that gives exactly the set
    Decay (T60) at low frequencies, g = 10^(-3 L / (T60 fs)) for a line of L samples, and a T60
    that Damping shortens at 8 kHz, by the same amount at every sample rate; the eight are mixed by a scaled
   Hadamard matrix, which is orthogonal and so adds no energy, and fed back. Because every line loses energy
   at the rate its length calls for, every mode of the network decays at the same T60.

    In front: a pre-delay and four allpass diffusers per side, which thicken the onset. The left
    input feeds lines 0-3 and the right 4-7; the left output sums the even lines and the right the
    odd ones, with signs, so the two sides are decorrelated. Mod sweeps four of the lines slowly,
    which breaks up the metallic ringing a static network has. Size scales every line together and
    glides, as the plate's does.
*/
class HallEffect final : public Effect
{
public:
    enum Param
    {
        kPreDelay,
        kSize,
        kDecay,
        kDamping,
        kDiffusion,
        kModulation,
        kWidth,
        kLowCut,
        kNumParams
    };

    static constexpr int kLines = 8;

    /** Line lengths at Size 100 %, ms: mutually prime in samples at the usual rates, spread over
        a little more than an octave so the modes are dense. */
    static constexpr std::array<float, kLines> kLineMs{
        37.1f, 41.9f, 46.3f, 51.7f, 57.1f, 63.7f, 69.9f, 77.3f
    };

    static constexpr float kMinSize = 0.5f;
    static constexpr float kMaxSize = 2.0f;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

private:
    struct Line
    {
        dsp::DelayLine delay;
        float damping = 0.0f; ///< lowpass state
    };

    struct Diffuser
    {
        dsp::DelayLine line;
        float length = 0.0f;
    };

    std::array<Line, kLines> lines;
    std::array<std::array<Diffuser, 4>, 2> diffusers;
    std::array<dsp::DelayLine, 2> preDelay;
    std::array<dsp::StateVariableFilter, 2> lowCut;
    std::array<double, 4> modPhase{};
    double sampleRate = 48000.0;
    float sizeNow = -1.0f;
    float sizeGlide = 1.0f;
    float lowCutHz = 0.0f;
};

} // namespace relic
