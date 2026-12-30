#pragma once

#include "core/dsp/DelayLine.h"
#include "core/dsp/Saturator.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/Effect.h"

#include <array>

namespace relic
{

/** A rotating-speaker cabinet: a crossover splits the signal between a spinning horn (highs) and a
    spinning drum (lows), each heard by two microphones, so both pitch (Doppler) and level
    (directivity) wobble at the rotors' speeds, with the two sides out of step.

    The crossover is a fourth-order Linkwitz-Riley at 800 Hz, two Butterworth sections per band,
    whose bands sum to an allpass. For a rotor at angle theta from a microphone, the path is
    shortest and the sound loudest when it points at the microphone:
        delay = base - depth x cos theta,      gain = 1 - am x (1 - cos theta) / 2,
    so a tone's pitch moves by a share 2 pi f_rotor x depth of itself. The two microphones sit Width
    x 180 degrees apart. Speed picks Slow, Fast or Stop (a brake); each rotor's speed moves toward
    its target as a one-pole with its own time constant, the drum's much longer than the horn's, so
    switching speed is heard as the rotors spinning up and down. Ramp scales both time constants
    from half to twice. Drive is the cabinet amplifier's overdrive, a first-order ADAA tanh with
    unity small-signal gain and 12 dB of headroom, so 0 dB is clean. Balance trades horn against drum.
*/
class RotaryEffect final : public Effect
{
public:
    enum Param
    {
        kSpeed,
        kRamp,
        kDrive,
        kBalance,
        kWidth,
        kNumParams
    };

    enum class Speed
    {
        Slow,
        Fast,
        Stop
    };

    /** Rotor speeds, Hz, of a classic two-speed cabinet: horn 50 and 400 rpm, drum 40 and 340. */
    static constexpr std::array<double, 2> kHornHz{ 0.83, 6.7 };
    static constexpr std::array<double, 2> kDrumHz{ 0.67, 5.67 };

    /** One-pole time constants at Ramp 50 %, seconds: the light horn spins up in about a second,
        the heavy drum takes several. */
    static constexpr double kHornTau = 0.6;
    static constexpr double kDrumTau = 3.0;

    /** Doppler depth, ms: a horn mouth swinging about 15 cm (0.44 ms at 343 m/s); the drum's
        rotating baffle moves the sound less. */
    static constexpr float kHornDopplerMs = 0.44f;
    static constexpr float kDrumDopplerMs = 0.2f;

    /** Level modulation depth: the horn is directional (about 10 dB front to back), the drum less
        so (about 6 dB). */
    static constexpr float kHornAm = 0.7f;
    static constexpr float kDrumAm = 0.5f;

    static constexpr float kCrossoverHz = 800.0f;

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    /** The rotors' current speeds, Hz: for tests and a future speed display. */
    [[nodiscard]] double hornRateHz() const noexcept { return hornHz; }

    [[nodiscard]] double drumRateHz() const noexcept { return drumHz; }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

private:
    struct Mic
    {
        dsp::DelayLine horn;
        dsp::DelayLine drum;
    };

    std::array<dsp::StateVariableFilter, 2> lowpass;
    std::array<dsp::StateVariableFilter, 2> highpass;
    std::array<Mic, 2> mics;
    dsp::FirstOrderAdaa<dsp::TanhCurve> drive;
    double sampleRate = 48000.0;
    double hornHz = kHornHz[0];
    double drumHz = kDrumHz[0];
    double hornPhase = 0.0;
    double drumPhase = 0.25; // the rotors are not in step
    float driveNow = -1.0f;
    float driveGlide = 1.0f;
};

} // namespace relic
