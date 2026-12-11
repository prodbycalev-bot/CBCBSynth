// Tests for the measurement harness itself.
//
// Every later claim in this phase — "aliasing is below -80 dB", "it self-oscillates within 3 cents"
// — is only as good as the instrument making it. So before any DSP block is measured, the harness
// is checked against signals whose spectra are known from theory:
//
//   * a full-scale sine                  -> reads 0 dBFS at exactly its frequency, nothing else
//   * a naive (wrapped ramp) saw         -> reads badly aliased, because it is
//   * an additive band-limited saw       -> reads clean, because it has no content above Nyquist
//
// The naive and additive saws are the known-bad and known-good poles. If the harness could not tell
// them apart, an alias measurement on a real oscillator would mean nothing.

#include "DspTestUtils.h"

#include "core/dsp/DspMath.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using Catch::Approx;
using namespace relic;
using namespace relic::test;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kFftOrder = 15; // 32768 points; about 1.46 Hz per bin at 48 kHz

/** Blackman-Harris sidelobes are about -92 dB, so nothing here may claim to resolve below this.
    Measured in the first test rather than assumed. */
constexpr float kHarnessFloorDb = -85.0f;

[[nodiscard]] std::vector<float> makeSine(double frequencyHz, int numSamples, float amplitude = 1.0f)
{
    std::vector<float> out(static_cast<std::size_t>(numSamples));
    const auto increment = 2.0 * std::numbers::pi * frequencyHz / kSampleRate;

    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = amplitude * static_cast<float>(std::sin(increment * static_cast<double>(i)));

    return out;
}

/** A wrapped ramp: every harmonic above Nyquist folds back. This is what band-limiting exists to
    avoid, and it is the harness's known-bad reference. */
[[nodiscard]] std::vector<float> makeNaiveSaw(double frequencyHz, int numSamples)
{
    std::vector<float> out(static_cast<std::size_t>(numSamples));
    const auto increment = frequencyHz / kSampleRate;
    auto phase = 0.0;

    for (auto& sample : out)
    {
        sample = static_cast<float>(2.0 * phase - 1.0);
        phase += increment;

        if (phase >= 1.0)
            phase -= 1.0;
    }

    return out;
}

/** A saw built by summing only the harmonics that fit below Nyquist. Band-limited by construction,
    so the harness must report it as clean. */
[[nodiscard]] std::vector<float> makeAdditiveSaw(double frequencyHz, int numSamples)
{
    std::vector<float> out(static_cast<std::size_t>(numSamples), 0.0f);
    const auto nyquist = kSampleRate * 0.5;

    for (int harmonic = 1; static_cast<double>(harmonic) * frequencyHz < nyquist; ++harmonic)
    {
        const auto amplitude = 2.0 / (std::numbers::pi * static_cast<double>(harmonic));
        const auto increment =
            2.0 * std::numbers::pi * static_cast<double>(harmonic) * frequencyHz / kSampleRate;
        const auto sign = (harmonic % 2 == 0) ? -1.0 : 1.0;

        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] += static_cast<float>(sign * amplitude * std::sin(increment * static_cast<double>(i)));
    }

    return out;
}

} // namespace

TEST_CASE("A full-scale sine reads 0 dBFS at its own frequency")
{
    constexpr double kFrequency = 1000.0;
    const auto signal = makeSine(kFrequency, 1 << kFftOrder);
    const auto spectrum = analyse(signal, kSampleRate, kFftOrder);

    // The windowing normalisation is the part most easily got wrong, and everything else is
    // expressed relative to a level, so pin it.
    CHECK(spectrum.levelDbAt(kFrequency) == Approx(0.0f).margin(0.1));

    SECTION("and a half-amplitude sine reads -6 dBFS")
    {
        const auto half = makeSine(kFrequency, 1 << kFftOrder, 0.5f);
        const auto halfSpectrum = analyse(half, kSampleRate, kFftOrder);
        CHECK(halfSpectrum.levelDbAt(kFrequency) == Approx(-6.0206f).margin(0.1));
    }
}

TEST_CASE("The harness noise floor is at least as good as it claims")
{
    // A pure sine has no aliasing, so whatever the alias measurement reports for it IS the
    // instrument's floor: window sidelobes plus single-precision arithmetic. Later tests must stay
    // well above this number to mean anything.
    constexpr double kFrequency = 997.0; // deliberately not a bin centre
    const auto signal = makeSine(kFrequency, 1 << kFftOrder);
    const auto spectrum = analyse(signal, kSampleRate, kFftOrder);
    const auto report = measureAliasing(spectrum, kFrequency);

    // The alias report reads single bins, so its fundamental carries the window's scalloping
    // loss — under 0.9 dB for Blackman-Harris. The ratio is what the measurement is for.
    CHECK(report.fundamentalDb == Approx(0.0f).margin(0.9));
    CHECK(report.aliasToSignalDb < kHarnessFloorDb);

    WARN("harness floor with a pure sine: " << report.aliasToSignalDb << " dB");
}

TEST_CASE("A naive saw is measured as badly aliased")
{
    // 2 kHz at 48 kHz has 11 harmonics below Nyquist and the rest fold back. The folded energy is
    // large: the 13th harmonic of a saw is only about -22 dB, and it lands at 2 kHz below Nyquist.
    constexpr double kFrequency = 2000.0;
    const auto signal = makeNaiveSaw(kFrequency, 1 << kFftOrder);
    const auto spectrum = analyse(signal, kSampleRate, kFftOrder);
    const auto report = measureAliasing(spectrum, kFrequency);

    CHECK(report.aliasToSignalDb > -40.0f);
    WARN("naive saw alias-to-signal: " << report.aliasToSignalDb << " dB at " << report.worstAliasHz
                                       << " Hz");
}

TEST_CASE("An additive band-limited saw is measured as clean")
{
    constexpr double kFrequency = 2000.0;
    const auto signal = makeAdditiveSaw(kFrequency, 1 << kFftOrder);
    const auto spectrum = analyse(signal, kSampleRate, kFftOrder);
    const auto report = measureAliasing(spectrum, kFrequency);

    // Band-limited by construction: the only non-harmonic content is the instrument's own floor.
    CHECK(report.aliasToSignalDb < kHarnessFloorDb);
    WARN("additive saw alias-to-signal: " << report.aliasToSignalDb << " dB");

    SECTION("and its harmonic levels follow 1/n")
    {
        // A saw's nth harmonic is 1/n of the fundamental, i.e. -20*log10(n) dB below it.
        const auto fundamental = spectrum.levelDbAt(kFrequency);

        for (const int harmonic : { 2, 3, 5, 8 })
        {
            const auto expected = fundamental - 20.0f * std::log10(static_cast<float>(harmonic));
            CHECK(spectrum.levelDbAt(kFrequency * harmonic) == Approx(expected).margin(0.5));
        }
    }
}

TEST_CASE("The harness tells the known-good and known-bad saws apart by a wide margin")
{
    // The single property everything in this phase depends on.
    constexpr double kFrequency = 2000.0;
    const auto numSamples = 1 << kFftOrder;

    const auto naive =
        measureAliasing(analyse(makeNaiveSaw(kFrequency, numSamples), kSampleRate, kFftOrder), kFrequency);
    const auto additive =
        measureAliasing(analyse(makeAdditiveSaw(kFrequency, numSamples), kSampleRate, kFftOrder), kFrequency);

    CHECK(naive.aliasToSignalDb - additive.aliasToSignalDb > 40.0f);
}

TEST_CASE("Peak frequency estimation is accurate to a fraction of a cent")
{
    // Pitch-tracking tests for self-oscillating filters need to resolve a few cents, which is far
    // finer than the 1.46 Hz bin spacing, so the interpolation has to work.
    for (const double kFrequency : { 55.0, 110.0, 440.0, 1013.7, 5000.0 })
    {
        const auto signal = makeSine(kFrequency, 1 << kFftOrder);
        const auto spectrum = analyse(signal, kSampleRate, kFftOrder);
        const auto estimated = peakFrequencyHz(spectrum, 20.0);

        const auto errorCents = std::fabs(dsp::ratioToCents(static_cast<float>(estimated / kFrequency)));

        CHECK(errorCents < 1.0f);
    }
}

TEST_CASE("Time-domain helpers report what they claim")
{
    SECTION("rms and peak of a full-scale sine")
    {
        const auto signal = makeSine(1000.0, 48000);
        CHECK(rms(signal) == Approx(1.0f / std::sqrt(2.0f)).margin(0.001));
        CHECK(peakMagnitude(signal) == Approx(1.0f).margin(0.001));
    }

    SECTION("dc offset")
    {
        const std::vector<float> offset(1000, 0.25f);
        CHECK(dcOffset(offset) == Approx(0.25f));

        const auto bipolar = makeSine(1000.0, 48000);
        CHECK(dcOffset(bipolar) == Approx(0.0f).margin(0.001));
    }

    SECTION("allFinite catches what it is for")
    {
        std::vector<float> signal(16, 0.5f);
        CHECK(allFinite(signal));

        signal[7] = std::numeric_limits<float>::quiet_NaN();
        CHECK_FALSE(allFinite(signal));

        signal[7] = std::numeric_limits<float>::infinity();
        CHECK_FALSE(allFinite(signal));
    }

    SECTION("largestSampleStep finds a discontinuity a level measurement would miss")
    {
        auto signal = makeSine(100.0, 4800);
        const auto smooth = largestSampleStep(signal);

        // A click of a tenth of full scale barely moves the RMS but must show up here.
        const auto rmsBefore = rms(signal);
        signal[2400] += 0.1f;

        CHECK(rms(signal) == Approx(rmsBefore).margin(0.001));
        CHECK(largestSampleStep(signal) > smooth + 0.05f);
    }
}

TEST_CASE("DspMath conversions round-trip")
{
    SECTION("note and frequency")
    {
        CHECK(dsp::noteToHz(69.0f) == Approx(440.0f));
        CHECK(dsp::noteToHz(57.0f) == Approx(220.0f));
        CHECK(dsp::noteToHz(81.0f) == Approx(880.0f));
        CHECK(dsp::hzToNote(440.0f) == Approx(69.0f));

        // Stepped as integer half-semitones: accumulating 0.5f would make the loop counter
        // itself a floating-point sum, and the values it visits an artefact of that rounding.
        for (int halfSteps = 0; halfSteps <= 254; ++halfSteps)
        {
            const auto note = 0.5f * static_cast<float>(halfSteps);
            CHECK(dsp::hzToNote(dsp::noteToHz(note)) == Approx(note).margin(0.001));
        }
    }

    SECTION("cents")
    {
        CHECK(dsp::centsToRatio(0.0f) == Approx(1.0f));
        CHECK(dsp::centsToRatio(1200.0f) == Approx(2.0f));
        CHECK(dsp::ratioToCents(2.0f) == Approx(1200.0f));
        CHECK(dsp::ratioToCents(dsp::centsToRatio(37.0f)) == Approx(37.0f).margin(0.001));
    }

    SECTION("decibels")
    {
        CHECK(dsp::dbToGain(0.0f) == Approx(1.0f));
        CHECK(dsp::dbToGain(-6.0206f) == Approx(0.5f).margin(0.0001));
        CHECK(dsp::dbToGain(20.0f) == Approx(10.0f).margin(0.0001));
        CHECK(dsp::gainToDb(1.0f) == Approx(0.0f));
        CHECK(dsp::gainToDb(0.5f) == Approx(-6.0206f).margin(0.0001));

        // A silent buffer must measure as a number, not -inf, or every level assertion has to
        // special-case it.
        CHECK(dsp::gainToDb(0.0f) == Approx(-200.0f));
        CHECK(std::isfinite(dsp::gainToDb(0.0f)));
    }

    SECTION("cutoff stays below Nyquist however it is driven")
    {
        // Audio-rate modulation drives cutoff to absurd values; the clamp is what stops a filter
        // exploding, so it is tested at the extremes rather than in the middle.
        for (const float cutoff : { -1.0e6f, -1.0f, 0.0f, 1.0f, 20000.0f, 1.0e6f })
        {
            const auto normalised = dsp::normalisedCutoff(cutoff, kSampleRate);
            CHECK(normalised > 0.0f);
            CHECK(normalised < 0.5f);
            CHECK(std::isfinite(dsp::tptCoefficient(cutoff, kSampleRate)));
            CHECK(dsp::tptCoefficient(cutoff, kSampleRate) > 0.0f);
        }
    }
}
