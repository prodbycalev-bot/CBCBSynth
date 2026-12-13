// State-variable filter tests.
//
// This filter is linear, so almost everything about it has a closed-form answer and the tests can
// assert against the analogue prototype rather than against a tolerance someone chose. Where a
// number here looks oddly specific it was derived, not measured and then enshrined:
//
//   |LP(fc)| = Q           and  |HP(fc)| = Q         for any Q
//   |BP(fc)| = 1                                      for any Q
//   second-order slopes are 12 dB/octave exactly once clear of the corner
//
// and the structural identity that defines the topology:
//
//   lowpass + highpass + k * bandpass = input        exactly, for every sample

#include "DspTestUtils.h"

#include "core/dsp/Oscillator.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/util/Denormals.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <functional>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;

using OutputPicker = float (*)(const StateVariableFilter::Outputs&);

constexpr float pickLowpass(const StateVariableFilter::Outputs& o) noexcept
{
    return o.lowpass;
}

constexpr float pickBandpass(const StateVariableFilter::Outputs& o) noexcept
{
    return o.bandpass;
}

constexpr float pickBandpassQ(const StateVariableFilter::Outputs& o) noexcept
{
    return o.bandpassQ;
}

constexpr float pickHighpass(const StateVariableFilter::Outputs& o) noexcept
{
    return o.highpass;
}

constexpr float pickNotch(const StateVariableFilter::Outputs& o) noexcept
{
    return o.notch;
}

constexpr float pickAllpass(const StateVariableFilter::Outputs& o) noexcept
{
    return o.allpass;
}

/** Magnitude response of one output at one frequency, as an RMS ratio once settled. */
[[nodiscard]] float
gainDbAt(StateVariableFilter& filter, double freqHz, OutputPicker pick, double settleSeconds = 0.5)
{
    filter.reset();

    Oscillator osc;
    osc.prepare(kSampleRate);
    osc.setShape(Oscillator::Shape::Sine);
    osc.setFrequency(static_cast<float>(freqHz));
    osc.reset(0.0f);

    constexpr float kAmplitude = 0.25f;

    const auto discard = static_cast<int>(kSampleRate * settleSeconds);
    for (auto i = 0; i < discard; ++i)
        (void)filter.processSample(kAmplitude * osc.nextSample());

    std::vector<float> out(1 << 14);
    for (auto& sample : out)
        sample = pick(filter.processSample(kAmplitude * osc.nextSample()));

    return gainToDb(rms(out) / (kAmplitude * 0.70710678f));
}

[[nodiscard]] StateVariableFilter makeFilter(float cutoffHz, float qFactor)
{
    StateVariableFilter filter;
    filter.prepare(kSampleRate);
    filter.setCutoff(cutoffHz);
    filter.setQ(qFactor);
    return filter;
}
} // namespace

TEST_CASE("SVF reconstructs its input from its own outputs", "[dsp][svf]")
{
    // The identity that defines the topology: highpass = x - bandpass - lowpass, so the three
    // recombine to the input exactly. If a coefficient is wrong anywhere in the update, this
    // breaks — which makes it the cheapest possible check that the structure is the structure.
    auto filter = makeFilter(1200.0f, 4.0f);

    Oscillator osc;
    osc.prepare(kSampleRate);
    osc.setShape(Oscillator::Shape::Saw);
    osc.setFrequency(93.0f);
    osc.reset(0.0f);

    auto worstError = 0.0f;

    for (auto i = 0; i < 48000; ++i)
    {
        const auto x = osc.nextSample();
        const auto out = filter.processSample(x);
        const auto reconstructed = out.lowpass + out.highpass + out.bandpass;

        worstError = std::max(worstError, std::abs(reconstructed - x));
    }

    WARN("worst reconstruction error over 1 s: " << worstError);
    CHECK(worstError < 1.0e-5f);
}

TEST_CASE("SVF notch is the sum of its lowpass and highpass", "[dsp][svf]")
{
    auto filter = makeFilter(800.0f, 2.0f);

    for (auto i = 0; i < 4096; ++i)
    {
        const auto out = filter.processSample(0.3f * std::sin(0.01f * static_cast<float>(i)));
        CHECK_THAT(out.notch, Catch::Matchers::WithinAbs(out.lowpass + out.highpass, 1.0e-6f));
        CHECK_THAT(out.peak, Catch::Matchers::WithinAbs(out.lowpass - out.highpass, 1.0e-6f));
        CHECK_THAT(out.allpass,
                   Catch::Matchers::WithinAbs(out.lowpass + out.highpass - out.bandpass, 1.0e-6f));
        CHECK_THAT(out.bandpassQ, Catch::Matchers::WithinRel(filter.qFactor() * out.bandpass, 1.0e-4f));
    }
}

TEST_CASE("SVF lowpass and highpass are Q at the cutoff", "[dsp][svf]")
{
    // Second-order prototype: at the corner the lowpass and highpass magnitudes both equal Q.
    for (const auto qFactor : { 0.5f, StateVariableFilter::kButterworthQ, 2.0f, 8.0f })
    {
        auto filter = makeFilter(1000.0f, qFactor);

        const auto lowAtCutoff = gainDbAt(filter, 1000.0, pickLowpass, 1.0);
        const auto highAtCutoff = gainDbAt(filter, 1000.0, pickHighpass, 1.0);
        const auto expected = gainToDb(qFactor);

        WARN("Q " << qFactor << ": LP at cutoff " << lowAtCutoff << " dB, HP at cutoff " << highAtCutoff
                  << " dB, Q predicts " << expected << " dB");

        CHECK_THAT(lowAtCutoff, Catch::Matchers::WithinAbs(expected, 0.15f));
        CHECK_THAT(highAtCutoff, Catch::Matchers::WithinAbs(expected, 0.15f));
    }
}

TEST_CASE("SVF bandpass conventions each peak where they should", "[dsp][svf]")
{
    // `bandpass` peaks at unity whatever Q is — only the width changes. `bandpassQ` is the raw
    // integrator output and peaks at Q. The two agree only at Q = 1, which is why returning one
    // while expecting the other went unnoticed until this test asked for a specific number at a
    // specific Q.
    for (const auto qFactor : { 0.5f, 1.0f, 4.0f, 16.0f })
    {
        auto filter = makeFilter(1000.0f, qFactor);

        const auto unityAtCutoff = gainDbAt(filter, 1000.0, pickBandpass, 1.0);
        const auto scaledAtCutoff = gainDbAt(filter, 1000.0, pickBandpassQ, 1.0);

        WARN("Q " << qFactor << ": bandpass " << unityAtCutoff << " dB (predicts 0), bandpassQ "
                  << scaledAtCutoff << " dB (predicts " << gainToDb(qFactor) << ")");

        CHECK_THAT(unityAtCutoff, Catch::Matchers::WithinAbs(0.0f, 0.15f));
        CHECK_THAT(scaledAtCutoff, Catch::Matchers::WithinAbs(gainToDb(qFactor), 0.15f));
    }
}

TEST_CASE("SVF rolls off at 12 dB per octave", "[dsp][svf]")
{
    constexpr float kCutoff = 400.0f;
    auto filter = makeFilter(kCutoff, StateVariableFilter::kButterworthQ);

    // Lowpass, above the corner. The prototype gives -24.1 dB and -36.1 dB here, 12.0 dB apart.
    const auto lowAtFour = gainDbAt(filter, kCutoff * 4.0, pickLowpass);
    const auto lowAtEight = gainDbAt(filter, kCutoff * 8.0, pickLowpass);

    // Highpass, below the corner, by the same amount in the other direction.
    const auto highAtQuarter = gainDbAt(filter, kCutoff * 0.25, pickHighpass);
    const auto highAtEighth = gainDbAt(filter, kCutoff * 0.125, pickHighpass);

    WARN("LP: " << lowAtFour << " dB at 4x, " << lowAtEight << " dB at 8x -> " << (lowAtFour - lowAtEight)
                << " dB/octave");
    WARN("HP: " << highAtQuarter << " dB at fc/4, " << highAtEighth << " dB at fc/8 -> "
                << (highAtQuarter - highAtEighth) << " dB/octave");

    CHECK_THAT(lowAtFour - lowAtEight, Catch::Matchers::WithinAbs(12.0f, 0.5f));
    CHECK_THAT(highAtQuarter - highAtEighth, Catch::Matchers::WithinAbs(12.0f, 0.5f));
}

TEST_CASE("SVF is 3 dB down at the cutoff when Q is Butterworth", "[dsp][svf]")
{
    auto filter = makeFilter(1000.0f, StateVariableFilter::kButterworthQ);
    const auto atCutoff = gainDbAt(filter, 1000.0, pickLowpass);

    WARN("Butterworth lowpass at cutoff: " << atCutoff << " dB (predicts -3.01 dB)");
    CHECK_THAT(atCutoff, Catch::Matchers::WithinAbs(-3.0103f, 0.15f));
}

TEST_CASE("SVF passes DC through the lowpass and blocks it in the highpass", "[dsp][svf]")
{
    auto filter = makeFilter(1000.0f, StateVariableFilter::kButterworthQ);

    constexpr float kDc = 0.2f;
    for (auto i = 0; i < 48000; ++i)
        (void)filter.processSample(kDc);

    std::vector<float> low(4096);
    std::vector<float> high(4096);
    std::vector<float> band(4096);

    for (std::size_t i = 0; i < low.size(); ++i)
    {
        const auto out = filter.processSample(kDc);
        low[i] = out.lowpass;
        high[i] = out.highpass;
        band[i] = out.bandpass;
    }

    CHECK_THAT(dcOffset(low), Catch::Matchers::WithinRel(kDc, 1.0e-4f));
    CHECK_THAT(dcOffset(high), Catch::Matchers::WithinAbs(0.0f, 1.0e-5f));
    CHECK_THAT(dcOffset(band), Catch::Matchers::WithinAbs(0.0f, 1.0e-5f));

    // Settled, not still moving.
    CHECK(largestSampleStep(low) < 1.0e-6f);
}

TEST_CASE("SVF highpass passes the top of the band", "[dsp][svf]")
{
    // The bilinear transform maps infinite frequency to Nyquist, so the highpass approaches unity
    // there rather than continuing to rise.
    auto filter = makeFilter(1000.0f, StateVariableFilter::kButterworthQ);
    const auto nearNyquist = gainDbAt(filter, 20000.0, pickHighpass);

    WARN("highpass at 20 kHz: " << nearNyquist << " dB");
    CHECK(nearNyquist > -1.0f);
    CHECK(nearNyquist < 0.5f);
}

TEST_CASE("SVF notch rejects its centre frequency", "[dsp][svf]")
{
    constexpr float kCutoff = 1000.0f;
    auto filter = makeFilter(kCutoff, 4.0f);

    const auto atCentre = gainDbAt(filter, kCutoff, pickNotch, 1.0);
    const auto belowCentre = gainDbAt(filter, kCutoff * 0.25, pickNotch);
    const auto aboveCentre = gainDbAt(filter, kCutoff * 4.0, pickNotch);

    WARN("notch: " << atCentre << " dB at centre, " << belowCentre << " dB below, " << aboveCentre
                   << " dB above");

    // A real null, not a dip. The depth is limited by how exactly the probe sits on the centre,
    // which is why this asks for 40 dB rather than for the floor.
    CHECK(atCentre < -40.0f);
    CHECK_THAT(belowCentre, Catch::Matchers::WithinAbs(0.0f, 0.5f));
    CHECK_THAT(aboveCentre, Catch::Matchers::WithinAbs(0.0f, 0.5f));
}

TEST_CASE("SVF allpass is flat in magnitude", "[dsp][svf]")
{
    auto filter = makeFilter(1000.0f, 2.0f);

    for (const auto freq : { 100.0, 500.0, 1000.0, 2000.0, 10000.0 })
    {
        const auto gain = gainDbAt(filter, freq, pickAllpass, 1.0);
        WARN("allpass at " << freq << " Hz: " << gain << " dB");
        CHECK_THAT(gain, Catch::Matchers::WithinAbs(0.0f, 0.3f));
    }
}

TEST_CASE("SVF pair in series makes the bandpass Dream80 needs", "[dsp][svf]")
{
    // The CS-80 puts a highpass and a lowpass in series per layer rather than using a single
    // bandpass, and the two corners move independently. This is the arrangement Phase 4 will
    // build on, tested here so the building block is known to work in that configuration.
    constexpr float kHighpassHz = 300.0f;
    constexpr float kLowpassHz = 3000.0f;

    auto highpass = makeFilter(kHighpassHz, StateVariableFilter::kButterworthQ);
    auto lowpass = makeFilter(kLowpassHz, StateVariableFilter::kButterworthQ);

    const auto seriesGainDb = [&highpass, &lowpass](double freqHz)
    {
        highpass.reset();
        lowpass.reset();

        Oscillator osc;
        osc.prepare(kSampleRate);
        osc.setShape(Oscillator::Shape::Sine);
        osc.setFrequency(static_cast<float>(freqHz));
        osc.reset(0.0f);

        constexpr float kAmplitude = 0.25f;

        for (auto i = 0; i < 24000; ++i)
            (void)lowpass.processLowpass(highpass.processSample(kAmplitude * osc.nextSample()).highpass);

        std::vector<float> out(1 << 14);
        for (auto& sample : out)
            sample = lowpass.processLowpass(highpass.processSample(kAmplitude * osc.nextSample()).highpass);

        return gainToDb(rms(out) / (kAmplitude * 0.70710678f));
    };

    const auto inBand = seriesGainDb(950.0); // geometric centre of the two corners
    const auto belowBand = seriesGainDb(40.0);
    const auto aboveBand = seriesGainDb(20000.0);

    WARN("series HP+LP: " << belowBand << " dB at 40 Hz, " << inBand << " dB at 950 Hz, " << aboveBand
                          << " dB at 20 kHz");

    CHECK_THAT(inBand, Catch::Matchers::WithinAbs(0.0f, 1.0f));
    CHECK(belowBand < -30.0f);
    CHECK(aboveBand < -30.0f);
}

TEST_CASE("SVF stays bounded under audio-rate cutoff and Q modulation", "[dsp][svf]")
{
    StateVariableFilter filter;
    filter.prepare(kSampleRate);

    Oscillator source;
    source.prepare(kSampleRate);
    source.setShape(Oscillator::Shape::Saw);
    source.setFrequency(220.0f);

    Oscillator cutoffMod;
    cutoffMod.prepare(kSampleRate);
    cutoffMod.setShape(Oscillator::Shape::Sine);
    cutoffMod.setFrequency(2700.0f);

    Oscillator qMod;
    qMod.prepare(kSampleRate);
    qMod.setShape(Oscillator::Shape::Triangle);
    qMod.setFrequency(1300.0f);

    std::vector<float> low(static_cast<std::size_t>(kSampleRate * 2));
    std::vector<float> high(low.size());

    for (std::size_t i = 0; i < low.size(); ++i)
    {
        const auto octaves = 10.0f * cutoffMod.nextSample();
        filter.setCutoff(632.0f * std::pow(2.0f, octaves));
        filter.setResonance(0.5f + 0.5f * qMod.nextSample());

        const auto out = filter.processSample(source.nextSample());
        low[i] = out.lowpass;
        high[i] = out.highpass;
    }

    CHECK(allFinite(low));
    CHECK(allFinite(high));

    WARN("under audio-rate modulation: LP peak " << peakMagnitude(low) << ", HP peak "
                                                 << peakMagnitude(high));

    // A linear filter at Q up to 40 can legitimately amplify, so this bounds it generously; the
    // point is that nothing runs away.
    CHECK(peakMagnitude(low) < 50.0f);
    CHECK(peakMagnitude(high) < 50.0f);
}

TEST_CASE("SVF state stays out of the denormal range in silence", "[dsp][svf]")
{
    // Audio-thread rule 8. Unlike the ladder this cannot self-oscillate, so the state is flushed
    // rather than held above the floor by an injected DC — no offset in the signal path.
    for (const auto qFactor : { StateVariableFilter::kButterworthQ, StateVariableFilter::kMaxQ })
    {
        auto filter = makeFilter(1000.0f, qFactor);

        for (auto i = 0; i < 4096; ++i)
            (void)filter.processSample(0.5f);

        StateVariableFilter::Outputs last{};
        for (auto i = 0; i < static_cast<int>(kSampleRate * 10.0); ++i)
            last = filter.processSample(0.0f);

        WARN("Q " << qFactor << ": lowpass after 10 s of silence is " << last.lowpass);

        CHECK(isHealthy(last.lowpass));
        CHECK(isHealthy(last.bandpass));
        CHECK(isHealthy(last.highpass));
    }
}

TEST_CASE("SVF clamps its controls", "[dsp][svf]")
{
    StateVariableFilter filter;
    filter.prepare(kSampleRate);

    filter.setQ(0.0f);
    CHECK(filter.qFactor() >= StateVariableFilter::kMinQ);

    filter.setQ(1.0e6f);
    CHECK(filter.qFactor() <= StateVariableFilter::kMaxQ);

    filter.setResonance(-1.0f);
    CHECK_THAT(filter.qFactor(), Catch::Matchers::WithinRel(StateVariableFilter::kMinQ, 1.0e-4f));

    filter.setResonance(2.0f);
    CHECK_THAT(filter.qFactor(), Catch::Matchers::WithinRel(StateVariableFilter::kMaxQ, 1.0e-4f));

    for (const auto hz : { 0.0f, -100.0f, 24000.0f, 1.0e9f })
    {
        filter.setCutoff(hz);
        filter.setResonance(0.9f);
        filter.reset();

        const auto out = renderSteady(4096, 64, [&filter] { return filter.processSample(0.5f).lowpass; });

        CHECK(allFinite(out));
        CHECK(peakMagnitude(out) <= 50.0f);
    }
}

TEST_CASE("SVF is RT-safe", "[dsp][svf][rt-safety]")
{
    StateVariableFilter filter;
    filter.prepare(kSampleRate);

    std::vector<float> out(512);

    {
        const RtGuard::Scope scope;

        filter.setCutoff(1500.0f);
        filter.setQ(3.0f);
        filter.setResonance(0.6f);

        for (auto& sample : out)
            sample = filter.processSample(0.25f).lowpass;

        filter.reset();
    }

    CHECK(allFinite(out));
}
