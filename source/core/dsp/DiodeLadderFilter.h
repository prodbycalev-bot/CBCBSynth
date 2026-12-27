#pragma once

#include "DspMath.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace relic::dsp
{

/** Four-pole diode ladder lowpass, ZDF/TPT, with the diode pairs' tanh in every coupling.
 *
 *  What separates it from the transistor ladder (LadderFilter) is that its stages are not
 *  buffered. In a transistor ladder each stage drives the next through a transistor, so the four
 *  one-poles are independent and their poles coincide. In a diode ladder each capacitor is joined
 *  to its neighbours through diode pairs, so every stage loads the one before it, the four poles
 *  spread apart, and the filter has a softer knee, a different resonance and a much larger loss
 *  of bass as resonance rises. Those are the character this models.
 *
 *  This is a model of the coupled diode-ladder structure, not of one instrument's measured circuit.
 *  The capacitor ratios, the diodes' operating point and any input or feedback scaling of a
 *  particular original are not modelled; docs/DSP_NOTES for the engine that voices it records what
 *  it changes, and the listening checklist decides.
 *
 *  ## Model
 *
 *  Equal sections, node voltages v1..v4, the input u = x - k * v4, and the diode pairs' current as
 *  phi(z) = tanh(drive * z) / drive:
 *
 *      v1' = wc * (phi(u  - v1) - phi(v1 - v2))
 *      v2' = wc * (phi(v1 - v2) - phi(v2 - v3))
 *      v3' = wc * (phi(v2 - v3) - phi(v3 - v4))
 *      v4' = wc *  phi(v3 - v4)
 *
 *  Linearised, the open loop is 1 / D(p) with p = s / wc and
 *
 *      D(p) = p^4 + 7 p^3 + 15 p^2 + 10 p + 1
 *
 *  whose poles sit at -0.121, -1, -2.347 and -3.532 times wc. Its phase reaches -180 degrees where
 *  Im D(jw) = 10 w - 7 w^3 = 0, at w0 = sqrt(10/7) = 1.19523, and there D(j w0) = -901/49, so the
 *  loop self-oscillates at k = 901/49 = 18.388 (tools/dsp/diode_ladder.py derives all of this).
 *
 *  **Cutoff** is defined as the self-oscillation frequency, so a resonant diode ladder plays the
 *  note it is set to. Under the bilinear transform an analog frequency lands exactly where it is
 *  prewarped to, so the section coefficient is tan(pi * fc / fs) / w0 and the linear filter
 *  oscillates exactly at fc at any sample rate.
 *
 *  ## Solving it
 *
 *  Trapezoidal integration of all four nodes at once: each node is v = g * f(v) + s, with s its
 *  integrator state. The unknowns are coupled through their neighbours and, by the feedback,
 *  through the last node to the first, so the solve is four-dimensional rather than the
 *  transistor ladder's scalar one.
 *
 *  Newton on G(v) = v - g * f(v) - s. Its Jacobian is a symmetric tridiagonal matrix T plus one
 *  corner term, g * k * phi'(u - v1), coupling the first row to v4. T has a positive diagonal,
 *  non-positive off-diagonals and is strictly diagonally dominant, so the Thomas algorithm solves
 *  it with no pivoting, and the corner is folded in by Sherman-Morrison. Its denominator,
 *  1 + corner * (T^-1)_41, is at least 1, since T^-1 of such a matrix has no negative entry, so
 *  there is no division to guard.
 *
 *  The starting point is the exact solution of the linearised filter (phi(z) = z), which is one
 *  such linear solve. Iterations are capped (audio-thread rule 5) and settable, and
 *  DiodeLadderFilterTests measures what each is worth.
 *
 *  ## What is deliberately not corrected
 *
 *  DC gain is 1 / (1 + k), so at the edge of self-oscillation the passband is 25.8 dB down, against
 *  14 dB for the transistor ladder. That loss is the structure's own, and an engine that wants it
 *  compensated does so at its own level, as with LadderFilter.
 */
class DiodeLadderFilter
{
public:
    /** Self-oscillation frequency of the linear ladder in units of its section frequency:
        sqrt(10/7), where the open loop's phase crosses -180 degrees. */
    static constexpr double kOscillationRatio = 1.1952286093343936;

    /** Resonance at which the linear loop reaches unity gain: -D(j w0) = 901/49. */
    static constexpr float kSelfOscillationResonance = 901.0f / 49.0f;

    /** Headroom above self-oscillation, in the same proportion as LadderFilter's (4.5 over 4):
        saturation inside the loop lowers its gain, so a saturating ladder needs a little more
        than the linear threshold to sustain. */
    static constexpr float kMaxResonance = kSelfOscillationResonance * 1.125f;

    static constexpr float kSelfOscillationPoint = kSelfOscillationResonance / kMaxResonance;

    /** Drive bounds, as LadderFilter's: at the minimum the diode curve is linear to about 3e-5
        over the usable signal range. */
    static constexpr float kMinDrive = 0.01f;
    static constexpr float kMaxDrive = 24.0f;

    static constexpr int kMaxSolverIterations = 4;

    static constexpr int kNumStages = 4;

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        setCutoff(cutoffHz);
        reset();
    }

    void reset() noexcept { state = {}; }

    /** Cutoff is the self-oscillation frequency (see the class comment). */
    void setCutoff(float hz) noexcept
    {
        cutoffHz = hz;
        g = static_cast<float>(static_cast<double>(tptCoefficient(hz, sampleRate)) / kOscillationRatio);
    }

    /** Resonance as a parameter expresses it, 0..1, mapped onto 0..kMaxResonance. */
    void setResonance(float normalised) noexcept
    {
        resonance = std::clamp(normalised, 0.0f, 1.0f) * kMaxResonance;
    }

    void setDrive(float newDrive) noexcept
    {
        drive = std::clamp(newDrive, kMinDrive, kMaxDrive);
        inverseDrive = 1.0f / drive;
    }

    void setSolverIterations(int iterations) noexcept
    {
        // At least one: zero would leave the purely linear solve, which grows without bound
        // above the self-oscillation threshold instead of settling into a limit cycle.
        solverIterations = std::clamp(iterations, 1, kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff() const noexcept { return cutoffHz; }

    [[nodiscard]] float resonanceRaw() const noexcept { return resonance; }

    [[nodiscard]] float currentDrive() const noexcept { return drive; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    [[nodiscard]] float processSample(float x) noexcept
    {
        // The anti-denormal offset goes into the equation, not the starting guess, for the reason
        // LadderFilter gives: Newton converges to the solution of the equation it is solving.
        const auto input = x + kAntiDenormalDc;

        // Exact linearised solution: with phi(z) = z, G is linear in v, so one Newton step from
        // v = 0 lands on it.
        Vec v{};
        {
            const Vec unity{ 1.0f, 1.0f, 1.0f, 1.0f };
            const Vec rhs{ g * input + state[0], state[1], state[2], state[3] };
            v = solve(unity, rhs);
        }

        for (auto iteration = 0; iteration < solverIterations; ++iteration)
        {
            const auto e = evaluate(v, input);
            const Vec rhs{ -e.residual[0], -e.residual[1], -e.residual[2], -e.residual[3] };
            const auto step = solve(e.slopes, rhs);
            for (std::size_t i = 0; i < kStages; ++i)
                v[i] += step[i];
        }

        // Commit: the trapezoidal integrator's state moves to 2v - s.
        for (std::size_t i = 0; i < kStages; ++i)
            state[i] = 2.0f * v[i] - state[i];

        return v[3];
    }

private:
    static constexpr std::size_t kStages = 4;
    using Vec = std::array<float, kStages>;

    struct Evaluation
    {
        Vec residual; // G(v) = v - g f(v) - s
        Vec slopes;   // phi' at u - v1, v1 - v2, v2 - v3, v3 - v4
    };

    [[nodiscard]] Evaluation evaluate(const Vec& v, float input) const noexcept
    {
        const auto u = input - resonance * v[3];
        const Vec differences{ u - v[0], v[0] - v[1], v[1] - v[2], v[2] - v[3] };

        Vec currents{};
        Evaluation e{};
        for (std::size_t i = 0; i < kStages; ++i)
        {
            const auto t = fastTanh(drive * differences[i]);
            currents[i] = t * inverseDrive;
            e.slopes[i] = 1.0f - t * t;
        }

        const Vec f{
            currents[0] - currents[1], currents[1] - currents[2], currents[2] - currents[3], currents[3]
        };
        for (std::size_t i = 0; i < kStages; ++i)
            e.residual[i] = v[i] - g * f[i] - state[i];

        return e;
    }

    /** Solves J d = rhs for the Jacobian at diode slopes a0..a3 (see the class comment). */
    [[nodiscard]] Vec solve(const Vec& a, const Vec& rhs) const noexcept
    {
        // T: diagonal 1 + g(a0+a1), 1 + g(a1+a2), 1 + g(a2+a3), 1 + g a3; off-diagonals -g a1..a3.
        const Vec diagonal{
            1.0f + g * (a[0] + a[1]), 1.0f + g * (a[1] + a[2]), 1.0f + g * (a[2] + a[3]), 1.0f + g * a[3]
        };
        const std::array<float, 3> off{ -g * a[1], -g * a[2], -g * a[3] };

        // Thomas forward sweep, carrying two right-hand sides: rhs and the first unit vector.
        std::array<float, 3> upper{};
        Vec z{};
        Vec w{};
        auto pivot = diagonal[0];
        upper[0] = off[0] / pivot;
        z[0] = rhs[0] / pivot;
        w[0] = 1.0f / pivot;
        for (std::size_t i = 1; i < kStages; ++i)
        {
            pivot = diagonal[i] - off[i - 1] * upper[i - 1];
            if (i < kStages - 1)
                upper[i] = off[i] / pivot;
            z[i] = (rhs[i] - off[i - 1] * z[i - 1]) / pivot;
            w[i] = (-off[i - 1] * w[i - 1]) / pivot;
        }
        for (std::size_t i = kStages - 1; i-- > 0;)
        {
            z[i] -= upper[i] * z[i + 1];
            w[i] -= upper[i] * w[i + 1];
        }

        // Sherman-Morrison for the feedback corner at row 1, column 4.
        const auto corner = g * resonance * a[0];
        const auto scale = corner * z[3] / (1.0f + corner * w[3]);
        Vec d{};
        for (std::size_t i = 0; i < kStages; ++i)
            d[i] = z[i] - scale * w[i];
        return d;
    }

    double sampleRate = 48000.0;
    float cutoffHz = 1000.0f;
    float g = 0.0f;

    float resonance = 0.0f;
    float drive = 1.0f;
    float inverseDrive = 1.0f;

    // Two, measured one step at a time from the same state (DiodeLadderFilterTests): two land
    // within -129.6 dB of four in every condition tried, which is float round-off; one is -98.5 dB
    // when driven hard near the threshold.
    int solverIterations = 2;

    Vec state{};
};

} // namespace relic::dsp
