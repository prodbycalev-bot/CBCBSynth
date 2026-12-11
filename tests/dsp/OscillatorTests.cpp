// Oscillator tests.
//
// The harness tests established the scale these measurements live on: a naive wrapped ramp
// measures about -18 dB alias-to-signal, an additive band-limited saw -94 dB, and the
// measurement instrument's own floor is -92 dB.
//
// ## Why aliasing is measured in bands, and only at high fundamentals
//
// Two things were learned by measuring rather than assuming, and both shape the tests below.
//
// First, a two-sample PolyBLEP's correction has nulls at multiples of the sample rate. Its
// suppression is therefore weakest for partials just above Nyquist, which fold back to just
// below Nyquist, and strongest for partials far above it, which fold into the midrange. Measured
// across the whole spectrum, a 3137 Hz saw's worst alias is the eighth harmonic folded to
// 22.9 kHz, suppressed by only 8.5 dB; the fifteenth harmonic, folded to 940 Hz where aliasing
// is genuinely audible, is suppressed by 68 dB. A full-band figure is thus always set by the one
// component the method helps least and the ear notices least. The full-band number is reported
// for honesty, but the thresholds are set on the audible bands.
//
// Second, this metric only discriminates where the harmonics are sparse. At a 110 Hz
// fundamental a saw has 217 harmonics below Nyquist, the topmost of them legitimately at -47 dB,
// so genuine signal dominates every band an alias could hide in and the measurement says more
// about harmonic density than about band-limiting. Aliasing is therefore measured at high
// fundamentals, where the method is under stress and the spectrum is legible, and the low end is
// covered instead by checking harmonic amplitudes against the ideal 1/n law.
//
// Beating the near-Nyquist figure is what the deferred minBLEP path is for; these numbers are
// the baseline it has to improve on.

#include "DspTestUtils.h"

#include "core/dsp/Oscillator.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kFftOrder = 15;
constexpr int kAnalysisLength = 1 << kFftOrder;

/** Renders a shape into a buffer long enough for the analysis window. */
[[nodiscard]] std::vector<float>
renderShape(Oscillator::Shape shape, float hz, float pulseWidth = 0.5f, int count = kAnalysisLength)
{
    Oscillator osc;
    osc.prepare(kSampleRate);
    osc.setShape(shape);
    osc.setPulseWidth(pulseWidth);
    osc.setFrequency(hz);
    osc.reset(0.0f);

    std::vector<float> out(static_cast<std::size_t>(count));
    for (auto& sample : out)
        sample = osc.nextSample();

    return out;
}

/** The same shapes with every band-limiting correction removed, as the known-bad reference. */
[[nodiscard]] std::vector<float> renderNaive(Oscillator::Shape shape, float hz, float pulseWidth = 0.5f)
{
    const auto increment = hz / static_cast<float>(kSampleRate);
    auto phase = 0.0f;

    std::vector<float> out(static_cast<std::size_t>(kAnalysisLength));

    for (auto& sample : out)
    {
        switch (shape)
        {
        case Oscillator::Shape::Saw: sample = 2.0f * phase - 1.0f; break;
        case Oscillator::Shape::Pulse: sample = phase < pulseWidth ? 1.0f : -1.0f; break;
        case Oscillator::Shape::Triangle:
            sample = phase < 0.5f ? (4.0f * phase - 1.0f) : (3.0f - 4.0f * phase);
            break;
        case Oscillator::Shape::Sine: sample = std::sin(kTwoPi * phase); break;
        }

        phase += increment;
        if (phase >= 1.0f)
            phase -= 1.0f;
    }

    return out;
}

[[nodiscard]] AliasReport aliasOf(std::span<const float> signal, double fundamentalHz)
{
    const auto spectrum = analyse(signal, kSampleRate, kFftOrder);
    return measureAliasing(spectrum, fundamentalHz);
}
} // namespace

TEST_CASE("PolyBLEP saw suppresses audible-band aliasing far below a naive ramp", "[dsp][oscillator]")
{
    // Fundamentals high enough that harmonics are tens of bins apart and none is an exact bin
    // centre, which would flatter the measurement. Thresholds allow roughly 8 dB below the
    // suppression the method is expected to deliver, to cover measurement spread across
    // fundamentals rather than to accommodate any particular result.
    struct Case
    {
        float hz;
        float limitMidDb;  // worst alias below 8 kHz
        float limitHighDb; // worst alias below 16 kHz
    };

    const Case cases[] = {
        { 1319.1f, -50.0f, -40.0f },
        { 3137.3f, -45.0f, -32.0f },
        { 5234.7f, -40.0f, -28.0f },
    };

    for (const auto& c : cases)
    {
        const auto blepSpectrum = analyse(renderShape(Oscillator::Shape::Saw, c.hz), kSampleRate, kFftOrder);
        const auto naiveSpectrum = analyse(renderNaive(Oscillator::Shape::Saw, c.hz), kSampleRate, kFftOrder);

        const auto blepMid = measureAliasing(blepSpectrum, c.hz, 4, 20.0, 8000.0);
        const auto blepHigh = measureAliasing(blepSpectrum, c.hz, 4, 20.0, 16000.0);
        const auto blepFull = measureAliasing(blepSpectrum, c.hz);
        const auto naiveMid = measureAliasing(naiveSpectrum, c.hz, 4, 20.0, 8000.0);

        WARN("saw " << c.hz << " Hz: PolyBLEP " << blepMid.aliasToSignalDb << " dB below 8k ("
                    << blepMid.worstAliasHz << " Hz), " << blepHigh.aliasToSignalDb << " dB below 16k, "
                    << blepFull.aliasToSignalDb << " dB full band (" << blepFull.worstAliasHz
                    << " Hz); naive " << naiveMid.aliasToSignalDb << " dB below 8k");

        CHECK(blepMid.aliasToSignalDb < c.limitMidDb);
        CHECK(blepHigh.aliasToSignalDb < c.limitHighDb);

        // The band-limiting has to be doing the work, not the measurement. In the midrange the
        // method should be worth far more than a few dB.
        CHECK(blepMid.aliasToSignalDb < naiveMid.aliasToSignalDb - 20.0f);
    }
}

TEST_CASE("Saw harmonics follow the ideal 1/n law", "[dsp][oscillator]")
{
    // The test that covers low fundamentals, where the alias metric cannot discriminate. A
    // sawtooth's nth harmonic sits at 1/n of the fundamental, so this checks that band-limiting
    // corrects the discontinuity without colouring the spectrum it is supposed to preserve.
    constexpr float kHz = 110.3f;
    const auto spectrum = analyse(renderShape(Oscillator::Shape::Saw, kHz), kSampleRate, kFftOrder);

    const auto fundamentalDb = spectrum.levelDbAt(kHz);
    auto worstErrorDb = 0.0f;
    auto worstHarmonic = 0;

    // Up to the 40th harmonic: 4.4 kHz, well clear of the region where the correction's own
    // rolloff begins to matter.
    for (auto n = 2; n <= 40; ++n)
    {
        const auto expectedDb = fundamentalDb + 20.0f * std::log10(1.0f / static_cast<float>(n));
        const auto measuredDb = spectrum.levelDbAt(kHz * static_cast<float>(n));
        const auto errorDb = std::abs(measuredDb - expectedDb);

        if (errorDb > worstErrorDb)
        {
            worstErrorDb = errorDb;
            worstHarmonic = n;
        }
    }

    WARN("saw harmonic amplitudes: worst deviation from 1/n is " << worstErrorDb << " dB at harmonic "
                                                                 << worstHarmonic);
    CHECK(worstErrorDb < 0.5f);
}

TEST_CASE("PolyBLEP pulse suppresses audible-band aliasing at several widths", "[dsp][oscillator]")
{
    // A narrow pulse puts its two edges close together, so each one's correction window sees the
    // other's residual; suppression is expected to fall off as the width shrinks.
    struct Case
    {
        float width;
        float limitMidDb;
    };

    const Case cases[] = {
        { 0.5f, -45.0f },
        { 0.25f, -42.0f },
        { 0.1f, -32.0f },
    };

    for (const auto& c : cases)
    {
        constexpr float kHz = 1319.1f;
        const auto blep =
            analyse(renderShape(Oscillator::Shape::Pulse, kHz, c.width), kSampleRate, kFftOrder);
        const auto naive =
            analyse(renderNaive(Oscillator::Shape::Pulse, kHz, c.width), kSampleRate, kFftOrder);

        const auto blepMid = measureAliasing(blep, kHz, 4, 20.0, 8000.0);
        const auto naiveMid = measureAliasing(naive, kHz, 4, 20.0, 8000.0);
        const auto blepFull = measureAliasing(blep, kHz);

        WARN("pulse width " << c.width << ": PolyBLEP " << blepMid.aliasToSignalDb << " dB below 8k, "
                            << blepFull.aliasToSignalDb << " dB full band; naive " << naiveMid.aliasToSignalDb
                            << " dB below 8k");

        CHECK(blepMid.aliasToSignalDb < c.limitMidDb);
        CHECK(blepMid.aliasToSignalDb < naiveMid.aliasToSignalDb - 15.0f);
    }
}

TEST_CASE("PolyBLAMP triangle beats both the naive triangle and the saw", "[dsp][oscillator]")
{
    // A triangle's harmonics already fall at 12 dB/octave rather than 6, and correcting a slope
    // discontinuity is one order better than correcting a step, so the triangle should be the
    // cleanest of the three edged shapes. If the polyBlamp derivation carries a wrong factor the
    // waveform still looks like a triangle — only this measurement shows it.
    constexpr float kHz = 3137.3f;

    const auto blampSpectrum = analyse(renderShape(Oscillator::Shape::Triangle, kHz), kSampleRate, kFftOrder);
    const auto naiveSpectrum = analyse(renderNaive(Oscillator::Shape::Triangle, kHz), kSampleRate, kFftOrder);
    const auto sawSpectrum = analyse(renderShape(Oscillator::Shape::Saw, kHz), kSampleRate, kFftOrder);

    const auto blamp = measureAliasing(blampSpectrum, kHz, 4, 20.0, 8000.0);
    const auto naive = measureAliasing(naiveSpectrum, kHz, 4, 20.0, 8000.0);
    const auto saw = measureAliasing(sawSpectrum, kHz, 4, 20.0, 8000.0);

    WARN("triangle " << kHz << " Hz below 8k: PolyBLAMP " << blamp.aliasToSignalDb << " dB, naive "
                     << naive.aliasToSignalDb << " dB; saw for comparison " << saw.aliasToSignalDb << " dB");

    CHECK(blamp.aliasToSignalDb < -60.0f);
    CHECK(blamp.aliasToSignalDb < naive.aliasToSignalDb - 20.0f);
    CHECK(blamp.aliasToSignalDb < saw.aliasToSignalDb);
}

TEST_CASE("Sine shape is clean and needs no correction", "[dsp][oscillator]")
{
    constexpr float kHz = 997.3f;
    const auto report = aliasOf(renderShape(Oscillator::Shape::Sine, kHz), kHz);

    WARN("sine " << kHz << " Hz: " << report.aliasToSignalDb << " dB");

    // Nothing but the measurement instrument's own floor should be left.
    CHECK(report.aliasToSignalDb < -85.0f);
}

TEST_CASE("Oscillator tracks the requested frequency", "[dsp][oscillator]")
{
    const float frequencies[] = { 55.0f, 220.0f, 1000.0f, 5000.0f };

    for (const auto hz : frequencies)
    {
        for (const auto shape : { Oscillator::Shape::Saw,
                                  Oscillator::Shape::Pulse,
                                  Oscillator::Shape::Triangle,
                                  Oscillator::Shape::Sine })
        {
            const auto signal = renderShape(shape, hz);
            const auto spectrum = analyse(signal, kSampleRate, kFftOrder);
            const auto measured = peakFrequencyHz(spectrum, 20.0);

            // Sub-bin interpolation on a 32768-point window at 48 kHz: one bin is 1.46 Hz, and
            // the strongest partial of every one of these shapes is the fundamental.
            CHECK(std::abs(measured - static_cast<double>(hz)) < 1.0);
        }
    }
}

TEST_CASE("Edged shapes are free of DC", "[dsp][oscillator]")
{
    // A whole number of cycles, so the mean is the waveform's own offset rather than a partial
    // cycle's. 480 cycles of 100 Hz at 48 kHz is exactly 230400 samples.
    constexpr float kHz = 100.0f;
    constexpr int kWholeCycles = 480;
    constexpr int kCount = static_cast<int>(kWholeCycles * (kSampleRate / kHz));

    CHECK(std::abs(dcOffset(renderShape(Oscillator::Shape::Saw, kHz, 0.5f, kCount))) < 1.0e-4f);
    CHECK(std::abs(dcOffset(renderShape(Oscillator::Shape::Triangle, kHz, 0.5f, kCount))) < 1.0e-4f);

    // A 50% pulse is symmetric; an asymmetric one is not, and its DC is the duty cycle. That is
    // the waveform behaving correctly, so the test records the value rather than forbidding it.
    CHECK(std::abs(dcOffset(renderShape(Oscillator::Shape::Pulse, kHz, 0.5f, kCount))) < 1.0e-3f);

    const auto quarter = dcOffset(renderShape(Oscillator::Shape::Pulse, kHz, 0.25f, kCount));
    WARN("25% pulse DC offset: " << quarter << " (ideal -0.5)");
    CHECK_THAT(quarter, Catch::Matchers::WithinAbs(-0.5f, 0.01f));
}

TEST_CASE("Pulse width sets the duty cycle", "[dsp][oscillator]")
{
    constexpr float kHz = 100.0f;
    constexpr int kCount = 48000;

    for (const auto width : { 0.25f, 0.5f, 0.75f })
    {
        const auto signal = renderShape(Oscillator::Shape::Pulse, kHz, width, kCount);

        auto high = 0;
        for (const auto sample : signal)
            if (sample > 0.0f)
                ++high;

        const auto measured = static_cast<float>(high) / static_cast<float>(kCount);
        CHECK_THAT(measured, Catch::Matchers::WithinAbs(width, 0.02f));
    }
}

TEST_CASE("Pulse width is held away from the degenerate extremes", "[dsp][oscillator]")
{
    Oscillator osc;
    osc.prepare(kSampleRate);

    osc.setPulseWidth(0.0f);
    CHECK(osc.currentPulseWidth() >= Oscillator::kMinPulseWidth);

    osc.setPulseWidth(1.0f);
    CHECK(osc.currentPulseWidth() <= 1.0f - Oscillator::kMinPulseWidth);

    osc.setPulseWidth(-5.0f);
    CHECK(osc.currentPulseWidth() >= Oscillator::kMinPulseWidth);
}

TEST_CASE("Negative frequency runs the phase backwards for through-zero FM", "[dsp][oscillator]")
{
    constexpr float kHz = 440.0f;

    const auto forward = renderShape(Oscillator::Shape::Sine, kHz, 0.5f, 4096);
    const auto reverse = renderShape(Oscillator::Shape::Sine, -kHz, 0.5f, 4096);

    // sin(-x) = -sin(x), so a sine started at phase zero and run backwards is the negation of
    // the same sine run forwards. This is the cheapest unambiguous check that the phase really
    // moves the other way rather than the sign being dropped somewhere.
    for (std::size_t i = 0; i < forward.size(); ++i)
        CHECK_THAT(reverse[i], Catch::Matchers::WithinAbs(-forward[i], 1.0e-5f));

    // And the band-limiting still works when the increment is negative.
    const auto reverseSpectrum =
        analyse(renderShape(Oscillator::Shape::Saw, -1319.1f), kSampleRate, kFftOrder);
    const auto forwardSpectrum =
        analyse(renderShape(Oscillator::Shape::Saw, 1319.1f), kSampleRate, kFftOrder);

    const auto reverseAlias = measureAliasing(reverseSpectrum, 1319.1, 4, 20.0, 8000.0);
    const auto forwardAlias = measureAliasing(forwardSpectrum, 1319.1, 4, 20.0, 8000.0);

    WARN("saw at -1319.1 Hz: " << reverseAlias.aliasToSignalDb << " dB below 8k (forward "
                               << forwardAlias.aliasToSignalDb << " dB)");

    // Running backwards must cost nothing: the correction is symmetric in the increment's sign.
    CHECK(reverseAlias.aliasToSignalDb < -50.0f);
    CHECK_THAT(reverseAlias.aliasToSignalDb, Catch::Matchers::WithinAbs(forwardAlias.aliasToSignalDb, 1.0f));
}

TEST_CASE("Frequency magnitude is clamped below Nyquist", "[dsp][oscillator]")
{
    Oscillator osc;
    osc.prepare(kSampleRate);

    // Above Nyquist there is no band-limited waveform to generate, so the request is clamped
    // rather than producing a shape made entirely of aliases.
    for (const auto hz : { 24000.0f, 48000.0f, 1.0e9f, -24000.0f, -1.0e9f })
    {
        osc.setFrequency(hz);
        osc.setShape(Oscillator::Shape::Saw);

        const auto signal = renderSteady(8192, 64, [&osc] { return osc.nextSample(); });
        CHECK(allFinite(signal));
        CHECK(peakMagnitude(signal) <= 1.5f);
    }
}

TEST_CASE("Every shape stays bounded and finite under audio-rate modulation", "[dsp][oscillator]")
{
    // Frequency and pulse width swept every sample, which is what the mod matrix will do to this
    // object in Phase 3. Nothing here may produce a NaN, an infinity or an unbounded value.
    Oscillator osc;
    osc.prepare(kSampleRate);
    osc.setShape(Oscillator::Shape::Pulse);

    Oscillator modulator;
    modulator.prepare(kSampleRate);
    modulator.setShape(Oscillator::Shape::Sine);
    modulator.setFrequency(37.0f);

    std::vector<float> out(static_cast<std::size_t>(kAnalysisLength));

    for (auto& sample : out)
    {
        const auto mod = modulator.nextSample();

        // Through zero and back on every cycle of the modulator.
        osc.setFrequency(2000.0f * mod);
        osc.setPulseWidth(0.5f + 0.49f * mod);

        sample = osc.nextSample();
    }

    CHECK(allFinite(out));
    CHECK(peakMagnitude(out) <= 2.5f);
}

TEST_CASE("Phase reports its wrap so a second oscillator can sync to it", "[dsp][oscillator]")
{
    // Hard sync itself is Phase 2 work still to come; this fixes the contract the syncing
    // oscillator will read, so it is tested before anything depends on it. What hard sync needs
    // is that the wrap is reported on exactly the sample the cycle turns over, every cycle — the
    // spacing, not the total.
    //
    // The total is deliberately allowed one either way. At 1000 Hz and 48 kHz the thousandth
    // wrap falls on sample 48000, one past the end of a 48000-sample window, and float phase
    // accumulation leaves the phase at 0.99964 rather than exactly 0 — a drift of 0.00036 of a
    // cycle per second, four ten-thousandths of a cent, which is inaudible but enough to put the
    // boundary case either side of the edge. Asserting exactly 1000 would be asserting the
    // rounding direction of an accumulator.
    Oscillator osc;
    osc.prepare(kSampleRate);
    osc.setShape(Oscillator::Shape::Saw);
    osc.setFrequency(1000.0f);
    osc.reset(0.0f);

    constexpr int kCount = 48000;
    constexpr int kExpectedPeriod = 48;

    auto wraps = 0;
    auto lastWrapAt = -1;
    auto irregularGaps = 0;

    for (auto i = 0; i < kCount; ++i)
    {
        (void)osc.nextSample();

        if (!osc.wrapped())
            continue;

        if (lastWrapAt >= 0 && (i - lastWrapAt) != kExpectedPeriod)
            ++irregularGaps;

        lastWrapAt = i;
        ++wraps;
    }

    CHECK(irregularGaps == 0);
    CHECK(wraps >= 999);
    CHECK(wraps <= 1000);

    // And the flag is per-sample, not latched: a fresh oscillator one sample into a long cycle
    // must not claim to have wrapped.
    Oscillator slow;
    slow.prepare(kSampleRate);
    slow.setFrequency(1.0f);
    slow.reset(0.0f);
    (void)slow.nextSample();
    CHECK_FALSE(slow.wrapped());
}

TEST_CASE("reset places the phase where asked, wrapping out-of-range values", "[dsp][oscillator]")
{
    Oscillator osc;
    osc.prepare(kSampleRate);

    osc.reset(0.25f);
    CHECK_THAT(osc.phasePosition(), Catch::Matchers::WithinAbs(0.25f, 1.0e-6f));

    osc.reset(1.25f);
    CHECK_THAT(osc.phasePosition(), Catch::Matchers::WithinAbs(0.25f, 1.0e-6f));

    osc.reset(-0.25f);
    CHECK_THAT(osc.phasePosition(), Catch::Matchers::WithinAbs(0.75f, 1.0e-6f));
}

TEST_CASE("Oscillator is RT-safe", "[dsp][oscillator][rt-safety]")
{
    Oscillator osc;
    osc.prepare(kSampleRate);

    std::vector<float> out(512);

    {
        const RtGuard::Scope scope;

        osc.setShape(Oscillator::Shape::Triangle);
        osc.setFrequency(440.0f);
        osc.setPulseWidth(0.3f);
        osc.reset(0.1f);

        for (auto& sample : out)
            sample = osc.nextSample();
    }

    CHECK(allFinite(out));
}
