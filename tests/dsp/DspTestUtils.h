#pragma once

// Measurement helpers for the DSP tests.
//
// The brief asks for measured numbers rather than assertions that something "sounds right", so
// these are the instruments: an FFT with a known sidelobe floor, an alias-to-signal measurement,
// and sub-bin frequency estimation for pitch tracking.
//
// The instrument has its own noise floor and the tests must not claim better than it can see.
// SpectrumHarnessTests.cpp measures that floor against signals whose answers are known in advance
// (a pure sine, a deliberately aliased saw) before any real DSP block is trusted to it.

#include "core/dsp/DspMath.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numeric>
#include <span>
#include <vector>

namespace relic::test
{

/** Magnitude spectrum in dBFS, where 0 dB is a full-scale sine. */
struct Spectrum
{
    std::vector<float> magnitudeDb; // fftSize/2 + 1 entries
    double sampleRate = 0.0;
    int fftSize = 0;

    /** Equivalent noise bandwidth of the analysis window, in bins: N * sum(w^2) / sum(w)^2.
     *
     *  Needed because the spectrum is normalised by coherent gain (sum of w), which is the right
     *  normalisation for reading a tone's amplitude off one bin. Summing power across the main
     *  lobe then over-counts by exactly this factor — about 2.0 bins for Blackman-Harris, which
     *  is why a full-scale sine first measured +3 dB here. Computed from the window actually
     *  generated rather than quoted from a table, so it cannot drift out of step with it.
     */
    double enbwBins = 1.0;

    [[nodiscard]] double binHz() const noexcept { return sampleRate / static_cast<double>(fftSize); }

    [[nodiscard]] int binFor(double hz) const noexcept
    {
        const auto bin = static_cast<int>(std::lround(hz / binHz()));
        return std::clamp(bin, 0, static_cast<int>(magnitudeDb.size()) - 1);
    }

    [[nodiscard]] double hzFor(int bin) const noexcept { return static_cast<double>(bin) * binHz(); }

    /** Level of a tone at `hz`, summed over the window's main lobe.
     *
     *  Reading the single peak bin is wrong, and wrong by an amount that changes with the tone's
     *  frequency: a tone lands between bins (1 kHz at a 32768-point FFT and 48 kHz sits at bin
     *  682.67), and the window then splits its energy across the neighbours. That is scalloping
     *  loss, up to about 0.83 dB for Blackman-Harris, and it made a full-scale sine read -0.37 dB
     *  here. Worse, it varies per harmonic, so a "harmonics follow 1/n" check would see errors
     *  that look like the oscillator's fault.
     *
     *  Blackman-Harris has an 8-bin main lobe, so summing power over +/- 4 bins recovers the
     *  tone's true amplitude regardless of where it falls. Neighbouring noise is summed too,
     *  which is immaterial for a tone well above the floor.
     */
    [[nodiscard]] float levelDbAt(double hz, int guardBins = 4) const noexcept
    {
        const auto centre = binFor(hz);
        const auto first = std::max(0, centre - guardBins);
        const auto last = std::min(static_cast<int>(magnitudeDb.size()) - 1, centre + guardBins);

        double power = 0.0;
        for (int i = first; i <= last; ++i)
        {
            const auto magnitude = dsp::dbToGain(magnitudeDb[static_cast<std::size_t>(i)]);
            power += static_cast<double>(magnitude) * static_cast<double>(magnitude);
        }

        return dsp::gainToDb(static_cast<float>(std::sqrt(power / enbwBins)), -200.0f);
    }

    /** Level of the single strongest bin within +/- guardBins, with no main-lobe summation.
     *
     *  This is what the alias measurement wants: it compares individual bins against each other,
     *  and summing lobes there would merge adjacent alias components. It under-reads an
     *  off-centre tone by up to the scalloping loss, which is under 1 dB and so immaterial
     *  against thresholds measured in tens of dB.
     */
    [[nodiscard]] float peakBinDbNear(double hz, int guardBins = 4) const noexcept
    {
        const auto centre = binFor(hz);
        const auto first = std::max(0, centre - guardBins);
        const auto last = std::min(static_cast<int>(magnitudeDb.size()) - 1, centre + guardBins);

        auto best = magnitudeDb[static_cast<std::size_t>(first)];
        for (int i = first + 1; i <= last; ++i)
            best = std::max(best, magnitudeDb[static_cast<std::size_t>(i)]);

        return best;
    }
};

/** Windowed magnitude spectrum of `signal`.

    Blackman-Harris is used for its roughly -92 dB sidelobes: a rectangular or Hann window would
    smear a strong fundamental across the band and be mistaken for aliasing. That -92 dB is the
    hard limit on what any measurement here can resolve, and the harness tests confirm it.

    `signal` longer than the FFT is truncated; shorter is zero-padded. Analysing a steady tone, take
    the measurement after any attack transient has passed.
*/
[[nodiscard]] inline Spectrum analyse(std::span<const float> signal, double sampleRate, int fftOrder = 15)
{
    const auto fftSize = 1 << fftOrder;
    const auto fftSizeUnsigned = static_cast<std::size_t>(fftSize);

    std::vector<float> data(fftSizeUnsigned * 2, 0.0f);
    const auto count = std::min(signal.size(), fftSizeUnsigned);
    std::copy_n(signal.begin(), count, data.begin());

    juce::dsp::WindowingFunction<float> window{ fftSizeUnsigned,
                                                juce::dsp::WindowingFunction<float>::blackmanHarris,
                                                false };
    window.multiplyWithWindowingTable(data.data(), fftSizeUnsigned);

    // Coherent gain of the window: the sum of its samples divided by its length. A full-scale sine
    // must read 0 dBFS after windowing, so normalise by it rather than by fftSize alone.
    std::vector<float> unity(fftSizeUnsigned, 1.0f);
    window.multiplyWithWindowingTable(unity.data(), fftSizeUnsigned);
    const auto windowSum = std::accumulate(unity.begin(), unity.end(), 0.0);
    const auto windowSumSquares = std::accumulate(
        unity.begin(),
        unity.end(),
        0.0,
        [](double acc, float w) { return acc + static_cast<double>(w) * static_cast<double>(w); });

    juce::dsp::FFT fft{ fftOrder };
    fft.performFrequencyOnlyForwardTransform(data.data(), true);

    Spectrum spectrum;
    spectrum.sampleRate = sampleRate;
    spectrum.fftSize = fftSize;
    spectrum.magnitudeDb.resize(fftSizeUnsigned / 2 + 1);
    spectrum.enbwBins = static_cast<double>(fftSize) * windowSumSquares / (windowSum * windowSum);

    // A real sine of amplitude 1 splits its energy between the positive and negative frequency
    // bins, so the positive-frequency magnitude is half the window sum. Scaling by 2/windowSum puts
    // a full-scale sine at 0 dBFS.
    const auto scale = 2.0 / windowSum;

    for (std::size_t i = 0; i < spectrum.magnitudeDb.size(); ++i)
        spectrum.magnitudeDb[i] =
            dsp::gainToDb(static_cast<float>(static_cast<double>(data[i]) * scale), -200.0f);

    return spectrum;
}

/** What the alias measurement found. `aliasToSignalDb` is the headline number: the worst
    non-harmonic component relative to the fundamental, so more negative is better. */
struct AliasReport
{
    float fundamentalDb = 0.0f;
    float worstAliasDb = 0.0f;
    float aliasToSignalDb = 0.0f;
    double worstAliasHz = 0.0;
};

/** Worst non-harmonic spectral component, relative to the fundamental.

    Every bin within `guardBins` of an integer multiple of `fundamentalHz` is treated as signal;
    everything else between `ignoreBelowHz` and `ignoreAboveHz` is aliasing or noise. Bins below
    `ignoreBelowHz` are skipped because window leakage around DC is not aliasing and would
    dominate the result.

    `ignoreAboveHz` exists because where the worst alias sits matters as much as how loud it is.
    A PolyBLEP's correction has nulls at multiples of the sample rate, so its suppression is
    weakest for components just above Nyquist — which fold back to just below Nyquist, the least
    audible part of the spectrum — and strongest for components far above it, which fold into the
    midrange where aliasing is actually objectionable. Measured across the whole spectrum the
    result is therefore always set by the one bin the method helps least and the ear notices
    least. Pass a limit to ask the question that matters: how much aliasing lands where it can
    be heard. Leave it unset for the full-band figure, which is worth reporting but is a poor
    threshold to assert on.

    Pick a fundamental whose harmonics are many bins apart — a few hundred Hz upwards at a 32768
    point FFT — or the guard bands merge and everything counts as signal.
*/
[[nodiscard]] inline AliasReport measureAliasing(const Spectrum& spectrum,
                                                 double fundamentalHz,
                                                 int guardBins = 4,
                                                 double ignoreBelowHz = 20.0,
                                                 double ignoreAboveHz = 0.0)
{
    AliasReport report;
    report.fundamentalDb = spectrum.peakBinDbNear(fundamentalHz, guardBins);

    const auto numBins = static_cast<int>(spectrum.magnitudeDb.size());
    const auto nyquist = spectrum.sampleRate * 0.5;
    const auto upperHz = ignoreAboveHz > 0.0 ? std::min(ignoreAboveHz, nyquist) : nyquist;

    std::vector<bool> isSignal(static_cast<std::size_t>(numBins), false);

    // Indexed rather than accumulated: repeatedly adding the fundamental drifts, and the drift
    // grows with harmonic number exactly where the harmonics are densest and the guard bands
    // matter most.
    for (auto n = 1; static_cast<double>(n) * fundamentalHz < nyquist; ++n)
    {
        const auto harmonic = static_cast<double>(n) * fundamentalHz;
        const auto centre = spectrum.binFor(harmonic);
        const auto first = std::max(0, centre - guardBins);
        const auto last = std::min(numBins - 1, centre + guardBins);

        for (int i = first; i <= last; ++i)
            isSignal[static_cast<std::size_t>(i)] = true;
    }

    report.worstAliasDb = -200.0f;
    const auto firstBin = std::max(1, spectrum.binFor(ignoreBelowHz));
    const auto lastBin = std::min(numBins - 1, spectrum.binFor(upperHz));

    for (int i = firstBin; i <= lastBin; ++i)
    {
        if (isSignal[static_cast<std::size_t>(i)])
            continue;

        if (spectrum.magnitudeDb[static_cast<std::size_t>(i)] > report.worstAliasDb)
        {
            report.worstAliasDb = spectrum.magnitudeDb[static_cast<std::size_t>(i)];
            report.worstAliasHz = spectrum.hzFor(i);
        }
    }

    report.aliasToSignalDb = report.worstAliasDb - report.fundamentalDb;
    return report;
}

/** Strongest frequency at or above `searchFromHz`, interpolated to sub-bin accuracy.

    Parabolic interpolation over three dB magnitudes. Bin spacing at a 32768-point FFT and 48 kHz
    is about 1.5 Hz, which is 25 cents at 100 Hz — far too coarse for a pitch-tracking test, hence
    the interpolation, which brings the error to a small fraction of a bin for a windowed tone.
*/
[[nodiscard]] inline double peakFrequencyHz(const Spectrum& spectrum, double searchFromHz = 20.0)
{
    const auto numBins = static_cast<int>(spectrum.magnitudeDb.size());
    const auto firstBin = std::max(1, spectrum.binFor(searchFromHz));

    auto peak = firstBin;
    for (int i = firstBin; i < numBins - 1; ++i)
        if (spectrum.magnitudeDb[static_cast<std::size_t>(i)] >
            spectrum.magnitudeDb[static_cast<std::size_t>(peak)])
            peak = i;

    if (peak <= 0 || peak >= numBins - 1)
        return spectrum.hzFor(peak);

    // Converted once: casting the result of `peak - 1` would widen after the arithmetic.
    const auto peakIndex = static_cast<std::size_t>(peak);

    const auto left = static_cast<double>(spectrum.magnitudeDb[peakIndex - 1]);
    const auto centre = static_cast<double>(spectrum.magnitudeDb[peakIndex]);
    const auto right = static_cast<double>(spectrum.magnitudeDb[peakIndex + 1]);

    const auto denominator = left - 2.0 * centre + right;
    const auto offset = denominator == 0.0 ? 0.0 : 0.5 * (left - right) / denominator;

    return spectrum.hzFor(peak) + offset * spectrum.binHz();
}

// --------------------------------------------------------------------------- time-domain helpers

[[nodiscard]] inline float rms(std::span<const float> signal) noexcept
{
    if (signal.empty())
        return 0.0f;

    double sum = 0.0;
    for (const auto s : signal)
        sum += static_cast<double>(s) * static_cast<double>(s);

    return static_cast<float>(std::sqrt(sum / static_cast<double>(signal.size())));
}

[[nodiscard]] inline float peakMagnitude(std::span<const float> signal) noexcept
{
    auto peak = 0.0f;
    for (const auto s : signal)
        peak = std::max(peak, std::fabs(s));

    return peak;
}

/** Mean value. A bipolar oscillator should sit near zero; a non-zero result is DC the engine would
    pass on to the filter and then to the output. */
[[nodiscard]] inline float dcOffset(std::span<const float> signal) noexcept
{
    if (signal.empty())
        return 0.0f;

    double sum = 0.0;
    for (const auto s : signal)
        sum += static_cast<double>(s);

    return static_cast<float>(sum / static_cast<double>(signal.size()));
}

/** True only if every sample is finite. The fuzz and stability tests care about this more than
    about any level. */
[[nodiscard]] inline bool allFinite(std::span<const float> signal) noexcept
{
    return std::ranges::all_of(signal, [](float s) { return std::isfinite(s); });
}

/** Largest jump between consecutive samples, as a click detector. A discontinuity from switching
    oversampling or swapping a filter shows up here when it is inaudible in an RMS measurement. */
[[nodiscard]] inline float largestSampleStep(std::span<const float> signal) noexcept
{
    auto worst = 0.0f;
    for (std::size_t i = 1; i < signal.size(); ++i)
        worst = std::max(worst, std::fabs(signal[i] - signal[i - 1]));

    return worst;
}

/** Fills `destination` by calling `nextSample()` repeatedly. Keeps the render loop out of every
    test body. */
template<typename Generator>
void render(std::span<float> destination, Generator&& nextSample)
{
    for (auto& sample : destination)
        sample = nextSample();
}

/** Renders `count` samples, discarding the first `discard` so a measurement sees steady state. */
template<typename Generator>
[[nodiscard]] std::vector<float> renderSteady(int count, int discard, Generator&& nextSample)
{
    for (int i = 0; i < discard; ++i)
        (void)nextSample();

    std::vector<float> out(static_cast<std::size_t>(count));
    render(out, nextSample);
    return out;
}

} // namespace relic::test
