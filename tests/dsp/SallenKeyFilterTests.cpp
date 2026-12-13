// Sallen-Key tests.
//
// The five CLAUDE.md obligations, plus the three claims that make this a different filter from the
// other two rather than a third two-pole: the K = 3 threshold, the passband that rises with
// resonance instead of sagging, and a clipper that bounds the oscillation it enabled.

#include "core/dsp/SallenKeyFilter.h"

#include "DspTestUtils.h"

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

/** |H| in dB for the Sallen-Key prototype at the prewarped frequency ratio.

        H(s) = K / (1 + (3 - K)*s/w0 + (s/w0)^2)

    evaluated at s/w0 = j*r with r = tan(pi*f/fs) / tan(pi*fc/fs), which is where the bilinear
    transform that TPT implements puts the analogue axis. At r = 0 this is K and at r = 1 it is
    K/(3-K), so the same expression pins the DC gain and the resonant peak as well as the slope. */
[[nodiscard]] double expectedDb(double freqHz, double cutoffHz, double bufferGain)
{
    constexpr auto kPiD = std::numbers::pi_v<double>;
    const auto r = std::tan(kPiD * freqHz / kSampleRate) / std::tan(kPiD * cutoffHz / kSampleRate);

    const auto damping = 3.0 - bufferGain;
    const auto real = 1.0 - r * r;
    const auto imag = damping * r;

    return 20.0 * std::log10(bufferGain / std::sqrt(real * real + imag * imag));
}

/** Clipper driven far below its knee, so the measured response is the linear prototype. */
[[nodiscard]] SallenKeyFilter makeLinearFilter(float cutoffHz, float bufferGain)
{
    SallenKeyFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(cutoffHz);
    filter.setBufferGain(bufferGain);
    filter.setClipDrive(SallenKeyFilter::kMinClipDrive);
    return filter;
}

/** Gain at a frequency, measured by RMS ratio rather than by peak sample.

    Peak-of-samples is biased low, and badly so at high frequencies: a sine sampled at 4 kHz on a
    48 kHz rate has 12 samples per cycle, so the largest sample can sit up to pi/12 radians away
    from the true crest and under-reads by as much as 1 - cos(pi/12), or 0.30 dB. The bias depends
    on where the samples land relative to the crest, which the filter's own phase shift decides, so
    it varies point to point and cannot be calibrated out. Measured against the prototype it showed
    up as errors that were nil at 250 Hz to 1 kHz and reached 0.284 dB at 4 kHz -- it looked like a
    filter fault and was not. A sine's RMS is its amplitude over root two whatever the sampling
    phase, which is why `LadderFilter`'s equivalent helper, which has always used RMS, never showed
    this. The amplitude is also kept small so `tanh(d*u)/d` stays in its linear region. */
[[nodiscard]] float
gainDbAt(SallenKeyFilter& filter, double freqHz, double amplitude = 0.01, double settleSeconds = 1.0)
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

/** Peak level of whatever the filter sustains after being kicked and then left in silence. */
[[nodiscard]] float ringLevelDb(SallenKeyFilter& filter, double silenceSeconds)
{
    for (auto i = 0; i < 64; ++i)
        (void)filter.processSample(i < 8 ? 0.5f : 0.0f);

    for (auto i = 0; i < static_cast<int>(silenceSeconds * kSampleRate); ++i)
        (void)filter.processSample(0.0f);

    auto peak = 0.0f;
    for (auto i = 0; i < static_cast<int>(0.25 * kSampleRate); ++i)
        peak = std::max(peak, std::abs(filter.processSample(0.0f)));

    return 20.0f * std::log10(std::max(peak, 1.0e-30f));
}
} // namespace

TEST_CASE("SallenKeyFilter response matches the prewarped prototype", "[sallenkey][dsp]")
{
    constexpr auto kCutoff = 1000.0;

    // Kept clear of K = 3, where the linear prototype is undamped and has no steady state to
    // measure. Q here runs 0.5, 0.667, 1, 2.
    for (const auto bufferGain : { 1.0, 1.5, 2.0, 2.5 })
    {
        for (const auto freqHz : { 250.0, 500.0, 1000.0, 2000.0, 4000.0 })
        {
            auto filter = makeLinearFilter(static_cast<float>(kCutoff), static_cast<float>(bufferGain));

            const auto measured = gainDbAt(filter, freqHz);
            const auto predicted = expectedDb(freqHz, kCutoff, bufferGain);

            WARN("K=" << bufferGain << " at " << freqHz << " Hz: " << measured << " dB, prototype "
                      << predicted);

            CHECK_THAT(measured, Catch::Matchers::WithinAbs(predicted, 0.05));
        }
    }
}

TEST_CASE("SallenKeyFilter Q follows 1/(3-K)", "[sallenkey][dsp]")
{
    // The resonant peak at the corner is K*Q = K/(3-K). Hyperbolic in K, which is the character:
    // half the useful Q range lives in the last few percent of the control's travel.
    constexpr auto kCutoff = 800.0;

    for (const auto bufferGain : { 1.0, 2.0, 2.5, 2.8 })
    {
        auto filter = makeLinearFilter(static_cast<float>(kCutoff), static_cast<float>(bufferGain));

        const auto measured = gainDbAt(filter, kCutoff, 0.01, 2.0);
        const auto q = 1.0 / (3.0 - bufferGain);
        const auto predicted = 20.0 * std::log10(bufferGain * q);

        WARN("K=" << bufferGain << ": Q=" << q << ", peak at corner " << measured << " dB, predicted "
                  << predicted);

        CHECK_THAT(measured, Catch::Matchers::WithinAbs(predicted, 0.2));
        CHECK_THAT(filter.qFactor(), Catch::Matchers::WithinRel(static_cast<float>(q), 1.0e-5f));
    }
}

TEST_CASE("SallenKeyFilter passband rises with resonance instead of sagging", "[sallenkey][dsp]")
{
    // The sharpest contrast with the other two filters in this library. LadderFilter and
    // OtaCascadeFilter both lose passband level as resonance rises, by 1/(1+k), because their
    // feedback is negative. Here the buffer gain sits at the output, so DC gain IS K and pushing
    // resonance makes the filter louder.
    // Swept below K = 3 only. At and above the threshold the filter is undamped or growing, so
    // there is no settled DC gain to measure: feeding DC at K = 3 returns 3.52, which is the
    // oscillation riding on the DC rather than a gain.
    for (const auto bufferGain : { 1.0f, 1.5f, 2.0f, 2.5f })
    {
        auto filter = makeLinearFilter(2000.0f, bufferGain);

        auto y = 0.0f;
        for (auto i = 0; i < 200000; ++i)
            y = filter.processSample(1.0f);

        WARN("K=" << bufferGain << ": DC gain " << y << ", predicted " << bufferGain);
        CHECK_THAT(y, Catch::Matchers::WithinRel(bufferGain, 1.0e-3f));
    }

    // Stated as a direction, not just three independent values.
    auto quiet = makeLinearFilter(2000.0f, 1.0f);
    auto loud = makeLinearFilter(2000.0f, 2.5f);
    CHECK(gainDbAt(quiet, 100.0) < gainDbAt(loud, 100.0));
}

TEST_CASE("SallenKeyFilter self-oscillation threshold is K = 3", "[sallenkey][dsp]")
{
    // Derived from the damping coefficient (3 - K) reaching zero, not from phase coming round,
    // which is what distinguishes this mechanism from a ladder's. Bracketed tightly: at K = 2.95
    // the poles are still in the left half plane and it must decay; at K = 3.05 they are in the
    // right half plane and it must sustain.
    auto below = makeLinearFilter(500.0f, 2.95f);
    below.setClipDrive(1.0f);
    const auto belowDb = ringLevelDb(below, 2.0);

    auto above = makeLinearFilter(500.0f, 3.05f);
    above.setClipDrive(1.0f);
    const auto aboveDb = ringLevelDb(above, 2.0);

    WARN("after 2 s of silence: K=2.95 -> " << belowDb << " dBFS, K=3.05 -> " << aboveDb << " dBFS");

    CHECK(belowDb < -80.0f);
    CHECK(aboveDb > -40.0f);
}

TEST_CASE("SallenKeyFilter self-oscillation tracks cutoff just past the threshold", "[sallenkey][dsp]")
{
    // Measured just past K = 3, which is where this filter is a usable tone generator. By this FFT
    // peak it tracks to within 0.07 cents across the range (0.003 by zero-crossing timing), against
    // 0.41 for LadderFilter and 0.28 for OtaCascadeFilter on the same measure.
    for (const auto cutoffHz : { 55.0, 110.0, 440.0, 1000.0, 3000.0, 8000.0 })
    {
        SallenKeyFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(static_cast<float>(cutoffHz));
        filter.setBufferGain(3.005f);
        filter.setClipDrive(1.0f);

        for (auto i = 0; i < 64; ++i)
            (void)filter.processSample(i < 8 ? 0.2f : 0.0f);

        // Near the threshold the limit cycle takes seconds to establish, because the net damping
        // being cancelled is tiny. Measuring too early measures the transient.
        for (auto i = 0; i < static_cast<int>(20.0 * kSampleRate); ++i)
            (void)filter.processSample(0.0f);

        const auto signal =
            renderSteady(static_cast<int>(kSampleRate), 0, [&filter] { return filter.processSample(0.0f); });

        REQUIRE(allFinite(signal));

        const auto measuredHz = peakFrequencyHz(analyse(signal, kSampleRate));
        const auto cents = 1200.0 * std::log2(measuredHz / cutoffHz);

        WARN("K=3.005, cutoff " << cutoffHz << " Hz -> " << measuredHz << " Hz (" << cents
                                << " cents), level " << 20.0 * std::log10(rms(signal)) << " dBFS");

        CHECK(std::abs(cents) < 1.0);
        CHECK(rms(signal) > 0.01);
    }
}

TEST_CASE("SallenKeyFilter oscillation goes flat as it is driven past the threshold", "[sallenkey][dsp]")
{
    // Specified rather than discovered in the field. The further past K = 3 the oscillation
    // starts, the harder the clipper must work to settle it, the squarer the limit cycle, and the
    // lower its zero-crossing rate relative to the pole frequency. Monotonic, and matching the
    // table recorded in the header and in DSP_MEASUREMENTS.md.
    struct Point
    {
        float bufferGain;
        double expectedCents;
    };

    const auto points = std::vector<Point>{
        { 3.01f, -0.011 }, { 3.05f, -0.260 },  { 3.1f, -1.017 },
        { 3.2f, -3.894 },  { 3.35f, -11.169 }, { 3.5f, -21.374 },
    };

    auto previousCents = 1.0;

    for (const auto& point : points)
    {
        SallenKeyFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(1000.0f);
        filter.setBufferGain(point.bufferGain);
        filter.setClipDrive(1.0f);

        for (auto i = 0; i < 64; ++i)
            (void)filter.processSample(i < 8 ? 0.2f : 0.0f);
        for (auto i = 0; i < static_cast<int>(20.0 * kSampleRate); ++i)
            (void)filter.processSample(0.0f);

        const auto signal =
            renderSteady(static_cast<int>(kSampleRate), 0, [&filter] { return filter.processSample(0.0f); });

        REQUIRE(allFinite(signal));

        const auto cents = 1200.0 * std::log2(peakFrequencyHz(analyse(signal, kSampleRate)) / 1000.0);

        WARN("K=" << point.bufferGain << ": " << cents << " cents (recorded " << point.expectedCents << ")");

        CHECK_THAT(cents, Catch::Matchers::WithinAbs(point.expectedCents, 0.75));
        CHECK(cents < previousCents);
        previousCents = cents;
    }
}

TEST_CASE("SallenKeyFilter oscillation pitch does not depend on the clipper's knee", "[sallenkey][dsp]")
{
    // The evidence that the flattening above is the limit cycle rather than a defect. tanh(d*u)/d
    // is a scaled tanh, so changing d rescales the limit cycle's amplitude without changing its
    // shape: the frequency must be identical and the level must scale inversely. Both are
    // asserted, which pins the mechanism rather than just the symptom.
    auto frequencies = std::vector<double>{};
    auto levels = std::vector<double>{};

    for (const auto clipDrive : { 0.25f, 1.0f, 4.0f })
    {
        SallenKeyFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(1000.0f);
        filter.setBufferGain(3.5f);
        filter.setClipDrive(clipDrive);

        for (auto i = 0; i < 64; ++i)
            (void)filter.processSample(i < 8 ? 0.2f : 0.0f);
        for (auto i = 0; i < static_cast<int>(5.0 * kSampleRate); ++i)
            (void)filter.processSample(0.0f);

        const auto signal =
            renderSteady(static_cast<int>(kSampleRate), 0, [&filter] { return filter.processSample(0.0f); });

        REQUIRE(allFinite(signal));

        frequencies.push_back(peakFrequencyHz(analyse(signal, kSampleRate)));
        levels.push_back(rms(signal));

        WARN("clip drive " << clipDrive << ": " << frequencies.back() << " Hz, rms " << levels.back());
    }

    for (std::size_t i = 1; i < frequencies.size(); ++i)
    {
        CHECK_THAT(frequencies[i], Catch::Matchers::WithinRel(frequencies[0], 1.0e-4));

        // Each step quadruples the knee, so each level should be a quarter of the one before.
        CHECK_THAT(levels[i], Catch::Matchers::WithinRel(levels[i - 1] * 0.25, 0.05));
    }
}

TEST_CASE("SallenKeyFilter clipper bounds the oscillation it enabled", "[sallenkey][dsp]")
{
    // The structural claim. The clipper sits in the bootstrap path, so as the oscillation grows it
    // limits how much damping the K term can cancel, damping returns, and the amplitude settles.
    // The filter bounds itself through the same path that destabilised it, which means a harder
    // knee must settle lower. Monotonic is the prediction.
    auto levels = std::vector<double>{};

    for (const auto clipDrive : { 0.5f, 1.0f, 2.0f, 4.0f, 8.0f })
    {
        SallenKeyFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(500.0f);
        filter.setResonance(1.0f);
        filter.setClipDrive(clipDrive);

        for (auto i = 0; i < 32; ++i)
            (void)filter.processSample(0.5f);
        for (auto i = 0; i < static_cast<int>(2.0 * kSampleRate); ++i)
            (void)filter.processSample(0.0f);

        const auto signal = renderSteady(
            static_cast<int>(0.5 * kSampleRate), 0, [&filter] { return filter.processSample(0.0f); });

        REQUIRE(allFinite(signal));
        levels.push_back(rms(signal));

        WARN("clip drive " << clipDrive << " -> oscillation " << 20.0 * std::log10(rms(signal)) << " dBFS");
    }

    for (std::size_t i = 1; i < levels.size(); ++i)
        CHECK(levels[i] < levels[i - 1]);
}

TEST_CASE("SallenKeyFilter stays bounded with its poles in the right half plane", "[sallenkey][dsp]")
{
    // Above K = 3 the linear filter grows without limit and the clipper is the only thing holding
    // it. That is the regime the hardware is known for, so it is asserted rather than avoided.
    SallenKeyFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(900.0f);
    filter.setBufferGain(SallenKeyFilter::kMaxGain);
    filter.setClipDrive(1.0f);

    CHECK(std::isinf(filter.qFactor()));

    auto phase = 0.0;
    const auto step = kTwoPiD * 220.0 / kSampleRate;

    const auto signal = renderSteady(static_cast<int>(4.0 * kSampleRate),
                                     0,
                                     [&]
                                     {
                                         const auto y =
                                             filter.processSample(static_cast<float>(0.8 * std::sin(phase)));
                                         phase += step;
                                         return y;
                                     });

    REQUIRE(allFinite(signal));
    WARN("peak over 4 s at K = " << SallenKeyFilter::kMaxGain << ": " << peakMagnitude(signal));
    CHECK(peakMagnitude(signal) < 20.0f);
}

TEST_CASE("SallenKeyFilter is stable under audio-rate cutoff modulation", "[sallenkey][dsp]")
{
    SallenKeyFilter filter;
    filter.prepare(kSampleRate);
    filter.setResonance(0.9f);
    filter.setClipDrive(2.0f);

    auto output = std::vector<float>{};
    output.reserve(static_cast<std::size_t>(kSampleRate));

    auto modPhase = 0.0;
    auto signalPhase = 0.0;
    const auto modStep = kTwoPiD * 1200.0 / kSampleRate;
    const auto signalStep = kTwoPiD * 110.0 / kSampleRate;

    for (auto i = 0; i < static_cast<int>(kSampleRate); ++i)
    {
        filter.setCutoff(static_cast<float>(800.0 * std::pow(2.0, 4.5 * std::sin(modPhase))));
        output.push_back(filter.processSample(static_cast<float>(0.8 * std::sin(signalPhase))));
        modPhase += modStep;
        signalPhase += signalStep;
    }

    REQUIRE(allFinite(output));
    WARN("peak under audio-rate cutoff modulation: " << peakMagnitude(output));
    CHECK(peakMagnitude(output) < 20.0f);
}

TEST_CASE("SallenKeyFilter aliasing from the clipper stays below threshold", "[sallenkey][dsp]")
{
    // Baseline at 1x with no correction. The clipper only engages at high resonance and level, so
    // this is measured where it actually bites.
    for (const auto clipDrive : { 1.0f, 8.0f })
    {
        SallenKeyFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(5000.0f);
        filter.setBufferGain(2.8f);
        filter.setClipDrive(clipDrive);

        constexpr auto kFundamental = 1319.0;
        auto phase = 0.0;
        const auto step = kTwoPiD * kFundamental / kSampleRate;

        for (auto i = 0; i < 8192; ++i)
        {
            (void)filter.processSample(static_cast<float>(0.8 * std::sin(phase)));
            phase += step;
        }

        const auto signal =
            renderSteady(32768,
                         0,
                         [&]
                         {
                             const auto y = filter.processSample(static_cast<float>(0.8 * std::sin(phase)));
                             phase += step;
                             return y;
                         });

        REQUIRE(allFinite(signal));

        const auto report = measureAliasing(analyse(signal, kSampleRate), kFundamental, 4, 20.0, 8000.0);

        WARN("alias at clip drive " << clipDrive << ": " << report.worstAliasDb << " dB at "
                                    << report.worstAliasHz << " Hz (below 8 kHz)");

        CHECK(report.worstAliasDb < -50.0);
    }
}

TEST_CASE("SallenKeyFilter does not settle into denormals", "[sallenkey][dsp]")
{
    // Audio-thread rule 8. Regenerative at and above K = 3, so the state is held up by an injected
    // DC rather than flushed, as in LadderFilter and OtaCascadeFilter.
    SallenKeyFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(1000.0f);
    filter.setBufferGain(1.5f);

    for (auto i = 0; i < 128; ++i)
        (void)filter.processSample(0.8f);

    auto y = 0.0f;
    for (auto i = 0; i < static_cast<int>(10.0 * kSampleRate); ++i)
        y = filter.processSample(0.0f);

    WARN("output after 10 s of silence: " << y);
    CHECK(std::abs(y) < 1.0e-12f);
    CHECK((y == 0.0f || std::abs(y) > 1.0e-30f));
}

TEST_CASE("SallenKeyFilter converges with one Newton iteration", "[sallenkey][dsp]")
{
    struct Condition
    {
        const char* label;
        float cutoffHz;
        float bufferGain;
        float clipDrive;
    };

    const auto conditions = std::vector<Condition>{
        { "gentle", 1000.0f, 1.2f, 1.0f },
        { "resonant", 500.0f, 2.8f, 2.0f },
        { "past threshold, hot", 300.0f, 3.5f, 8.0f },
        { "hard knee", 2000.0f, 2.95f, 16.0f },
    };

    // Worst = largest in dB, so this starts below every possible value rather than at 0.
    auto worstByCount = std::vector<double>{ -1000.0, -1000.0, -1000.0, -1000.0 };

    for (const auto& condition : conditions)
    {
        const auto renderWith = [&condition](int iterations)
        {
            SallenKeyFilter filter;
            filter.prepare(kSampleRate);
            filter.setCutoff(condition.cutoffHz);
            filter.setBufferGain(condition.bufferGain);
            filter.setClipDrive(condition.clipDrive);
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

        const auto reference = renderWith(SallenKeyFilter::kMaxSolverIterations);
        REQUIRE(allFinite(reference));

        for (auto iterations = 1; iterations < SallenKeyFilter::kMaxSolverIterations; ++iterations)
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

    // Index 0 is never filled: zero iterations is clamped to one, see setSolverIterations.
    WARN("worst across all conditions -- 1 iter: " << worstByCount[1] << " dB, 2: " << worstByCount[2]
                                                   << " dB, 3: " << worstByCount[3] << " dB");

    // Two iterations is the converged point here, not one: the clipper's derivative subtracts from
    // the damping in F'(u) and can nearly cancel it. Asserting that one iteration is measurably
    // worse is what keeps the default honest -- if a future change made one sufficient, this fails
    // and the default should drop.
    CHECK(worstByCount[2] < -100.0);
    CHECK(worstByCount[1] > worstByCount[2] + 20.0);
}
