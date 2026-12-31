#pragma once

#include "DspMath.h"
#include "FloatLanes.h"
#include "OtaCascadeFilter.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace relic::dsp
{

/** Four four-pole OTA cascades side by side, one voice per SIMD lane (ADR-008, RELIC-024).
 *
 *  Exactly OtaCascadeFilter's four-pole algorithm — the linear ZDF seed through the feedback
 *  limiter, the capped Newton solve with the limiter's term in the derivative, the committing pass,
 *  the anti-denormal DC in the equation — written over FloatLanes instead of float, in the same
 *  order of operations, so each lane's output is the scalar filter's bit for bit where the compiler
 *  does not contract the two differently (tested). OtaCascadeFilter's documentation is the reference
 *  for why each step is there; this class adds nothing to it.
 *
 *  Only the four-pole tap, because that is what the engines use; the two-pole tap stays scalar
 *  until something needs it, so a lane version nothing runs cannot drift (as RELIC-024 asked).
 *
 *  Each lane has its own cutoff, resonance, drive and feedback drive, and its own state; lanes
 *  share only the iteration count, and cannot affect each other (tested). Settings are meant to be
 *  updated per control block.
 */
class OtaCascadeFilterLanes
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

    /** Clears one lane's state; the other lanes are untouched. */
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
        cascadeGains[i] = gSquared * gSquared;
    }

    /** Normalised 0..1, mapped onto the four-pole range as OtaCascadeFilter does. */
    void setResonance(int lane, float normalised) noexcept
    {
        resonances[index(lane)] =
            std::clamp(normalised, 0.0f, 1.0f) * OtaCascadeFilter::kMaxResonanceFourPole;
    }

    void setDrive(int lane, float newDrive) noexcept
    {
        const auto i = index(lane);
        drives[i] = std::clamp(newDrive, OtaCascadeFilter::kMinDrive, OtaCascadeFilter::kMaxDrive);
        inverseDrives[i] = 1.0f / drives[i];
    }

    void setFeedbackDrive(int lane, float newDrive) noexcept
    {
        const auto i = index(lane);
        feedbackDrives[i] = std::clamp(newDrive, OtaCascadeFilter::kMinDrive, OtaCascadeFilter::kMaxDrive);
        inverseFeedbackDrives[i] = 1.0f / feedbackDrives[i];
    }

    void setSolverIterations(int iterations) noexcept
    {
        solverIterations = std::clamp(iterations, 0, OtaCascadeFilter::kMaxSolverIterations);
    }

    [[nodiscard]] float cutoff(int lane) const noexcept { return cutoffHz[index(lane)]; }

    [[nodiscard]] float resonanceRaw(int lane) const noexcept { return resonances[index(lane)]; }

    [[nodiscard]] int currentSolverIterations() const noexcept { return solverIterations; }

    /** One sample for each of the four lanes. */
    [[nodiscard]] FloatLanes processSample(FloatLanes x) noexcept
    {
        const auto bigG = FloatLanes::load_unaligned(bigGs.data());
        const auto cascadeGain = FloatLanes::load_unaligned(cascadeGains.data());
        const auto resonance = FloatLanes::load_unaligned(resonances.data());
        const auto drive = FloatLanes::load_unaligned(drives.data());
        const auto inverseDrive = FloatLanes::load_unaligned(inverseDrives.data());
        const auto feedbackDrive = FloatLanes::load_unaligned(feedbackDrives.data());
        const auto inverseFeedbackDrive = FloatLanes::load_unaligned(inverseFeedbackDrives.data());

        // The linear seed, with the state weights built and summed in OtaCascadeFilter's order.
        const auto oneMinusG = 1.0f - bigG;
        auto stateSum = FloatLanes(0.0f);

        for (auto stage = 0; stage < kNumStages; ++stage)
        {
            auto weight = FloatLanes(1.0f);
            for (auto remaining = stage + 1; remaining < kNumStages; ++remaining)
                weight *= bigG;

            stateSum += weight * oneMinusG * state[static_cast<std::size_t>(stage)];
        }

        // Part of the equation, not of the seed: see LadderFilter for why.
        const auto input = x + kAntiDenormalDc;

        const auto linearTap = (cascadeGain * input + stateSum) / (1.0f + resonance * cascadeGain);
        auto u = input - fastTanh(feedbackDrive * (resonance * linearTap)) * inverseFeedbackDrive;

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

            const auto scaled = resonance * stageInput;
            const auto limited = fastTanh(feedbackDrive * scaled);
            const auto f = u - input + limited * inverseFeedbackDrive;

            // fPrime >= 1 in every lane, as in OtaCascadeFilter: no division to guard.
            const auto fPrime = 1.0f + resonance * (1.0f - limited * limited) * cascadeGain * derivative;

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
    static constexpr int kNumStages = OtaCascadeFilter::kNumStages;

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
    LaneArray cascadeGains{};
    LaneArray resonances{};
    LaneArray drives{ 1.0f, 1.0f, 1.0f, 1.0f };
    LaneArray inverseDrives{ 1.0f, 1.0f, 1.0f, 1.0f };
    LaneArray feedbackDrives{ 1.0f, 1.0f, 1.0f, 1.0f };
    LaneArray inverseFeedbackDrives{ 1.0f, 1.0f, 1.0f, 1.0f };

    // One, as OtaCascadeFilter, and for the same measured reason.
    int solverIterations = 1;

    std::array<FloatLanes, kNumStages> state{};
};

} // namespace relic::dsp
