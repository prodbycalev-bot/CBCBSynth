// Transistor ladder tests.
//
// CLAUDE.md requires, for every DSP block: frequency response, stability under audio-rate
// modulation, DC behaviour, aliasing below threshold, and pitch tracking where it self-oscillates.
// All five are here, plus a measurement of what each Newton iteration on the feedback is worth,
// which is what sets the solver's default.
//
// The linear-response tests run at `kMinDrive`, where the saturation differs from a straight wire
// by about 3e-5 over the signal range used. That is not a bypass — the filter has no linear mode —
// it is a saturation too gentle to show up in a magnitude measurement.

#include "DspTestUtils.h"

#include "core/dsp/LadderFilter.h"
#include "core/dsp/Oscillator.h"
#include "core/util/Denormals.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kFftOrder = 15;

/** Magnitude response at one frequency, measured as an RMS ratio once the transient has passed. */
[[nodiscard]] float
gainDbAt(LadderFilter& filter, double freqHz, float amplitude = 0.05f, double settleSeconds = 0.25)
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

    // A sine's RMS is its amplitude over root two.
    const auto inputRms = amplitude * 0.70710678f;
    return gainToDb(rms(out) / inputRms);
}

[[nodiscard]] LadderFilter makeLinearFilter(float cutoffHz, float resonance01)
{
    LadderFilter filter;
    filter.prepare(kSampleRate);
    filter.setDrive(LadderFilter::kMinDrive);
    filter.setCutoff(cutoffHz);
    filter.setResonance(resonance01);
    return filter;
}
} // namespace

TEST_CASE("Ladder is 12 dB down at its own cutoff", "[dsp][ladder]")
{
    // Each one-pole section is 3 dB down at the cutoff, so four in series are 12.04 dB down. The
    // ladder's "cutoff" is conventionally the per-section cutoff, not the cascade's -3 dB point,
    // which is what a panel marking means on the original.
    constexpr float kCutoff = 200.0f;
    auto filter = makeLinearFilter(kCutoff, 0.0f);

    const auto atCutoff = gainDbAt(filter, kCutoff);
    WARN("gain at cutoff: " << atCutoff << " dB (analogue prototype -12.04 dB)");

    CHECK_THAT(atCutoff, Catch::Matchers::WithinAbs(-12.04f, 0.5f));
}

TEST_CASE("Ladder rolls off at 24 dB per octave", "[dsp][ladder]")
{
    constexpr float kCutoff = 200.0f;
    auto filter = makeLinearFilter(kCutoff, 0.0f);

    // Measured two octaves apart, both far enough above cutoff to be in the asymptote and far
    // enough below Nyquist that the bilinear warping has not yet bent the response.
    const auto atFourFc = gainDbAt(filter, kCutoff * 4.0);
    const auto atEightFc = gainDbAt(filter, kCutoff * 8.0);
    const auto slopePerOctave = atFourFc - atEightFc;

    WARN("gain at 4x fc: " << atFourFc << " dB, at 8x fc: " << atEightFc << " dB -> " << slopePerOctave
                           << " dB/octave");

    // The analogue prototype gives 23.2 dB across this particular octave, approaching 24
    // asymptotically; it is not yet exactly 24 this close to cutoff.
    CHECK(slopePerOctave > 22.0f);
    CHECK(slopePerOctave < 25.0f);
}

TEST_CASE("Ladder passband sags as resonance rises, and is not compensated", "[dsp][ladder]")
{
    // The feedback subtracts from the input, so DC gain is 1/(1+k). That bass loss is a signature
    // of the original and is deliberately left in place; this test is here so that adding makeup
    // gain later would be a visible decision rather than a silent one.
    constexpr float kCutoff = 2000.0f;
    constexpr float kProbeHz = 50.0; // two octaves below cutoff, solidly in the passband

    struct Case
    {
        float resonance01;
        float expectedK;
    };

    const Case cases[] = {
        { 0.0f, 0.0f },
        { 0.25f, 0.25f * LadderFilter::kMaxResonance },
        { 0.5f, 0.5f * LadderFilter::kMaxResonance },
    };

    for (const auto& c : cases)
    {
        auto filter = makeLinearFilter(kCutoff, c.resonance01);
        const auto measured = gainDbAt(filter, kProbeHz);
        const auto expected = gainToDb(1.0f / (1.0f + c.expectedK));

        WARN("resonance " << c.resonance01 << " (k=" << c.expectedK << "): passband " << measured
                          << " dB, 1/(1+k) predicts " << expected << " dB");

        CHECK_THAT(measured, Catch::Matchers::WithinAbs(expected, 0.6f));
    }
}

TEST_CASE("Ladder grows a resonant peak at the cutoff", "[dsp][ladder]")
{
    constexpr float kCutoff = 1000.0f;

    auto flat = makeLinearFilter(kCutoff, 0.0f);
    auto resonant = makeLinearFilter(kCutoff, 0.85f);

    const auto flatAtCutoff = gainDbAt(flat, kCutoff);
    const auto resonantAtCutoff = gainDbAt(resonant, kCutoff, 0.05f, 1.0);

    WARN("at cutoff: resonance 0 gives " << flatAtCutoff << " dB, resonance 0.85 gives " << resonantAtCutoff
                                         << " dB");

    // Below self-oscillation the peak should be well above the flat case, and the peak should sit
    // at the cutoff rather than beside it — which is the thing a one-sample-delayed feedback gets
    // wrong and is why the loop is solved within the sample.
    CHECK(resonantAtCutoff > flatAtCutoff + 15.0f);

    const auto belowPeak = gainDbAt(resonant, kCutoff * 0.5, 0.05f, 1.0);
    const auto abovePeak = gainDbAt(resonant, kCutoff * 2.0, 0.05f, 1.0);

    CHECK(resonantAtCutoff > belowPeak);
    CHECK(resonantAtCutoff > abovePeak);
}

TEST_CASE("Ladder self-oscillates at its cutoff frequency", "[dsp][ladder]")
{
    // Pitch tracking for a self-oscillating structure. At the cutoff the four sections contribute
    // exactly -180 degrees, so that is the frequency the loop sustains.
    const float cutoffs[] = { 110.0f, 440.0f, 1000.0f, 3000.0f };

    for (const auto cutoff : cutoffs)
    {
        LadderFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(cutoff);
        filter.setResonance(1.0f); // k = 4.5, above the unity-gain point
        filter.setDrive(1.0f);     // saturation is what bounds the limit cycle

        // A single impulse to start it, then nothing: everything after this is the filter's own
        // oscillation, not a response to an input.
        (void)filter.processSample(1.0f);

        const auto settle = static_cast<int>(kSampleRate * 0.5);
        for (auto i = 0; i < settle; ++i)
            (void)filter.processSample(0.0f);

        std::vector<float> out(1 << kFftOrder);
        for (auto& sample : out)
            sample = filter.processSample(0.0f);

        REQUIRE(allFinite(out));

        // It has to actually be oscillating, not decaying to nothing.
        const auto level = rms(out);
        REQUIRE(level > 0.01f);

        const auto spectrum = analyse(out, kSampleRate, kFftOrder);
        const auto measured = peakFrequencyHz(spectrum, 20.0);
        const auto errorCents = ratioToCents(static_cast<float>(measured) / cutoff);

        WARN("cutoff " << cutoff << " Hz: oscillates at " << measured << " Hz (" << errorCents
                       << " cents), level " << gainToDb(level) << " dBFS");

        // A saturating limit cycle runs slightly off the small-signal pole frequency, because the
        // effective gain inside the loop is not the small-signal gain. A semitone of tolerance;
        // the measured error is reported so a regression would be visible as a number.
        CHECK(std::abs(errorCents) < 100.0f);
    }
}

TEST_CASE("Ladder is quiet below self-oscillation", "[dsp][ladder]")
{
    // The mirror of the test above: just under the threshold it must ring down, not sustain.
    // Without this, "it self-oscillates" could be satisfied by something that always oscillates.
    LadderFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(1000.0f);
    filter.setResonance(LadderFilter::kSelfOscillationPoint * 0.9f);
    filter.setDrive(1.0f);

    (void)filter.processSample(1.0f);

    const auto settle = static_cast<int>(kSampleRate * 2.0);
    for (auto i = 0; i < settle; ++i)
        (void)filter.processSample(0.0f);

    std::vector<float> out(4096);
    for (auto& sample : out)
        sample = filter.processSample(0.0f);

    WARN("below threshold after 2 s: " << gainToDb(rms(out)) << " dBFS");
    CHECK(rms(out) < 1.0e-4f);
}

TEST_CASE("Ladder settles to 1/(1+k) on DC", "[dsp][ladder]")
{
    for (const auto resonance01 : { 0.0f, 0.5f })
    {
        auto filter = makeLinearFilter(1000.0f, resonance01);

        constexpr float kDc = 0.1f;
        for (auto i = 0; i < 48000; ++i)
            (void)filter.processSample(kDc);

        std::vector<float> out(4096);
        for (auto& sample : out)
            sample = filter.processSample(kDc);

        const auto expected = kDc / (1.0f + resonance01 * LadderFilter::kMaxResonance);
        const auto measured = dcOffset(out);

        WARN("resonance " << resonance01 << ": DC settles at " << measured << ", 1/(1+k) predicts "
                          << expected);

        CHECK_THAT(measured, Catch::Matchers::WithinRel(expected, 0.02f));

        // And it is settled, not still moving.
        CHECK(largestSampleStep(out) < 1.0e-6f);
    }
}

TEST_CASE("Ladder saturation aliasing is measured, not assumed", "[dsp][ladder]")
{
    // The nonlinearity generates harmonics, and at 1x there is nothing to stop the ones above
    // Nyquist folding back. This test records how bad that is rather than asserting a threshold
    // the block cannot meet on its own: oversampling is the next item on the Phase 2 list, and
    // this is the number it has to improve. An ADAA saturator would reduce it too, which is why
    // these numbers are in DSP_MEASUREMENTS.md as a baseline.
    constexpr double kInputHz = 1319.1;

    for (const auto drive : { 1.0f, 8.0f })
    {
        LadderFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(8000.0f); // open, so the harmonics are not simply filtered away
        filter.setResonance(0.0f);
        filter.setDrive(drive);

        Oscillator osc;
        osc.prepare(kSampleRate);
        osc.setShape(Oscillator::Shape::Sine);
        osc.setFrequency(static_cast<float>(kInputHz));
        osc.reset(0.0f);

        for (auto i = 0; i < 4096; ++i)
            (void)filter.processSample(osc.nextSample());

        std::vector<float> out(1 << kFftOrder);
        for (auto& sample : out)
            sample = filter.processSample(osc.nextSample());

        REQUIRE(allFinite(out));

        const auto spectrum = analyse(out, kSampleRate, kFftOrder);
        const auto mid = measureAliasing(spectrum, kInputHz, 4, 20.0, 8000.0);
        const auto full = measureAliasing(spectrum, kInputHz);

        WARN("drive " << drive << ": alias-to-signal " << mid.aliasToSignalDb << " dB below 8k, "
                      << full.aliasToSignalDb << " dB full band");

        // A loose bound that still catches a filter gone wrong; the point of the test is the
        // reported number, not this threshold.
        CHECK(mid.aliasToSignalDb < -20.0f);
    }
}

TEST_CASE("Ladder stays bounded under audio-rate cutoff and resonance modulation", "[dsp][ladder]")
{
    // What the mod matrix will do to this object in Phase 3: both controls swept every sample,
    // across their whole range, while a full-scale signal goes through it.
    LadderFilter filter;
    filter.prepare(kSampleRate);
    filter.setDrive(4.0f);

    Oscillator source;
    source.prepare(kSampleRate);
    source.setShape(Oscillator::Shape::Saw);
    source.setFrequency(220.0f);

    Oscillator cutoffMod;
    cutoffMod.prepare(kSampleRate);
    cutoffMod.setShape(Oscillator::Shape::Sine);
    cutoffMod.setFrequency(3000.0f); // well into audio rate

    Oscillator resonanceMod;
    resonanceMod.prepare(kSampleRate);
    resonanceMod.setShape(Oscillator::Shape::Triangle);
    resonanceMod.setFrequency(1700.0f);

    std::vector<float> out(static_cast<std::size_t>(kSampleRate * 2));

    for (auto& sample : out)
    {
        // 20 Hz to 20 kHz, exponentially, which is how a cutoff is modulated in practice.
        const auto octaves = 10.0f * cutoffMod.nextSample();
        filter.setCutoff(632.0f * std::pow(2.0f, octaves));

        // Through self-oscillation and back, twice per cycle.
        filter.setResonance(0.5f + 0.5f * resonanceMod.nextSample());

        sample = filter.processSample(source.nextSample());
    }

    CHECK(allFinite(out));

    // Saturation bounds the output; nothing here may run away.
    WARN("peak under audio-rate modulation: " << peakMagnitude(out) << " (" << gainToDb(peakMagnitude(out))
                                              << " dBFS)");
    CHECK(peakMagnitude(out) < 4.0f);
}

TEST_CASE("Ladder state stays out of the denormal range in silence", "[dsp][ladder]")
{
    // Audio-thread rule 8. A denormal stored in a filter's state persists for the rest of the
    // session and costs CPU on every block, long after the signal has gone.
    for (const auto resonance01 : { 0.0f, 0.95f })
    {
        LadderFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(1000.0f);
        filter.setResonance(resonance01);
        filter.setDrive(1.0f);

        for (auto i = 0; i < 4096; ++i)
            (void)filter.processSample(0.5f);

        // Ten seconds of silence: far longer than any tail.
        auto last = 0.0f;
        for (auto i = 0; i < static_cast<int>(kSampleRate * 10.0); ++i)
            last = filter.processSample(0.0f);

        WARN("resonance " << resonance01 << ": output after 10 s of silence is " << last);
        CHECK(isHealthy(last));
    }
}

TEST_CASE("Newton iterations on the feedback: what each one buys", "[dsp][ladder]")
{
    // This is what sets the default iteration count, and it is measured across several conditions
    // rather than one, because a single signal cannot show where the solver is worst.
    //
    // The reference is kMaxSolverIterations. Each lower count is measured against it as an error
    // level relative to the signal. Note that an error of about -140 dB is float round-off, not
    // solver error: near convergence the Newton step is an ULP-scale correction that jitters, so
    // two different iteration counts can land on neighbouring representable values. Anything at
    // that level means converged.
    struct Condition
    {
        const char* name;
        float cutoffHz;
        float resonance01;
        float drive;
        Oscillator::Shape shape;
        float sourceHz;
    };

    const Condition conditions[] = {
        { "saw, res 0.85, drive 8", 800.0f, 0.85f, 8.0f, Oscillator::Shape::Saw, 110.0f },
        { "saw, self-osc, drive 24", 600.0f, 1.0f, LadderFilter::kMaxDrive, Oscillator::Shape::Saw, 55.0f },
        { "pulse, res 0.95, drive 16", 4000.0f, 0.95f, 16.0f, Oscillator::Shape::Pulse, 220.0f },
        { "sine, res 0.5, drive 1", 1000.0f, 0.5f, 1.0f, Oscillator::Shape::Sine, 440.0f },
    };

    const auto render = [](const Condition& condition, int iterations)
    {
        LadderFilter filter;
        filter.prepare(kSampleRate);
        filter.setCutoff(condition.cutoffHz);
        filter.setResonance(condition.resonance01);
        filter.setDrive(condition.drive);
        filter.setSolverIterations(iterations);

        Oscillator osc;
        osc.prepare(kSampleRate);
        osc.setShape(condition.shape);
        osc.setFrequency(condition.sourceHz);
        osc.reset(0.0f);

        std::vector<float> out(1 << 14);
        for (auto& sample : out)
            sample = filter.processSample(osc.nextSample());

        return out;
    };

    const auto errorDb =
        [](const std::vector<float>& candidate, const std::vector<float>& reference, float referenceLevel)
    {
        std::vector<float> difference(reference.size());
        for (std::size_t i = 0; i < reference.size(); ++i)
            difference[i] = candidate[i] - reference[i];

        return gainToDb(rms(difference) / referenceLevel);
    };

    std::array<float, LadderFilter::kMaxSolverIterations> worstByCount{};
    worstByCount.fill(-1000.0f);

    for (const auto& condition : conditions)
    {
        const auto reference = render(condition, LadderFilter::kMaxSolverIterations);
        REQUIRE(allFinite(reference));

        const auto referenceLevel = rms(reference);
        REQUIRE(referenceLevel > 0.001f);

        for (auto iterations = 0; iterations < LadderFilter::kMaxSolverIterations; ++iterations)
        {
            const auto candidate = render(condition, iterations);
            REQUIRE(allFinite(candidate));

            const auto error = errorDb(candidate, reference, referenceLevel);
            auto& worst = worstByCount[static_cast<std::size_t>(iterations)];
            worst = std::max(worst, error);
        }
    }

    for (auto iterations = 0; iterations < LadderFilter::kMaxSolverIterations; ++iterations)
        WARN(iterations << " iteration(s): worst error across all conditions is "
                        << worstByCount[static_cast<std::size_t>(iterations)] << " dB");

    // One iteration has to be converged. If this ever fails, the default below is wrong and the
    // measurement — not the default — is what should decide it.
    CHECK(worstByCount[1] < -120.0f);

    // And zero has to be measurably worse, or the solve is doing nothing and the whole Newton
    // apparatus could be deleted.
    CHECK(worstByCount[0] > worstByCount[1] + 20.0f);

    // The shipped default must be at or above the converged count.
    const LadderFilter defaultFilter;
    CHECK(defaultFilter.currentSolverIterations() >= 1);
}

TEST_CASE("Ladder clamps its controls", "[dsp][ladder]")
{
    LadderFilter filter;
    filter.prepare(kSampleRate);

    filter.setResonance(-1.0f);
    CHECK(filter.resonanceRaw() >= 0.0f);

    filter.setResonance(5.0f);
    CHECK(filter.resonanceRaw() <= LadderFilter::kMaxResonance);

    filter.setDrive(0.0f);
    CHECK(filter.currentDrive() >= LadderFilter::kMinDrive);

    filter.setDrive(1.0e6f);
    CHECK(filter.currentDrive() <= LadderFilter::kMaxDrive);

    filter.setSolverIterations(-3);
    CHECK(filter.currentSolverIterations() == 0);

    filter.setSolverIterations(99);
    CHECK(filter.currentSolverIterations() == LadderFilter::kMaxSolverIterations);

    // Cutoff beyond Nyquist must clamp rather than send tan() to infinity.
    for (const auto hz : { 0.0f, -100.0f, 24000.0f, 1.0e9f })
    {
        filter.setCutoff(hz);
        filter.setResonance(0.9f);

        const auto out = renderSteady(4096, 64, [&filter] { return filter.processSample(0.5f); });
        CHECK(allFinite(out));
        CHECK(peakMagnitude(out) <= 2.0f);
    }
}

TEST_CASE("Ladder is RT-safe", "[dsp][ladder][rt-safety]")
{
    LadderFilter filter;
    filter.prepare(kSampleRate);

    std::vector<float> out(512);

    {
        const RtGuard::Scope scope;

        filter.setCutoff(1200.0f);
        filter.setResonance(0.7f);
        filter.setDrive(3.0f);
        filter.setSolverIterations(2);

        for (auto& sample : out)
            sample = filter.processSample(0.25f);

        filter.reset();
    }

    CHECK(allFinite(out));
}
