#pragma once

#include "DiodeLadderFilter.h"
#include "DspMath.h"
#include "FloatLanes.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace relic::dsp
{

/** Four diode ladders side by side, one voice per SIMD lane (ADR-008, RELIC-026).
 *
 *  Exactly DiodeLadderFilter's algorithm — the linear seed solved through the same tridiagonal
 *  system, the capped Newton steps, Thomas with two right-hand sides and the Sherman-Morrison
 *  corner, the trapezoidal commit, the anti-denormal DC in the equation — written over FloatLanes
 *  instead of float, in the same order of operations, so each lane's output is the scalar
 *  filter's bit for bit where the compiler does not contract the two differently (tested).
 *  DiodeLadderFilter's documentation is the reference for why each step is there; this class
 *  adds nothing to it.
 *
 *  Each lane has its own cutoff, resonance and drive, and its own state; lanes share only the
 *  iteration count, and cannot affect each other (tested).
 */
class DiodeLadderFilterLanes
{
public:
    static constexpr int kNumLanes = 4;

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
        for (auto lane = 0; lane < kNumLanes; ++lane)
            setCutoff(lane, cutoffHz[index(lane)]);
        reset();
    }

    void reset() noexcept
    {
        for (auto& node : state)
            node = FloatLanes(0.0f);
    }

    /** Clears one lane's state; the other lanes are untouched. */
    void resetLane(int lane) noexcept
    {
        for (auto& node : state)
            node = withLane(node, lane, 0.0f);
    }

    /** Cutoff is the self-oscillation frequency, as DiodeLadderFilter's. */
    void setCutoff(int lane, float hz) noexcept
    {
        const auto i = index(lane);
        cutoffHz[i] = hz;
        gs[i] = static_cast<float>(static_cast<double>(tptCoefficient(hz, sampleRate)) /
                                   DiodeLadderFilter::kOscillationRatio);
    }

    /** Normalised 0..1, mapped onto 0..kMaxResonance as DiodeLadderFilter does. */
    void setResonance(int lane, float normalised) noexcept
    {
        resonances[index(lane)] = std::clamp(normalised, 0.0f, 1.0f) * DiodeLadderFilter::kMaxResonance;
    }

    void setDrive(int lane, float newDrive) noexcept
    {
        const auto i = index(lane);
        drives[i] = std::clamp(newDrive, DiodeLadderFilter::kMinDrive, DiodeLadderFilter::kMaxDrive);
        inverseDrives[i] = 1.0f / drives[i];
    }

    void setSolverIterations(int iterations) noexcept
    {
        solverIterations = std::clamp(iterations, 1, DiodeLadderFilter::kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff(int lane) const noexcept { return cutoffHz[index(lane)]; }

    [[nodiscard]] float resonanceRaw(int lane) const noexcept { return resonances[index(lane)]; }

    [[nodiscard]] float currentDrive(int lane) const noexcept { return drives[index(lane)]; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    /** One sample for each of the four lanes. */
    [[nodiscard]] FloatLanes processSample(FloatLanes x) noexcept
    {
        const Coefficients k{
            FloatLanes::load_unaligned(gs.data()),
            FloatLanes::load_unaligned(resonances.data()),
            FloatLanes::load_unaligned(drives.data()),
            FloatLanes::load_unaligned(inverseDrives.data()),
        };

        // Part of the equation, not of the seed: see LadderFilter for why.
        const auto input = x + kAntiDenormalDc;

        // Exact linearised solution, as in DiodeLadderFilter.
        Vec v{};
        {
            const auto one = FloatLanes(1.0f);
            const Vec unity{ one, one, one, one };
            const Vec rhs{ k.g * input + state[0], state[1], state[2], state[3] };
            v = solve(k, unity, rhs);
        }

        for (auto iteration = 0; iteration < solverIterations; ++iteration)
        {
            const auto e = evaluate(k, v, input);
            const Vec rhs{ -e.residual[0], -e.residual[1], -e.residual[2], -e.residual[3] };
            const auto step = solve(k, e.slopes, rhs);
            for (std::size_t i = 0; i < kStages; ++i)
                v[i] += step[i];
        }

        for (std::size_t i = 0; i < kStages; ++i)
            state[i] = 2.0f * v[i] - state[i];

        return v[3];
    }

private:
    static constexpr std::size_t kStages = 4;
    using Vec = std::array<FloatLanes, kStages>;
    using LaneArray = std::array<float, kNumLanes>;

    struct Coefficients
    {
        FloatLanes g;
        FloatLanes resonance;
        FloatLanes drive;
        FloatLanes inverseDrive;
    };

    struct Evaluation
    {
        Vec residual;
        Vec slopes;
    };

    [[nodiscard]] Evaluation evaluate(const Coefficients& k, const Vec& v, FloatLanes input) const noexcept
    {
        const auto u = input - k.resonance * v[3];
        const Vec differences{ u - v[0], v[0] - v[1], v[1] - v[2], v[2] - v[3] };

        Vec currents{};
        Evaluation e{};
        for (std::size_t i = 0; i < kStages; ++i)
        {
            const auto t = fastTanh(k.drive * differences[i]);
            currents[i] = t * k.inverseDrive;
            e.slopes[i] = 1.0f - t * t;
        }

        const Vec f{
            currents[0] - currents[1], currents[1] - currents[2], currents[2] - currents[3], currents[3]
        };
        for (std::size_t i = 0; i < kStages; ++i)
            e.residual[i] = v[i] - k.g * f[i] - state[i];

        return e;
    }

    /** DiodeLadderFilter::solve, per lane. */
    [[nodiscard]] static Vec solve(const Coefficients& k, const Vec& a, const Vec& rhs) noexcept
    {
        const auto g = k.g;
        const Vec diagonal{
            1.0f + g * (a[0] + a[1]), 1.0f + g * (a[1] + a[2]), 1.0f + g * (a[2] + a[3]), 1.0f + g * a[3]
        };
        const std::array<FloatLanes, 3> off{ -g * a[1], -g * a[2], -g * a[3] };

        std::array<FloatLanes, 3> upper{};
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

        const auto corner = g * k.resonance * a[0];
        const auto scale = corner * z[3] / (1.0f + corner * w[3]);
        Vec d{};
        for (std::size_t i = 0; i < kStages; ++i)
            d[i] = z[i] - scale * w[i];
        return d;
    }

    [[nodiscard]] static std::size_t index(int lane) noexcept
    {
        return static_cast<std::size_t>(std::clamp(lane, 0, kNumLanes - 1));
    }

    [[nodiscard]] static FloatLanes withLane(FloatLanes values, int lane, float value) noexcept
    {
        LaneArray scratch{};
        values.store_unaligned(scratch.data());
        scratch[index(lane)] = value;
        return FloatLanes::load_unaligned(scratch.data());
    }

    double sampleRate = 48000.0;

    LaneArray cutoffHz{ 1000.0f, 1000.0f, 1000.0f, 1000.0f };
    LaneArray gs{};
    LaneArray resonances{};
    LaneArray drives{ 1.0f, 1.0f, 1.0f, 1.0f };
    LaneArray inverseDrives{ 1.0f, 1.0f, 1.0f, 1.0f };

    // Two, as DiodeLadderFilter, and for the same measured reason.
    int solverIterations = 2;

    Vec state{};
};

} // namespace relic::dsp
