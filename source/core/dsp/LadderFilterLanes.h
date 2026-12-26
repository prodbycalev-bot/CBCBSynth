#pragma once

#include "DspMath.h"
#include "LadderFilter.h"
#include "core/util/Denormals.h"

#include <xsimd/xsimd.hpp>

#include <algorithm>
#include <array>
#include <cstddef>

namespace relic::dsp
{

/** Four floats processed together: SSE2 on x86_64, NEON on arm64 (ADR-008, lanes of 4). */
using FloatLanes = xsimd::make_sized_batch_t<float, 4>;

/** fastTanh() on four values at once: the same fit, clamp and order of operations. */
[[nodiscard]] inline FloatLanes fastTanh(FloatLanes x) noexcept
{
    const auto c = xsimd::clip(x, FloatLanes(-kFastTanhClamp), FloatLanes(kFastTanhClamp));
    const auto y = c * c;
    const auto p = 1.0f + y * (FastTanhFit::kP1 + y * (FastTanhFit::kP2 + y * FastTanhFit::kP3));
    const auto q = 1.0f + y * (FastTanhFit::kQ1 + y * (FastTanhFit::kQ2 + y * FastTanhFit::kQ3));
    return c * p / q;
}

/** Four transistor ladders side by side, one voice per SIMD lane (ADR-008).
 *
 *  Exactly LadderFilter's algorithm — the linear ZDF seed, the capped Newton solve on the feedback,
 *  the committing pass, the anti-denormal DC in the equation — written over FloatLanes instead of
 *  float. Each lane has its own cutoff, resonance, drive and state; they share only the iteration
 *  count. LadderFilter's documentation is the reference for why each step is there; this class adds
 *  nothing to it.
 *
 *  Why it exists: one ladder's cost is latency, eight tanh evaluations in series per sample, each
 *  waiting for the last (docs/PERFORMANCE.md). Four independent voices in the lanes of one register
 *  run four such chains in the time of one, so the cost per voice falls by up to four times while
 *  the arithmetic per voice is unchanged.
 *
 *  Lanes are fully independent: SIMD arithmetic is lane-wise, so what one lane is fed or set to
 *  cannot change another lane's output by a single bit (tested). An unused lane costs the same as
 *  a used one; an engine with a voice count that is not a multiple of four pays for the rest.
 *
 *  Settings are per lane and meant to be updated per block; setting them every sample works and is
 *  benchmarked, at the cost of a scalar tan() per lane.
 */
class LadderFilterLanes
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
        for (auto& stage : state)
            stage = FloatLanes(0.0f);
    }

    /** Clears one lane's state, for a voice starting in it. The other lanes are untouched. */
    void resetLane(int lane) noexcept
    {
        for (auto& stage : state)
            stage = withLane(stage, lane, 0.0f);
    }

    void setCutoff(int lane, float hz) noexcept
    {
        const auto i = index(lane);
        cutoffHz[i] = hz;

        const auto g = tptCoefficient(hz, sampleRate);
        const auto bigG = g / (1.0f + g);
        const auto gSquared = bigG * bigG;

        bigGs[i] = bigG;
        bigGsToTheFourth[i] = gSquared * gSquared;
    }

    /** Normalised 0..1, mapped onto 0..LadderFilter::kMaxResonance as LadderFilter does. */
    void setResonance(int lane, float normalised) noexcept
    {
        resonances[index(lane)] = std::clamp(normalised, 0.0f, 1.0f) * LadderFilter::kMaxResonance;
    }

    void setDrive(int lane, float newDrive) noexcept
    {
        const auto i = index(lane);
        drives[i] = std::clamp(newDrive, LadderFilter::kMinDrive, LadderFilter::kMaxDrive);
        inverseDrives[i] = 1.0f / drives[i];
    }

    void setSolverIterations(int iterations) noexcept
    {
        solverIterations = std::clamp(iterations, 0, LadderFilter::kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff(int lane) const noexcept { return cutoffHz[index(lane)]; }

    [[nodiscard]] float resonanceRaw(int lane) const noexcept { return resonances[index(lane)]; }

    [[nodiscard]] float currentDrive(int lane) const noexcept { return drives[index(lane)]; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    /** One sample for each of the four lanes. */
    [[nodiscard]] FloatLanes processSample(FloatLanes x) noexcept
    {
        const auto bigG = FloatLanes::load_unaligned(bigGs.data());
        const auto bigGToTheFourth = FloatLanes::load_unaligned(bigGsToTheFourth.data());
        const auto resonance = FloatLanes::load_unaligned(resonances.data());
        const auto drive = FloatLanes::load_unaligned(drives.data());
        const auto inverseDrive = FloatLanes::load_unaligned(inverseDrives.data());

        // Exact linear ZDF solution, used as the Newton starting point (LadderFilter::processSample).
        const auto oneMinusG = 1.0f - bigG;
        const auto s1 = oneMinusG * state[0];
        const auto s2 = oneMinusG * state[1];
        const auto s3 = oneMinusG * state[2];
        const auto s4 = oneMinusG * state[3];

        const auto gSquared = bigG * bigG;
        const auto gCubed = gSquared * bigG;
        const auto stateSum = gCubed * s1 + gSquared * s2 + bigG * s3 + s4;

        // Part of the equation, not of the seed: see LadderFilter for why.
        const auto input = x + kAntiDenormalDc;

        const auto linearY4 = (bigGToTheFourth * input + stateSum) / (1.0f + resonance * bigGToTheFourth);

        auto u = input - resonance * linearY4;

        for (auto iteration = 0; iteration < solverIterations; ++iteration)
        {
            auto stageInput = u;
            auto derivative = FloatLanes(1.0f);

            for (auto stage = 0; stage < kNumStages; ++stage)
            {
                const auto t = fastTanh(drive * stageInput);
                derivative *= 1.0f - t * t;

                const auto s = state[static_cast<std::size_t>(stage)];
                stageInput = bigG * (t * inverseDrive - s) + s;
            }

            const auto f = u - input + resonance * stageInput;
            const auto fPrime = 1.0f + resonance * bigGToTheFourth * derivative;

            // fPrime >= 1 in every lane, as in LadderFilter: no division to guard.
            u -= f / fPrime;
        }

        // Final pass commits the state.
        auto stageInput = u;

        for (auto stage = 0; stage < kNumStages; ++stage)
        {
            auto& s = state[static_cast<std::size_t>(stage)];
            const auto saturated = fastTanh(drive * stageInput) * inverseDrive;
            const auto v = bigG * (saturated - s);
            const auto y = v + s;

            s = y + v;
            stageInput = y;
        }

        return stageInput;
    }

private:
    static constexpr int kNumStages = LadderFilter::kNumStages;

    using LaneArray = std::array<float, kNumLanes>;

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
    LaneArray bigGs{};
    LaneArray bigGsToTheFourth{};
    LaneArray resonances{};
    LaneArray drives{ 1.0f, 1.0f, 1.0f, 1.0f };
    LaneArray inverseDrives{ 1.0f, 1.0f, 1.0f, 1.0f };

    // One, as LadderFilter, and for the same measured reason.
    int solverIterations = 1;

    std::array<FloatLanes, kNumStages> state{};
};

} // namespace relic::dsp
