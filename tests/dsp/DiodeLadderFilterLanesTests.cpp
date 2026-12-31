// DiodeLadderFilterLanes: four diode ladders in the lanes of one SIMD register.
//
// The lane version claims to be DiodeLadderFilter's algorithm and nothing else, so the main test is a
// comparison: each lane against a scalar DiodeLadderFilter fed the same signal with the same settings,
// across the conditions that stress the solver (high drive, self-oscillation, audio-rate
// modulation). DiodeLadderFilterTests covers the sound itself, and this comparison carries it over
// to the lanes. The rest checks what only the lane version can get wrong: one lane leaking into another,
// resetting one voice, denormals, and real-time safety.

#include "DspTestUtils.h"

#include "core/dsp/DiodeLadderFilter.h"
#include "core/dsp/DiodeLadderFilterLanes.h"
#include "core/util/Denormals.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kLanes = DiodeLadderFilterLanes::kNumLanes;

struct LaneSettings
{
    float cutoffHz;
    float resonance;
    float drive;
};

/** Four voices that differ in every setting, one of them self-oscillating at maximum drive. */
constexpr std::array<LaneSettings, kLanes> kVoices{ {
    { 220.0f, 0.0f, 1.0f },
    { 1000.0f, 0.5f, 4.0f },
    { 4000.0f, DiodeLadderFilter::kSelfOscillationPoint, 8.0f },
    { 600.0f, 1.0f, DiodeLadderFilter::kMaxDrive },
} };

/** A different full-scale noise signal per lane. */
[[nodiscard]] std::array<std::vector<float>, kLanes> laneInputs(int samples, float amplitude)
{
    std::array<std::vector<float>, kLanes> inputs;
    for (auto lane = 0; lane < kLanes; ++lane)
    {
        Rng rng{ static_cast<std::uint64_t>(lane + 1) };
        auto& input = inputs[static_cast<std::size_t>(lane)];
        input.resize(static_cast<std::size_t>(samples));
        for (auto& sample : input)
            sample = amplitude * rng.nextBipolar();
    }
    return inputs;
}

[[nodiscard]] std::array<float, kLanes> toArray(FloatLanes values)
{
    std::array<float, kLanes> out{};
    values.store_unaligned(out.data());
    return out;
}

[[nodiscard]] FloatLanes laneInput(const std::array<std::vector<float>, kLanes>& inputs, std::size_t i)
{
    const std::array<float, kLanes> values{ inputs[0][i], inputs[1][i], inputs[2][i], inputs[3][i] };
    return FloatLanes::load_unaligned(values.data());
}

/** Renders every lane through DiodeLadderFilterLanes and through a scalar DiodeLadderFilter each, and
    returns the worst sample difference per lane. @p modulate sets cutoff and resonance every
    sample from a 3 Hz sweep, the audio-rate case.

    The sweep stays below self-oscillation (resonance up to 0.8, against a threshold of 0.889) and
    at or below 8 kHz. Above both, driven hard by noise, the diode ladder magnifies a last-bit
    difference: one input sample moved by one float ulp changes the scalar filter's later output by
    up to 0.16 (measured). There, two compilers that round one multiply-add differently disagree for
    that reason alone, as Apple clang's FMA in the scalar code and not the SIMD code did (CI run
    52989656614), so a comparison there tests rounding, not the port. The fixed lanes still include
    one at the self-oscillation point and one at full resonance and maximum drive. */
[[nodiscard]] std::array<double, kLanes> worstLaneDifference(int iterations, bool modulate, int samples)
{
    const auto inputs = laneInputs(samples, 0.8f);

    DiodeLadderFilterLanes lanes;
    lanes.prepare(kSampleRate);
    lanes.setSolverIterations(iterations);

    std::array<DiodeLadderFilter, kLanes> scalar;

    for (auto lane = 0; lane < kLanes; ++lane)
    {
        const auto& voice = kVoices[static_cast<std::size_t>(lane)];
        auto& filter = scalar[static_cast<std::size_t>(lane)];
        filter.prepare(kSampleRate);
        filter.setSolverIterations(iterations);

        lanes.setCutoff(lane, voice.cutoffHz);
        lanes.setResonance(lane, voice.resonance);
        lanes.setDrive(lane, voice.drive);
        filter.setCutoff(voice.cutoffHz);
        filter.setResonance(voice.resonance);
        filter.setDrive(voice.drive);
    }

    std::array<double, kLanes> worst{};

    for (auto i = 0; i < samples; ++i)
    {
        const auto index = static_cast<std::size_t>(i);

        if (modulate)
        {
            const auto lfo = 0.5 + 0.5 * std::sin(2.0 * std::numbers::pi * 3.0 * i / kSampleRate);
            for (auto lane = 0; lane < kLanes; ++lane)
            {
                const auto cutoff = static_cast<float>(80.0 * std::pow(25.0, lfo) * (1 + lane));
                const auto resonance = static_cast<float>(0.2 + 0.6 * lfo);
                lanes.setCutoff(lane, cutoff);
                lanes.setResonance(lane, resonance);
                scalar[static_cast<std::size_t>(lane)].setCutoff(cutoff);
                scalar[static_cast<std::size_t>(lane)].setResonance(resonance);
            }
        }

        const auto out = toArray(lanes.processSample(laneInput(inputs, index)));

        for (auto lane = 0; lane < kLanes; ++lane)
        {
            const auto l = static_cast<std::size_t>(lane);
            const auto expected = scalar[l].processSample(inputs[l][index]);
            worst[l] = std::max(worst[l], std::fabs(static_cast<double>(out[l]) - expected));
        }
    }

    return worst;
}
} // namespace

TEST_CASE("Every lane matches a scalar DiodeLadderFilter", "[dsp][diode][lanes]")
{
    // Not required to be bit-identical: a compiler may fuse a scalar multiply-add into an FMA and
    // not the vector one, or the other way round, on targets that have FMA. With the scalar code
    // fused and the vector code not (as Apple clang does), this sweep measured at most 1.2e-7 on
    // x86 (clang -march=haswell); the bound leaves a thousandfold headroom.
    for (const auto iterations : { 1, 2, DiodeLadderFilter::kMaxSolverIterations })
    {
        for (const auto modulate : { false, true })
        {
            const auto worst = worstLaneDifference(iterations, modulate, static_cast<int>(kSampleRate));
            for (auto lane = 0; lane < kLanes; ++lane)
            {
                const auto difference = worst[static_cast<std::size_t>(lane)];
                WARN(iterations << " iteration(s), " << (modulate ? "modulated" : "fixed") << ", lane "
                                << lane << ": worst difference from scalar " << difference);
                CHECK(difference < 1.0e-4);
            }
        }
    }
}

TEST_CASE("Diode lanes cannot affect each other", "[dsp][diode][lanes]")
{
    // Render once, then again with lane 2 fed and set completely differently. Lanes 0, 1 and 3
    // must not change by a single bit: SIMD arithmetic is lane-wise, and this proves nothing in
    // the class (a shared setting, a mixed-up index) breaks that.
    constexpr int kSamples = 24000;
    const auto inputs = laneInputs(kSamples, 0.8f);

    const auto render = [&](bool disturbLaneTwo)
    {
        DiodeLadderFilterLanes lanes;
        lanes.prepare(kSampleRate);
        for (auto lane = 0; lane < kLanes; ++lane)
        {
            const auto& voice = kVoices[static_cast<std::size_t>(lane)];
            lanes.setCutoff(lane, voice.cutoffHz);
            lanes.setResonance(lane, voice.resonance);
            lanes.setDrive(lane, voice.drive);
        }

        if (disturbLaneTwo)
        {
            lanes.setCutoff(2, 15000.0f);
            lanes.setResonance(2, 1.0f);
            lanes.setDrive(2, 20.0f);
        }

        std::vector<std::array<float, kLanes>> out(static_cast<std::size_t>(kSamples));
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            auto in = toArray(laneInput(inputs, i));
            if (disturbLaneTwo)
                in[2] = (i % 2 == 0) ? 1.0f : -1.0f;
            out[i] = toArray(lanes.processSample(FloatLanes::load_unaligned(in.data())));
        }
        return out;
    };

    const auto reference = render(false);
    const auto disturbed = render(true);

    auto laneTwoChanged = false;
    for (std::size_t i = 0; i < reference.size(); ++i)
    {
        REQUIRE(disturbed[i][0] == reference[i][0]);
        REQUIRE(disturbed[i][1] == reference[i][1]);
        REQUIRE(disturbed[i][3] == reference[i][3]);
        laneTwoChanged = laneTwoChanged || disturbed[i][2] != reference[i][2];
    }
    CHECK(laneTwoChanged);
}

TEST_CASE("Diode resetLane clears one voice and leaves the others running", "[dsp][diode][lanes]")
{
    DiodeLadderFilterLanes lanes;
    lanes.prepare(kSampleRate);
    for (auto lane = 0; lane < kLanes; ++lane)
    {
        // Low resonance: the diode ladder's passband falls as 1 / (1 + k), and the check below
        // needs a level well clear of the reset lane's.
        lanes.setCutoff(lane, 2000.0f);
        lanes.setResonance(lane, 0.1f);
    }

    for (auto i = 0; i < 4800; ++i)
        (void)lanes.processSample(FloatLanes(0.5f));

    const auto before = toArray(lanes.processSample(FloatLanes(0.0f)));
    lanes.resetLane(1);
    const auto after = toArray(lanes.processSample(FloatLanes(0.0f)));

    // Lane 1 restarts from silence: with zero input and zero state its output is only the
    // anti-denormal DC passed through the filter, far below anything audible.
    CHECK(std::fabs(after[1]) < 1.0e-15f);

    // The other lanes carry on decaying from where they were.
    for (const auto lane : { 0, 2, 3 })
    {
        const auto l = static_cast<std::size_t>(lane);
        CHECK(after[l] > 0.1f);
        CHECK(std::fabs(after[l] - before[l]) < 0.05f);
    }
}

TEST_CASE("Diode lane state stays out of the denormal range in silence", "[dsp][diode][lanes]")
{
    // The anti-denormal DC is in the equation, as in DiodeLadderFilter; check it survived the port in
    // every lane, at zero resonance and at self-oscillating resonance.
    DiodeLadderFilterLanes lanes;
    lanes.prepare(kSampleRate);
    for (auto lane = 0; lane < kLanes; ++lane)
    {
        lanes.setCutoff(lane, 1000.0f);
        lanes.setResonance(lane, lane % 2 == 0 ? 0.0f : 0.95f);
    }

    for (auto i = 0; i < 4096; ++i)
        (void)lanes.processSample(FloatLanes(0.5f));

    std::array<float, kLanes> last{};
    auto subnormalSeen = false;
    for (auto i = 0; i < static_cast<int>(kSampleRate * 10.0); ++i)
    {
        last = toArray(lanes.processSample(FloatLanes(0.0f)));
        for (const auto value : last)
            subnormalSeen = subnormalSeen || std::fpclassify(value) == FP_SUBNORMAL;
    }

    CHECK_FALSE(subnormalSeen);
    for (const auto value : last)
        CHECK(isHealthy(value));
}

TEST_CASE("DiodeLadderFilterLanes is RT-safe", "[dsp][diode][lanes][rt-safety]")
{
    DiodeLadderFilterLanes lanes;
    lanes.prepare(kSampleRate);

    std::vector<float> out(static_cast<std::size_t>(512) * kLanes);

    {
        const RtGuard::Scope scope;

        for (auto lane = 0; lane < kLanes; ++lane)
        {
            lanes.setCutoff(lane, 1200.0f * static_cast<float>(lane + 1));
            lanes.setResonance(lane, 0.7f);
            lanes.setDrive(lane, 3.0f);
        }
        lanes.setSolverIterations(2);

        for (std::size_t i = 0; i < out.size(); i += kLanes)
            lanes.processSample(FloatLanes(0.25f)).store_unaligned(out.data() + i);

        lanes.resetLane(3);
        lanes.reset();
    }

    CHECK(allFinite(out));
}
