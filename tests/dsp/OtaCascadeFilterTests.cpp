// OTA cascade tests.
//
// CLAUDE.md requires, for every DSP block: frequency response, stability under audio-rate
// modulation, DC behaviour, aliasing below a threshold, and pitch tracking where it self-
// oscillates. This filter adds a sixth obligation, because its whole justification for existing
// alongside LadderFilter is that it behaves differently: the claims in the header about the two
// taps and the separate feedback limiter are each asserted here against a derived prediction, not
// against a tolerance chosen to pass.

#include "core/dsp/OtaCascadeFilter.h"

#include "DspTestUtils.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr double kTwoPiD = 2.0 * std::numbers::pi_v<double>;

/** Magnitude of a cascade of `numPoles` TPT one-poles at `freqHz`, in dB.

    The digital response is the analogue prototype evaluated at the *prewarped* frequency, because
    the bilinear transform TPT implements maps the analogue axis onto the unit circle through a
    tangent. This matters more than it looks. A four-pole cascade with a 1 kHz cutoff falls at
    25.88 dB/octave between 4x and 8x cutoff, not the 24 dB/octave of the analogue prototype,
    because each section carries a zero at Nyquist and 8 kHz is already a third of the way there.
    Asserting 24 would be asserting the wrong filter; this prediction is exact at any cutoff. */
[[nodiscard]] double expectedCascadeDb(double freqHz, double cutoffHz, int numPoles)
{
    constexpr auto kPiD = std::numbers::pi_v<double>;
    const auto ratio = std::tan(kPiD * freqHz / kSampleRate) / std::tan(kPiD * cutoffHz / kSampleRate);

    return numPoles * 20.0 * std::log10(1.0 / std::sqrt(1.0 + ratio * ratio));
}

using Slope = OtaCascadeFilter::Slope;

/** Drives the stage and feedback saturators far below their knees, so the measured response is the
    linear prototype to within a few parts per million: tanh(d*z)/d with d = 0.01 departs from z by
    (d*z)^2/3, which for the levels used here is under 1e-5. Cleaner than measuring at a low
    amplitude, because it leaves full headroom for the resonant peak. */
[[nodiscard]] OtaCascadeFilter makeLinearFilter(float cutoffHz, Slope slope, float normalisedRes)
{
    OtaCascadeFilter filter;
    filter.prepare(kSampleRate);
    filter.setSlope(slope);
    filter.setCutoff(cutoffHz);
    filter.setResonance(normalisedRes);
    filter.setDrive(OtaCascadeFilter::kMinDrive);
    filter.setFeedbackDrive(OtaCascadeFilter::kMinDrive);
    return filter;
}

/** Gain at a frequency, by RMS ratio rather than by peak sample.

    Peak-of-samples is biased low and increasingly so with frequency: at 4 kHz on a 48 kHz rate a
    sine has 12 samples per cycle, so the largest sample can sit up to pi/12 radians from the true
    crest and under-read by 1 - cos(pi/12) = 0.30 dB, by an amount that depends on the filter's own
    phase shift and so varies from point to point. This helper originally used peak, and its 4 kHz
    readings were up to 0.033 dB pessimistic for no reason in the filter; they passed a 0.1 dB
    tolerance, which is how the bias survived. A sine's RMS is its amplitude over root two whatever
    the sampling phase, which is why `LadderFilter`'s equivalent helper never showed this. The
    amplitude is small so the saturators stay in their linear region. */
[[nodiscard]] float
gainDbAt(OtaCascadeFilter& filter, double freqHz, double amplitude = 0.02, double settleSeconds = 0.5)
{
    const auto phaseStep = kTwoPiD * freqHz / kSampleRate;
    auto phase = 0.0;

    for (auto i = 0; i < static_cast<int>(settleSeconds * kSampleRate); ++i)
    {
        (void)filter.processSample(static_cast<float>(amplitude * std::sin(phase)));
        phase += phaseStep;
    }

    const auto measureSamples = static_cast<int>(0.25 * kSampleRate);
    auto sumOfSquares = 0.0;

    for (auto i = 0; i < measureSamples; ++i)
    {
        const auto y = filter.processSample(static_cast<float>(amplitude * std::sin(phase)));
        sumOfSquares += static_cast<double>(y) * y;
        phase += phaseStep;
    }

    const auto outputRms = std::sqrt(sumOfSquares / measureSamples);
    const auto inputRms = amplitude * std::numbers::sqrt2_v<double> * 0.5;

    return static_cast<float>(20.0 * std::log10(outputRms / inputRms));
}
} // namespace

TEST_CASE("OtaCascadeFilter response matches the prewarped prototype on both taps", "[ota][dsp]")
{
    // Checked across five octaves rather than at one point plus a slope, and against the closed
    // form above rather than a tolerance band. The band this replaced (22..25 dB/octave) passed a
    // measured 25.87 while the correct prediction was 25.88 — it would equally have passed a
    // genuinely broken 24.9.
    constexpr auto kCutoff = 1000.0;

    for (const auto slope : { Slope::TwoPole, Slope::FourPole })
    {
        const auto poles = static_cast<int>(slope);
        const auto* const label = slope == Slope::TwoPole ? "two-pole" : "four-pole";

        for (const auto freqHz : { 250.0, 500.0, 1000.0, 2000.0, 4000.0 })
        {
            auto filter = makeLinearFilter(static_cast<float>(kCutoff), slope, 0.0f);

            const auto measured = gainDbAt(filter, freqHz);
            const auto predicted = expectedCascadeDb(freqHz, kCutoff, poles);

            WARN(label << " at " << freqHz << " Hz: " << measured << " dB, prewarped prototype "
                       << predicted);

            CHECK_THAT(measured, Catch::Matchers::WithinAbs(predicted, 0.05));
        }

        const auto slopeDb =
            expectedCascadeDb(4000.0, kCutoff, poles) - expectedCascadeDb(8000.0, kCutoff, poles);
        WARN(label << " prototype slope across 4x..8x cutoff: " << slopeDb
                   << " dB/octave (24 x poles/4 only in the analogue limit)");
    }
}

TEST_CASE("OtaCascadeFilter two-pole resonance follows the derived Q and corner shift", "[ota][dsp]")
{
    // The header derives, from 1 + k*H^2 = 0 with H a one-pole:
    //
    //     w0 = wc * sqrt(1 + k),   Q = sqrt(1 + k) / 2,   |H_cl(0)| = 1 / (1 + k)
    //
    // and since |H_cl(jw0)| = Q * |H_cl(0)|, the gain exactly at the shifted corner is
    //
    //     Q / (1 + k) = 1 / (2 * sqrt(1 + k))
    //
    // Three resonance settings are checked against that closed form. Measuring at w0 rather than
    // at the true peak keeps the prediction exact: the peak of a second-order lowpass sits a
    // little below w0 and a little above Q, with no clean closed form.
    constexpr auto kCutoff = 500.0f;

    struct Point
    {
        float normalised;
        const char* label;
    };

    const auto points = std::vector<Point>{ { 0.0f, "k=0" },
                                            { 3.0f / OtaCascadeFilter::kMaxResonanceTwoPole, "k=3" },
                                            { 1.0f, "k=15 (max)" } };

    for (const auto& point : points)
    {
        auto filter = makeLinearFilter(kCutoff, Slope::TwoPole, point.normalised);

        const auto k = filter.resonanceRaw();
        const auto shift = std::sqrt(1.0 + static_cast<double>(k));
        // The analogue corner sits at sqrt(1+k) times the cutoff, but the digital filter reaches it
        // through the prewarp, so it is probed where tan() maps it rather than at the plain Hz
        // ratio. Probing at fc*sqrt(1+k) instead put the k = 15 reading 0.049 dB off -- inside a
        // 0.05 dB tolerance, which is how close a systematic error came to passing as noise.
        constexpr auto kPiD = std::numbers::pi_v<double>;
        const auto cornerHz = kSampleRate / kPiD *
                              std::atan(shift * std::tan(kPiD * static_cast<double>(kCutoff) / kSampleRate));
        const auto predictedDb = 20.0 * std::log10(1.0 / (2.0 * shift));

        const auto measured = gainDbAt(filter, cornerHz);

        WARN("two-pole " << point.label << ": corner shifted to " << cornerHz << " Hz, gain " << measured
                         << " dB, predicted " << predictedDb);

        CHECK_THAT(measured, Catch::Matchers::WithinAbs(predictedDb, 0.01));
    }
}

TEST_CASE("OtaCascadeFilter two-pole tap cannot self-oscillate at any resonance", "[ota][dsp]")
{
    // The derivation in the header puts the closed-loop poles at s = wc*(-1 +/- j*sqrt(k)), whose
    // real part is -wc for every k. So unlike the four-pole tap there is no resonance setting at
    // which this rings forever — it is a property of the topology, not of the parameter range.
    auto filter = makeLinearFilter(400.0f, Slope::TwoPole, 1.0f);
    filter.setDrive(1.0f);
    filter.setFeedbackDrive(1.0f);

    // Kick it, then let it run in silence.
    for (auto i = 0; i < 64; ++i)
        (void)filter.processSample(i < 8 ? 0.9f : 0.0f);

    for (auto i = 0; i < static_cast<int>(2.0 * kSampleRate); ++i)
        (void)filter.processSample(0.0f);

    auto peak = 0.0f;
    for (auto i = 0; i < static_cast<int>(0.5 * kSampleRate); ++i)
        peak = std::max(peak, std::abs(filter.processSample(0.0f)));

    const auto peakDb = 20.0f * std::log10(std::max(peak, 1.0e-30f));
    WARN("two-pole ring-down after 2 s at maximum resonance: " << peakDb << " dBFS");
    CHECK(peak < 1.0e-6f);
}

TEST_CASE("OtaCascadeFilter four-pole self-oscillates and tracks cutoff", "[ota][dsp]")
{
    // Four one-poles reach -180 degrees at the cutoff with a magnitude of 1/4, so the loop closes
    // at k = 4 exactly as a ladder's does. Same threshold, different amplitude mechanism — see the
    // feedback-limiter test below.
    const auto cutoffs = std::vector<double>{ 110.0, 440.0, 1000.0, 3000.0 };

    for (const auto cutoffHz : cutoffs)
    {
        OtaCascadeFilter filter;
        filter.prepare(kSampleRate);
        filter.setSlope(Slope::FourPole);
        filter.setCutoff(static_cast<float>(cutoffHz));
        filter.setResonance(1.0f); // k = 4.5, above the threshold of 4
        filter.setDrive(1.0f);
        filter.setFeedbackDrive(1.0f);

        for (auto i = 0; i < 32; ++i)
            (void)filter.processSample(0.5f);

        // Let the oscillation establish before measuring.
        for (auto i = 0; i < static_cast<int>(1.0 * kSampleRate); ++i)
            (void)filter.processSample(0.0f);

        const auto signal =
            renderSteady(static_cast<int>(kSampleRate), 0, [&filter] { return filter.processSample(0.0f); });

        REQUIRE(allFinite(signal));

        const auto spectrum = analyse(signal, kSampleRate);
        const auto measuredHz = peakFrequencyHz(spectrum);
        const auto cents = 1200.0 * std::log2(measuredHz / cutoffHz);

        WARN("four-pole self-oscillation: cutoff " << cutoffHz << " Hz -> " << measuredHz << " Hz (" << cents
                                                   << " cents), level " << 20.0 * std::log10(rms(signal))
                                                   << " dBFS");

        CHECK(std::abs(cents) < 5.0);
        CHECK(rms(signal) > 0.001);
    }
}

TEST_CASE("OtaCascadeFilter feedback limiter sets the self-oscillation amplitude", "[ota][dsp]")
{
    // This is the claim that distinguishes the filter from the ladder. In a ladder the oscillation
    // amplitude is set by the stage saturation, because that is the only nonlinearity in the loop.
    // Here the resonance path has its own limiter, so driving THAT harder should bound the
    // oscillation lower while the stage drive is held fixed. Monotonic decrease is the prediction.
    const auto feedbackDrives = std::vector<float>{ 0.5f, 1.0f, 2.0f, 4.0f, 8.0f };
    auto amplitudes = std::vector<double>{};

    for (const auto feedbackDrive : feedbackDrives)
    {
        OtaCascadeFilter filter;
        filter.prepare(kSampleRate);
        filter.setSlope(Slope::FourPole);
        filter.setCutoff(500.0f);
        filter.setResonance(1.0f);
        filter.setDrive(1.0f); // held fixed across the sweep
        filter.setFeedbackDrive(feedbackDrive);

        for (auto i = 0; i < 32; ++i)
            (void)filter.processSample(0.5f);
        for (auto i = 0; i < static_cast<int>(1.5 * kSampleRate); ++i)
            (void)filter.processSample(0.0f);

        const auto signal = renderSteady(
            static_cast<int>(0.5 * kSampleRate), 0, [&filter] { return filter.processSample(0.0f); });

        REQUIRE(allFinite(signal));
        amplitudes.push_back(rms(signal));

        WARN("feedback drive " << feedbackDrive << " -> oscillation " << 20.0 * std::log10(rms(signal))
                               << " dBFS (stage drive fixed at 1)");
    }

    for (std::size_t i = 1; i < amplitudes.size(); ++i)
        CHECK(amplitudes[i] < amplitudes[i - 1]);
}

TEST_CASE("OtaCascadeFilter stage drive and feedback drive are independent controls", "[ota][dsp]")
{
    // Guards against the two controls being accidentally aliased onto one another, which would
    // make the separate feedback limiter decorative rather than real.
    const auto measure = [](float stageDrive, float feedbackDrive)
    {
        OtaCascadeFilter filter;
        filter.prepare(kSampleRate);
        filter.setSlope(Slope::FourPole);
        filter.setCutoff(800.0f);
        filter.setResonance(0.7f);
        filter.setDrive(stageDrive);
        filter.setFeedbackDrive(feedbackDrive);

        auto phase = 0.0;
        const auto step = kTwoPiD * 200.0 / kSampleRate;
        auto sum = 0.0;
        for (auto i = 0; i < 8192; ++i)
        {
            const auto y = filter.processSample(static_cast<float>(0.8 * std::sin(phase)));
            sum += static_cast<double>(y) * y;
            phase += step;
        }
        return std::sqrt(sum / 8192.0);
    };

    const auto base = measure(2.0f, 2.0f);
    const auto stageChanged = measure(6.0f, 2.0f);
    const auto feedbackChanged = measure(2.0f, 6.0f);

    WARN("rms: base " << base << ", stage drive raised " << stageChanged << ", feedback drive raised "
                      << feedbackChanged);

    CHECK(std::abs(stageChanged - base) > 1.0e-4);
    CHECK(std::abs(feedbackChanged - base) > 1.0e-4);
    CHECK(std::abs(stageChanged - feedbackChanged) > 1.0e-4);
}

TEST_CASE("OtaCascadeFilter DC gain follows 1/(1+k) on both taps", "[ota][dsp]")
{
    // Resonance feedback is negative, so it costs passband level. At DC every stage is
    // transparent, which makes the prediction exact rather than approximate.
    // The four-pole tap is swept only up to k = 3.6. Above k = 4 it self-oscillates, so there is
    // no settled DC gain to measure at all — feeding it DC at k = 4.5 returns -9.16, which is the
    // oscillation, not a gain. That is the topology behaving correctly; the two-pole tap, which
    // never oscillates, is swept across its whole range.
    for (const auto slope : { Slope::TwoPole, Slope::FourPole })
    {
        const auto sweep = slope == Slope::TwoPole ? std::vector<float>{ 0.0f, 0.5f, 1.0f }
                                                   : std::vector<float>{ 0.0f, 0.4f, 0.8f };

        for (const auto normalised : sweep)
        {
            auto filter = makeLinearFilter(2000.0f, slope, normalised);

            auto y = 0.0f;
            for (auto i = 0; i < 200000; ++i)
                y = filter.processSample(1.0f);

            const auto k = filter.resonanceRaw();
            const auto predicted = 1.0f / (1.0f + k);

            WARN((slope == Slope::TwoPole ? "two-pole" : "four-pole")
                 << " DC gain at k=" << k << ": " << y << ", predicted " << predicted);

            CHECK_THAT(y, Catch::Matchers::WithinRel(predicted, 1.0e-3f));
        }
    }
}

TEST_CASE("OtaCascadeFilter switching tap re-applies the normalised resonance", "[ota][dsp]")
{
    // The two taps have different resonance ranges, so carrying the raw k across a switch would
    // jump the resonance. The normalised setting is what the parameter system will own, so that is
    // what must survive.
    OtaCascadeFilter filter;
    filter.prepare(kSampleRate);
    filter.setSlope(Slope::FourPole);
    filter.setResonance(0.5f);

    CHECK_THAT(filter.resonanceRaw(),
               Catch::Matchers::WithinRel(0.5f * OtaCascadeFilter::kMaxResonanceFourPole, 1.0e-6f));

    filter.setSlope(Slope::TwoPole);

    CHECK_THAT(filter.resonanceRaw(),
               Catch::Matchers::WithinRel(0.5f * OtaCascadeFilter::kMaxResonanceTwoPole, 1.0e-6f));

    filter.setSlope(Slope::FourPole);

    CHECK_THAT(filter.resonanceRaw(),
               Catch::Matchers::WithinRel(0.5f * OtaCascadeFilter::kMaxResonanceFourPole, 1.0e-6f));
}

TEST_CASE("OtaCascadeFilter remains bounded across a tap switch", "[ota][dsp]")
{
    // Switching tap changes which stage is read, so the output necessarily steps: stage 2 and
    // stage 4 are different signals and no amount of state handling makes them equal. What is
    // asserted is that the switch stays bounded and finite, and that the parked state cannot feed
    // stale energy back in. A click-free slope change needs a crossfade one level up —
    // TODO(phase-4), RELIC-012 in the roadmap.
    OtaCascadeFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(1200.0f);
    filter.setResonance(0.8f);
    filter.setDrive(2.0f);
    filter.setFeedbackDrive(2.0f);

    auto output = std::vector<float>{};
    output.reserve(8192);

    auto phase = 0.0;
    const auto step = kTwoPiD * 220.0 / kSampleRate;

    for (auto i = 0; i < 8192; ++i)
    {
        if (i % 1024 == 0)
            filter.setSlope((i / 1024) % 2 == 0 ? Slope::FourPole : Slope::TwoPole);

        output.push_back(filter.processSample(static_cast<float>(0.7 * std::sin(phase))));
        phase += step;
    }

    REQUIRE(allFinite(output));
    CHECK(peakMagnitude(output) < 4.0f);
    WARN("largest sample step across repeated tap switches: " << largestSampleStep(output));
}

TEST_CASE("OtaCascadeFilter is stable under audio-rate cutoff modulation", "[ota][dsp]")
{
    for (const auto slope : { Slope::TwoPole, Slope::FourPole })
    {
        OtaCascadeFilter filter;
        filter.prepare(kSampleRate);
        filter.setSlope(slope);
        filter.setResonance(0.95f);
        filter.setDrive(4.0f);
        filter.setFeedbackDrive(4.0f);

        auto output = std::vector<float>{};
        output.reserve(static_cast<std::size_t>(kSampleRate));

        auto modPhase = 0.0;
        auto signalPhase = 0.0;
        const auto modStep = kTwoPiD * 1200.0 / kSampleRate; // cutoff swept at 1.2 kHz
        const auto signalStep = kTwoPiD * 110.0 / kSampleRate;

        for (auto i = 0; i < static_cast<int>(kSampleRate); ++i)
        {
            // 40 Hz to 16 kHz, exponentially, at audio rate.
            const auto octaves = 4.5 * std::sin(modPhase);
            filter.setCutoff(static_cast<float>(800.0 * std::pow(2.0, octaves)));

            output.push_back(filter.processSample(static_cast<float>(0.8 * std::sin(signalPhase))));

            modPhase += modStep;
            signalPhase += signalStep;
        }

        REQUIRE(allFinite(output));
        WARN((slope == Slope::TwoPole ? "two-pole" : "four-pole")
             << " peak under audio-rate cutoff modulation: " << peakMagnitude(output));
        CHECK(peakMagnitude(output) < 4.0f);
    }
}

TEST_CASE("OtaCascadeFilter aliasing from the saturators stays below threshold", "[ota][dsp]")
{
    // The baseline that oversampling and ADAA have to beat. Measured at 1x with no correction, so
    // these are deliberately the worst case.
    for (const auto drive : { 1.0f, 8.0f })
    {
        OtaCascadeFilter filter;
        filter.prepare(kSampleRate);
        filter.setSlope(Slope::FourPole);
        filter.setCutoff(6000.0f);
        filter.setResonance(0.6f);
        filter.setDrive(drive);
        filter.setFeedbackDrive(drive);

        constexpr auto kFundamental = 1319.0;
        auto phase = 0.0;
        const auto step = kTwoPiD * kFundamental / kSampleRate;

        for (auto i = 0; i < 4096; ++i)
        {
            (void)filter.processSample(static_cast<float>(0.8 * std::sin(phase)));
            phase += step;
        }

        const auto signal =
            renderSteady(32768,
                         0,
                         [&filter, &phase, step]
                         {
                             const auto y = filter.processSample(static_cast<float>(0.8 * std::sin(phase)));
                             phase += step;
                             return y;
                         });

        REQUIRE(allFinite(signal));

        const auto spectrum = analyse(signal, kSampleRate);
        const auto report = measureAliasing(spectrum, kFundamental, 4, 20.0, 8000.0);

        WARN("four-pole alias at drive " << drive << ": " << report.worstAliasDb << " dB at "
                                         << report.worstAliasHz << " Hz (below 8 kHz)");

        CHECK(report.worstAliasDb < -55.0);
    }
}

TEST_CASE("OtaCascadeFilter does not settle into denormals", "[ota][dsp]")
{
    // Audio-thread rule 8. The four-pole tap is regenerative, so the state is held above the
    // denormal floor by an injected DC rather than flushed; the test is that the output settles to
    // the injected floor and not to a denormal.
    OtaCascadeFilter filter;
    filter.prepare(kSampleRate);
    filter.setSlope(Slope::FourPole);
    filter.setCutoff(1000.0f);
    filter.setResonance(0.3f);

    for (auto i = 0; i < 128; ++i)
        (void)filter.processSample(0.8f);

    auto y = 0.0f;
    for (auto i = 0; i < static_cast<int>(10.0 * kSampleRate); ++i)
        y = filter.processSample(0.0f);

    WARN("output after 10 s of silence: " << y);
    CHECK(std::abs(y) < 1.0e-12f);
    CHECK((y == 0.0f || std::abs(y) > 1.0e-30f));
}

TEST_CASE("OtaCascadeFilter converges with one Newton iteration", "[ota][dsp]")
{
    // Re-measured here rather than assumed from LadderFilter, because the feedback limiter adds a
    // term to the derivative and could in principle slow convergence.
    struct Condition
    {
        const char* label;
        float cutoffHz;
        float normalisedRes;
        float drive;
        float feedbackDrive;
    };

    const auto conditions = std::vector<Condition>{
        { "gentle", 1000.0f, 0.2f, 1.0f, 1.0f },
        { "resonant", 500.0f, 0.9f, 2.0f, 2.0f },
        { "self-oscillating, hot", 300.0f, 1.0f, 8.0f, 8.0f },
        { "hard feedback limit", 2000.0f, 0.95f, 1.0f, 16.0f },
    };

    // Worst = largest in dB, i.e. closest to zero, so this must start below every
    // possible value. Starting at 0.0 made std::max swallow the whole sweep and report a
    // flat 0 dB for every iteration count.
    auto worstByCount = std::vector<double>{ -1000.0, -1000.0, -1000.0, -1000.0 };

    for (const auto& condition : conditions)
    {
        const auto renderWith = [&condition](int iterations)
        {
            OtaCascadeFilter filter;
            filter.prepare(kSampleRate);
            filter.setSlope(Slope::FourPole);
            filter.setCutoff(condition.cutoffHz);
            filter.setResonance(condition.normalisedRes);
            filter.setDrive(condition.drive);
            filter.setFeedbackDrive(condition.feedbackDrive);
            filter.setSolverIterations(iterations);

            auto phase = 0.0;
            const auto step = kTwoPiD * 220.0 / kSampleRate;
            return renderSteady(8192,
                                0,
                                [&filter, &phase, step]
                                {
                                    const auto y =
                                        filter.processSample(static_cast<float>(0.7 * std::sin(phase)));
                                    phase += step;
                                    return y;
                                });
        };

        const auto reference = renderWith(OtaCascadeFilter::kMaxSolverIterations);
        REQUIRE(allFinite(reference));

        for (auto iterations = 0; iterations < OtaCascadeFilter::kMaxSolverIterations; ++iterations)
        {
            const auto candidate = renderWith(iterations);
            REQUIRE(allFinite(candidate));

            auto worst = 0.0;
            for (std::size_t i = 0; i < reference.size(); ++i)
                worst = std::max(worst, std::abs(static_cast<double>(candidate[i]) - reference[i]));

            const auto worstDb = 20.0 * std::log10(std::max(worst, 1.0e-30));
            WARN("condition '" << condition.label << "', " << iterations << " iteration(s): worst deviation "
                               << worstDb << " dB");

            worstByCount[static_cast<std::size_t>(iterations)] =
                std::max(worstByCount[static_cast<std::size_t>(iterations)], worstDb);
        }
    }

    WARN("worst across all conditions -- 0 iters: " << worstByCount[0] << " dB, 1: " << worstByCount[1]
                                                    << " dB, 2: " << worstByCount[2]
                                                    << " dB, 3: " << worstByCount[3] << " dB");

    // One iteration must be converged to well below audibility; zero must be visibly worse, which
    // is what proves the solve is doing work rather than the seed being good enough alone.
    CHECK(worstByCount[1] < -100.0);
    CHECK(worstByCount[0] > worstByCount[1] + 20.0);
}
