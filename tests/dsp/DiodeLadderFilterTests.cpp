// Diode ladder tests.
//
// The linear response is checked against the analog prototype 1 / (D(p) + k), with
// D(p) = p^4 + 7p^3 + 15p^2 + 10p + 1, mapped through the bilinear transform the filter uses: a
// digital frequency f lands at p = j w0 tan(pi f / fs) / tan(pi fc / fs). That mapping is exact for
// a TPT structure, so any difference larger than float round-off is a bug in the solve.
//
// Then the rest of CLAUDE.md's list: self-oscillation pitch tracking, DC, stability under
// audio-rate modulation, denormals, and a measurement of what each Newton iteration buys.

#include "DspTestUtils.h"

#include "core/dsp/DiodeLadderFilter.h"
#include "core/dsp/Oscillator.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kFftOrder = 15;

/** The prototype's closed-loop magnitude in dB at a digital frequency. */
[[nodiscard]] double predictedGainDb(double freqHz, double cutoffHz, double k)
{
    const auto warp = [](double f) { return std::tan(std::numbers::pi * f / kSampleRate); };
    const std::complex<double> p{ 0.0, DiodeLadderFilter::kOscillationRatio * warp(freqHz) / warp(cutoffHz) };
    const auto d = (((p + 7.0) * p + 15.0) * p + 10.0) * p + 1.0;
    return 20.0 * std::log10(1.0 / std::abs(d + k));
}

[[nodiscard]] float
gainDbAt(DiodeLadderFilter& filter, double freqHz, float amplitude = 0.05f, double settleSeconds = 0.5)
{
    filter.reset();

    Oscillator osc;
    osc.prepare(kSampleRate);
    osc.setShape(Oscillator::Shape::Sine);
    osc.setFrequency(static_cast<float>(freqHz));
    osc.reset(0.0f);

    const auto discard = static_cast<int>(kSampleRate * settleSeconds);
    for (auto i = 0; i < discard; ++i)
        (void)filter.processSample(amplitude * osc.nextSample());

    std::vector<float> out(1 << 14);
    for (auto& sample : out)
        sample = filter.processSample(amplitude * osc.nextSample());

    return gainToDb(rms(out) / (amplitude * 0.70710678f));
}

[[nodiscard]] DiodeLadderFilter makeLinearFilter(float cutoffHz, float resonance01)
{
    DiodeLadderFilter filter;
    filter.prepare(kSampleRate);
    filter.setDrive(DiodeLadderFilter::kMinDrive);
    filter.setCutoff(cutoffHz);
    filter.setResonance(resonance01);
    return filter;
}

/** Self-oscillation from one impulse, after half a second. */
[[nodiscard]] std::vector<float> selfOscillation(float cutoff, float drive, int iterations = -1)
{
    DiodeLadderFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(cutoff);
    filter.setResonance(1.0f);
    filter.setDrive(drive);
    if (iterations >= 0)
        filter.setSolverIterations(iterations);

    (void)filter.processSample(1.0f);
    for (auto i = 0; i < static_cast<int>(kSampleRate * 0.5); ++i)
        (void)filter.processSample(0.0f);

    std::vector<float> out(1 << kFftOrder);
    for (auto& sample : out)
        sample = filter.processSample(0.0f);
    return out;
}
} // namespace

TEST_CASE("Diode ladder matches its analog prototype", "[dsp][diodeladder]")
{
    auto worst = 0.0;
    for (const auto cutoff : { 500.0f, 2000.0f })
        for (const auto resonance01 : { 0.0f, 0.5f, 0.8f })
        {
            auto filter = makeLinearFilter(cutoff, resonance01);
            const auto k = static_cast<double>(resonance01 * DiodeLadderFilter::kMaxResonance);
            for (const auto ratio : { 0.1, 0.25, 0.5, 0.8, 1.0, 1.25, 2.0, 4.0 })
            {
                const auto freq = ratio * cutoff;
                const auto measured = static_cast<double>(gainDbAt(filter, freq));
                const auto predicted = predictedGainDb(freq, cutoff, k);
                worst = std::max(worst, std::fabs(measured - predicted));
                if (std::fabs(measured - predicted) > 0.02)
                    WARN("cutoff " << cutoff << ", resonance " << resonance01 << ", " << freq
                                   << " Hz: " << measured << " dB, predicted " << predicted);
                CHECK(std::fabs(measured - predicted) < 0.02);
            }
        }
    WARN("worst difference from the prototype over 48 points: " << worst << " dB");
}

TEST_CASE("Diode ladder loses far more bass with resonance than the transistor ladder", "[dsp][diodeladder]")
{
    // DC gain is 1 / (1 + k), and k reaches 18.4 at the threshold instead of 4.
    for (const auto resonance01 : { 0.0f, 0.5f, DiodeLadderFilter::kSelfOscillationPoint * 0.98f })
    {
        auto filter = makeLinearFilter(1000.0f, resonance01);
        constexpr float kDc = 0.1f;
        for (auto i = 0; i < 96000; ++i)
            (void)filter.processSample(kDc);

        std::vector<float> out(4096);
        for (auto& sample : out)
            sample = filter.processSample(kDc);

        const auto expected = kDc / (1.0f + resonance01 * DiodeLadderFilter::kMaxResonance);
        WARN("resonance " << resonance01 << ": DC " << dcOffset(out) << ", 1/(1+k) predicts " << expected
                          << " (" << gainToDb(expected / kDc) << " dB)");
        CHECK_THAT(dcOffset(out), Catch::Matchers::WithinRel(expected, 0.01f));
        CHECK(largestSampleStep(out) < 1.0e-6f);
    }
}

TEST_CASE("Diode ladder self-oscillation tracks its cutoff", "[dsp][diodeladder]")
{
    // At full resonance it runs a fixed interval flat of the cutoff (the pitch-against-resonance
    // test below shows why, and how the interval depends on resonance). What matters for playing
    // it is that the interval is the same at every pitch, so it follows the keyboard.
    constexpr float kCutoffs[] = { 55.0f, 110.0f, 440.0f, 1000.0f, 3000.0f, 8000.0f };
    std::vector<float> offsets;
    for (const auto cutoff : kCutoffs)
    {
        const auto out = selfOscillation(cutoff, 1.0f);
        REQUIRE(allFinite(out));
        const auto level = rms(out);
        REQUIRE(level > 0.01f);

        const auto measured = peakFrequencyHz(analyse(out, kSampleRate, kFftOrder), 20.0);
        const auto cents = ratioToCents(static_cast<float>(measured) / cutoff);
        WARN("cutoff " << cutoff << " Hz: oscillates at " << measured << " Hz (" << cents << " cents), level "
                       << gainToDb(level) << " dBFS");
        offsets.push_back(cents);
    }

    // Measured: -156 to -160 cents from 55 Hz to 3 kHz, -144 at 8 kHz, where the bilinear
    // warping of the four spread poles starts to show.
    const auto reference = offsets[2]; // 440 Hz
    for (std::size_t i = 0; i < offsets.size(); ++i)
        CHECK(std::abs(offsets[i] - reference) < (i + 1 == offsets.size() ? 25.0f : 8.0f));
    CHECK(reference < -100.0f);
    CHECK(reference > -220.0f);
}

TEST_CASE("Diode ladder oscillation pitch against resonance", "[dsp][diodeladder]")
{
    // The linear loop oscillates exactly at the cutoff, at the threshold. Above it, the diode
    // curves lower the loop's effective section frequency, so the oscillation runs flat by an
    // amount that grows with how far past the threshold the resonance is. It does not depend on
    // drive: the model is scale-invariant in drive, which changes the amplitude by 1/drive instead.
    auto previous = 1.0f;
    for (const auto ratio : { 1.005f, 1.02f, 1.05f, 1.125f })
    {
        DiodeLadderFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(440.0f);
        filter.setResonance(ratio * DiodeLadderFilter::kSelfOscillationResonance /
                            DiodeLadderFilter::kMaxResonance);
        filter.setDrive(1.0f);
        (void)filter.processSample(1.0f);
        for (auto i = 0; i < static_cast<int>(kSampleRate * 3.0); ++i)
            (void)filter.processSample(0.0f);

        std::vector<float> out(1 << kFftOrder);
        for (auto& sample : out)
            sample = filter.processSample(0.0f);
        REQUIRE(rms(out) > 1.0e-4f);

        const auto measured = peakFrequencyHz(analyse(out, kSampleRate, kFftOrder), 20.0);
        const auto cents = ratioToCents(static_cast<float>(measured) / 440.0f);
        WARN("k at " << ratio << " x threshold: " << measured << " Hz (" << cents << " cents), level "
                     << gainToDb(rms(out)) << " dBFS");

        CHECK(cents < previous);
        previous = cents;
    }

    // And the same interval at drive 1 and drive 8.
    const auto atDrive = [](float drive)
    {
        const auto out = selfOscillation(440.0f, drive);
        return ratioToCents(static_cast<float>(peakFrequencyHz(analyse(out, kSampleRate, kFftOrder), 20.0)) /
                            440.0f);
    };
    const auto one = atDrive(1.0f);
    const auto eight = atDrive(8.0f);
    WARN("full resonance at drive 1: " << one << " cents, at drive 8: " << eight << " cents");
    CHECK(std::abs(one - eight) < 2.0f);
}

TEST_CASE("Diode ladder rings down below self-oscillation", "[dsp][diodeladder]")
{
    DiodeLadderFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(1000.0f);
    filter.setResonance(DiodeLadderFilter::kSelfOscillationPoint * 0.9f);
    filter.setDrive(1.0f);

    (void)filter.processSample(1.0f);
    for (auto i = 0; i < static_cast<int>(kSampleRate * 2.0); ++i)
        (void)filter.processSample(0.0f);

    std::vector<float> out(4096);
    for (auto& sample : out)
        sample = filter.processSample(0.0f);

    WARN("below threshold after 2 s: " << gainToDb(rms(out)) << " dBFS");
    CHECK(rms(out) < 1.0e-4f);
}

TEST_CASE("Diode ladder Newton iterations: what each one buys", "[dsp][diodeladder]")
{
    // One step at a time from the same state: a copy of the four-iteration filter runs one sample
    // with fewer iterations and is compared with it, then the reference moves on. Comparing whole
    // runs instead would measure phase drift in a self-oscillation, not the solver.
    struct Condition
    {
        const char* name;
        float drive;
        float resonance01;
        bool selfOscillating;
    };

    constexpr Condition kConditions[] = { { "noise, drive 1, resonance 0.5", 1.0f, 0.5f, false },
                                          { "noise, drive 8, resonance 0.85", 8.0f, 0.85f, false },
                                          { "self-oscillating, drive 1", 1.0f, 1.0f, true },
                                          { "self-oscillating, drive 24", 24.0f, 1.0f, true } };

    constexpr int kReference = DiodeLadderFilter::kMaxSolverIterations;
    std::array<double, kReference> worst{};
    worst.fill(-400.0);

    for (const auto& c : kConditions)
    {
        DiodeLadderFilter reference;
        reference.prepare(kSampleRate);
        reference.setCutoff(700.0f);
        reference.setResonance(c.resonance01);
        reference.setDrive(c.drive);
        reference.setSolverIterations(kReference);

        Rng rng{ 3 };
        if (c.selfOscillating)
            (void)reference.processSample(1.0f);

        std::array<double, kReference> largest{};
        auto sumSquares = 0.0;
        constexpr int kSamples = 48000;
        for (auto i = 0; i < kSamples; ++i)
        {
            const auto x = c.selfOscillating ? 0.0f : 0.5f * rng.nextBipolar();
            auto exact = reference;
            const auto target = exact.processSample(x);
            for (auto iterations = 1; iterations < kReference; ++iterations)
            {
                auto trial = reference;
                trial.setSolverIterations(iterations);
                const auto error = std::fabs(static_cast<double>(trial.processSample(x) - target));
                auto& slot = largest[static_cast<std::size_t>(iterations)];
                slot = std::max(slot, error);
            }
            const auto y = static_cast<double>(reference.processSample(x));
            sumSquares += y * y;
        }

        const auto level = std::sqrt(sumSquares / kSamples);
        for (auto iterations = 1; iterations < kReference; ++iterations)
        {
            const auto index = static_cast<std::size_t>(iterations);
            const auto db = 20.0 * std::log10(std::max(largest[index], 1.0e-15) / level);
            worst[index] = std::max(worst[index], db);
            WARN(c.name << ", " << iterations << " iterations: worst one-step error " << db << " dB against "
                        << kReference << ", relative to the RMS");
        }
    }

    WARN("worst over all conditions: 1: " << worst[1] << " dB, 2: " << worst[2] << " dB, 3: " << worst[3]
                                          << " dB");

    // The default must be converged to float round-off.
    const DiodeLadderFilter defaults;
    CHECK(worst[static_cast<std::size_t>(defaults.currentSolverIterations())] < -100.0);
}

TEST_CASE("Diode ladder stays bounded under audio-rate modulation", "[dsp][diodeladder]")
{
    DiodeLadderFilter filter;
    filter.prepare(kSampleRate);
    Rng rng{ 17 };

    std::vector<float> out(96000);
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        filter.setCutoff(20.0f * std::pow(1000.0f, rng.nextUnipolar()));
        filter.setResonance(rng.nextUnipolar());
        if (i % 4800 == 0)
            filter.setDrive(DiodeLadderFilter::kMinDrive + 24.0f * rng.nextUnipolar());
        out[i] = filter.processSample(rng.nextBipolar());
    }

    WARN("peak under modulation: " << peakMagnitude(out));
    CHECK(allFinite(out));
    CHECK(peakMagnitude(out) < 10.0f);
}

TEST_CASE("Diode ladder state stays out of the denormal range in silence", "[dsp][diodeladder]")
{
    for (const auto resonance01 : { 0.0f, 0.5f })
    {
        DiodeLadderFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(1000.0f);
        filter.setResonance(resonance01);
        (void)filter.processSample(1.0f);

        auto last = 0.0f;
        for (auto i = 0; i < static_cast<int>(kSampleRate * 10.0); ++i)
            last = filter.processSample(0.0f);

        WARN("resonance " << resonance01 << ": output after 10 s of silence " << last);
        CHECK(std::fpclassify(last) == FP_NORMAL);
    }
}

TEST_CASE("Diode ladder clamps its controls", "[dsp][diodeladder]")
{
    DiodeLadderFilter filter;
    filter.prepare(kSampleRate);

    filter.setResonance(-1.0f);
    CHECK(filter.resonanceRaw() == 0.0f);
    filter.setResonance(2.0f);
    CHECK(filter.resonanceRaw() == DiodeLadderFilter::kMaxResonance);

    filter.setDrive(0.0f);
    CHECK(filter.currentDrive() == DiodeLadderFilter::kMinDrive);
    filter.setDrive(1000.0f);
    CHECK(filter.currentDrive() == DiodeLadderFilter::kMaxDrive);

    filter.setSolverIterations(-3);
    CHECK(filter.currentSolverIterations() == 1);
    filter.setSolverIterations(99);
    CHECK(filter.currentSolverIterations() == DiodeLadderFilter::kMaxSolverIterations);

    // A cutoff above Nyquist must not run away.
    filter.setCutoff(40000.0f);
    filter.setResonance(1.0f);
    std::vector<float> out(4800);
    Rng rng{ 2 };
    for (auto& sample : out)
        sample = filter.processSample(rng.nextBipolar());
    CHECK(allFinite(out));
}

TEST_CASE("Diode ladder is RT-safe", "[dsp][diodeladder][rt-safety]")
{
    DiodeLadderFilter filter;
    filter.prepare(kSampleRate);
    Rng rng{ 4 };

    const auto violationsBefore = RtGuard::violationCount();
    auto accumulated = 0.0f;
    {
        const RtGuard::Scope scope;
        for (auto i = 0; i < 48000; ++i)
        {
            filter.setCutoff(100.0f + 5000.0f * rng.nextUnipolar());
            filter.setResonance(rng.nextUnipolar());
            accumulated += filter.processSample(rng.nextBipolar());
        }
    }

    CHECK(RtGuard::violationCount() == violationsBefore);
    CHECK(std::isfinite(accumulated));
}
