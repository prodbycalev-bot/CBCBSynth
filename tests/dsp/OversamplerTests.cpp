// Oversampler tests.
//
// What has to hold, and how each is measured without trusting a window's sidelobes (the harness's
// Blackman-Harris floor is near -92 dB, above the stopbands being measured):
//   - passband: a sine through the path keeps its level across 20 Hz .. 20 kHz;
//   - aliasing: a tone generated at the top rate that can only reach the host rate by folding;
//     whatever comes out is alias, measured by RMS;
//   - imaging: the upsampler's whole impulse response, transformed unwindowed, is its exact
//     frequency response;
//   - latency: HighQuality output equals the input delayed by exactly latencyToReport();
//   - real-time: no allocation, block size does not change the output, no denormals;
//   - switching: a crossfaded factor change has no step larger than the signal's own.

#include "DspTestUtils.h"

#include "core/dsp/LadderFilter.h"
#include "core/dsp/Oscillator.h"
#include "core/dsp/Oversampler.h"
#include "core/util/Denormals.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_dsp/juce_dsp.h>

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

constexpr double kHostRate = 44100.0; // the hardest common rate: least room above 20 kHz
constexpr int kBlock = 128;
constexpr double kAudioBandHz = 20000.0;

constexpr std::array<OversamplingMode, 2> kModes{ OversamplingMode::Live, OversamplingMode::HighQuality };

const char* nameOf(OversamplingMode mode)
{
    return mode == OversamplingMode::Live ? "Live" : "HighQuality";
}

std::vector<float> sine(double hz, double rate, int count, double amplitude = 0.5)
{
    std::vector<float> out(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        out[static_cast<std::size_t>(i)] =
            static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * hz * i / rate));
    return out;
}

/** Effect path, one channel, in blocks of `block` (or a repeating pattern of sizes). */
std::vector<float> roundTrip(Oversampler& os, std::span<const float> input, std::span<const int> blockSizes)
{
    std::vector<float> out(input.size());
    std::size_t pos = 0;
    std::size_t pattern = 0;

    while (pos < input.size())
    {
        const auto n = std::min<std::size_t>(
            static_cast<std::size_t>(blockSizes[pattern++ % blockSizes.size()]), input.size() - pos);
        (void)os.upsample(0, input.subspan(pos, n));
        os.downsample(0, std::span<float>{ out }.subspan(pos, n));
        pos += n;
    }

    return out;
}

std::vector<float> roundTrip(Oversampler& os, std::span<const float> input)
{
    const std::array<int, 1> sizes{ kBlock };
    return roundTrip(os, input, sizes);
}

/** Source path: `top` is already at the top rate; returns the host-rate result. */
std::vector<float> fromTopRate(Oversampler& os, std::span<const float> top)
{
    const auto factor = static_cast<std::size_t>(os.factor());
    std::vector<float> out(top.size() / factor);

    for (std::size_t pos = 0; pos < out.size(); pos += kBlock)
    {
        const auto n = std::min<std::size_t>(kBlock, out.size() - pos);
        auto block = os.sourceBlock(0, static_cast<int>(n));
        std::copy_n(top.begin() + static_cast<std::ptrdiff_t>(pos * factor), n * factor, block.begin());
        os.downsample(0, std::span<float>{ out }.subspan(pos, n));
    }

    return out;
}

float rmsOf(std::span<const float> s)
{
    double sum = 0.0;
    for (const auto x : s)
        sum += static_cast<double>(x) * static_cast<double>(x);
    return static_cast<float>(std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, s.size()))));
}

/** Amplitude of the component at `hz` by quadrature over `s`. Exact for a sine with a whole number
    of cycles in `s`, which the caller arranges with binCentred(). */
double amplitudeAt(std::span<const float> s, double hz, double rate)
{
    double re = 0.0;
    double im = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const auto w = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate;
        re += s[i] * std::cos(w);
        im += s[i] * std::sin(w);
    }
    return 2.0 * std::hypot(re, im) / static_cast<double>(s.size());
}

/** The nearest frequency with a whole number of cycles in `count` samples. */
double binCentred(double hz, double rate, int count)
{
    return std::max(1.0, std::round(hz * count / rate)) * rate / count;
}

float db(double ratio)
{
    return static_cast<float>(20.0 * std::log10(std::max(ratio, 1.0e-30)));
}

/** Where a top-rate tone lands after decimation to the host rate. */
double foldedHz(double hz, double hostRate)
{
    const auto wrapped = std::fmod(hz, hostRate);
    return std::min(wrapped, hostRate - wrapped);
}

} // namespace

TEST_CASE("Oversampler at factor 1 is an exact passthrough", "[dsp][oversampling]")
{
    const auto input = sine(1000.0, kHostRate, 1000);

    for (const auto mode : kModes)
        for (const auto use : { OversamplingUse::Source, OversamplingUse::Effect })
        {
            Oversampler os{ 1, 0, mode, use };
            os.prepare(kBlock);
            CHECK(os.factor() == 1);
            CHECK(os.latencyToReport() == 0);
            CHECK(os.filterDelay() == 0.0);

            const auto out = use == OversamplingUse::Effect ? roundTrip(os, input) : fromTopRate(os, input);
            CHECK(std::ranges::equal(out, input));
        }
}

TEST_CASE("Oversampler passband is flat across the audio band", "[dsp][oversampling]")
{
    // Steady-state amplitude of a sine through the path, relative to the input's, each measured by
    // quadrature over a whole number of cycles (an RMS over a fractional cycle count reads the
    // path's delay as a level change: 0.02 dB at 20 Hz for an 87-sample delay). The
    // limit is the halfband's passband ripple, which an equiripple or allpass-pair design ties to
    // the stopband: at 96 dB or more it is far below 0.01 dB.
    constexpr float kFlatDb = 0.01f;
    constexpr int kSettle = 8192;
    constexpr int kMeasure = 16384;

    for (const auto mode : kModes)
        for (int log2 = 1; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        {
            float worst = 0.0f;
            double worstHz = 0.0;

            for (const auto nominal :
                 { 20.0, 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 19500.0, 20000.0 })
            {
                Oversampler os{ 1, log2, mode, OversamplingUse::Effect };
                os.prepare(kBlock);

                const auto hz = binCentred(nominal, kHostRate, kMeasure);
                const auto input = sine(hz, kHostRate, kSettle + kMeasure);
                const auto out = roundTrip(os, input);
                const auto gain = db(amplitudeAt(std::span{ out }.last(kMeasure), hz, kHostRate) /
                                     amplitudeAt(std::span{ input }.last(kMeasure), hz, kHostRate));

                if (std::fabs(gain) > std::fabs(worst))
                {
                    worst = gain;
                    worstHz = hz;
                }
            }

            WARN(nameOf(mode) << " " << (1 << log2) << "x round trip: worst passband deviation " << worst
                              << " dB at " << worstHz << " Hz");
            CHECK(std::fabs(worst) < kFlatDb);
        }
}

TEST_CASE("Oversampler rejects everything that would alias into the audio band", "[dsp][oversampling]")
{
    // A tone at the top rate above host Nyquist reaches the host rate only by folding, so all of
    // the output is alias. Swept across every frequency that folds below 20 kHz.
    constexpr int kSettle = 4096;
    constexpr int kMeasure = 8192;

    for (const auto mode : kModes)
    {
        const auto spec = mode == OversamplingMode::Live ? Oversampler::kLiveStopbandDb
                                                         : Oversampler::kHighQualityStopbandDb;

        for (int log2 = 1; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        {
            const auto factor = 1 << log2;
            const auto topRate = kHostRate * factor;
            float worst = -400.0f;
            double worstHz = 0.0;

            constexpr double kSweepStepHz = 517.0;
            for (int step = 0;; ++step)
            {
                const auto hz = kHostRate - kAudioBandHz + kSweepStepHz * step;
                if (hz >= topRate * 0.5)
                    break;
                if (foldedHz(hz, kHostRate) >= kAudioBandHz)
                    continue;

                Oversampler os{ 1, log2, mode, OversamplingUse::Source };
                os.prepare(kBlock);

                const auto top = sine(hz, topRate, (kSettle + kMeasure) * factor, 1.0);
                const auto out = fromTopRate(os, top);
                // relative to the input tone, whose RMS is 1 / sqrt(2)
                const auto level = db(rmsOf(std::span{ out }.last(kMeasure)) * std::numbers::sqrt2);

                if (level > worst)
                {
                    worst = level;
                    worstHz = hz;
                }
            }

            WARN(nameOf(mode) << " " << factor << "x: worst alias " << worst << " dB (tone at " << worstHz
                              << " Hz folds to " << foldedHz(worstHz, kHostRate) << " Hz)");
            CHECK(worst < spec);
        }
    }
}

TEST_CASE("Oversampler rejects upsampling images", "[dsp][oversampling]")
{
    // The upsampler's impulse response, unwindowed and transformed whole, is its exact response.
    // Images of the audio band sit around every multiple of the host rate up to the top Nyquist.
    constexpr int kFftOrder = 17;
    constexpr int kFftSize = 1 << kFftOrder;

    for (const auto mode : kModes)
    {
        const auto spec = mode == OversamplingMode::Live ? Oversampler::kLiveStopbandDb
                                                         : Oversampler::kHighQualityStopbandDb;

        for (int log2 = 1; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        {
            const auto factor = 1 << log2;
            const auto topRate = kHostRate * factor;

            Oversampler os{ 1, log2, mode, OversamplingUse::Effect };
            os.prepare(kBlock);

            std::vector<float> response;
            std::vector<float> in(kBlock, 0.0f);
            std::vector<float> unused(kBlock);
            in[0] = 1.0f;

            while (static_cast<int>(response.size()) < kFftSize)
            {
                const auto top = os.upsample(0, in);
                response.insert(response.end(), top.begin(), top.end());
                os.downsample(0, unused); // keeps the pair in step
                in[0] = 0.0f;
            }

            // The response must have died away inside the frame, or the transform is not exact.
            REQUIRE(peakMagnitude(std::span{ response }.last(1024)) < 1.0e-9f);

            std::vector<std::complex<float>> timeDomain(kFftSize);
            std::vector<std::complex<float>> spectrum(kFftSize);
            for (int i = 0; i < kFftSize; ++i)
                timeDomain[static_cast<std::size_t>(i)] = response[static_cast<std::size_t>(i)];

            juce::dsp::FFT fft{ kFftOrder };
            fft.perform(timeDomain.data(), spectrum.data(), false); // out-of-place only (juce_FFT.h)

            const auto magnitudeAt = [&](double hz)
            {
                const auto bin = static_cast<std::size_t>(std::lround(hz / topRate * kFftSize));
                return static_cast<double>(std::abs(spectrum[bin]));
            };

            const auto reference = magnitudeAt(1000.0);
            float worst = -400.0f;
            double worstHz = 0.0;

            for (int bin = 1; bin < kFftSize / 2; ++bin)
            {
                const auto hz = topRate * bin / kFftSize;
                if (hz < kHostRate - kAudioBandHz || foldedHz(hz, kHostRate) >= kAudioBandHz)
                    continue;

                const auto level = db(magnitudeAt(hz) / reference);
                if (level > worst)
                {
                    worst = level;
                    worstHz = hz;
                }
            }

            WARN(nameOf(mode) << " " << factor << "x: worst image " << worst << " dB at " << worstHz
                              << " Hz");
            CHECK(worst < spec);
        }
    }
}

TEST_CASE("HighQuality latency is whole and exact on both paths", "[dsp][oversampling]")
{
    // Linear phase means the output is the input delayed by exactly the reported latency, at
    // every frequency in the passband. Compared sample by sample against a delayed copy.
    constexpr double kHz = 997.0; // not a divisor of the rate, so every phase is exercised
    constexpr int kCount = 20000;
    constexpr float kTolerance = 2.0e-5f; // passband ripple at 120 dB is 1e-6; float sums add a little

    for (int log2 = 1; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        for (const auto use : { OversamplingUse::Source, OversamplingUse::Effect })
        {
            Oversampler os{ 1, log2, OversamplingMode::HighQuality, use };
            os.prepare(kBlock);

            const auto latency = os.latencyToReport();
            CHECK(latency > 0);
            CHECK(os.filterDelay() == static_cast<double>(latency));

            const auto host = sine(kHz, kHostRate, kCount);
            const auto out = use == OversamplingUse::Effect
                                 ? roundTrip(os, host)
                                 : fromTopRate(os, sine(kHz, kHostRate * os.factor(), kCount * os.factor()));

            float worst = 0.0f;
            for (int i = latency + 4000; i < kCount; ++i)
                worst = std::max(worst,
                                 std::fabs(out[static_cast<std::size_t>(i)] -
                                           host[static_cast<std::size_t>(i - latency)]));

            WARN((1 << log2) << "x " << (use == OversamplingUse::Effect ? "effect" : "source") << ": latency "
                             << latency << " samples, worst error " << worst);
            CHECK(worst < kTolerance);
        }
}

TEST_CASE("Live mode reports 0 and its real delay is small", "[dsp][oversampling]")
{
    // The architecture reports 0 for Live. This records what is being left unreported, and checks
    // filterDelay() against a measurement: the phase delay of a low tone through the path.
    constexpr int kCount = 1 << 16;
    // Exactly 40 cycles in the measured half, so the quadrature sums have no leakage term: with a
    // fractional cycle count the phase estimate is biased by more than half a sample here.
    constexpr double kHz = 40.0 * kHostRate / (kCount / 2.0);

    for (int log2 = 1; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        for (const auto use : { OversamplingUse::Source, OversamplingUse::Effect })
        {
            Oversampler os{ 1, log2, OversamplingMode::Live, use };
            os.prepare(kBlock);
            CHECK(os.latencyToReport() == 0);

            const auto host = sine(kHz, kHostRate, kCount);
            const auto out = use == OversamplingUse::Effect
                                 ? roundTrip(os, host)
                                 : fromTopRate(os, sine(kHz, kHostRate * os.factor(), kCount * os.factor()));

            // Phase of each against a reference quadrature pair, over whole cycles at the end.
            const auto phaseOf = [&](std::span<const float> s)
            {
                double re = 0.0;
                double im = 0.0;
                for (int i = kCount / 2; i < kCount; ++i)
                {
                    const auto w = 2.0 * std::numbers::pi * kHz * i / kHostRate;
                    re += s[static_cast<std::size_t>(i)] * std::cos(w);
                    im += s[static_cast<std::size_t>(i)] * std::sin(w);
                }
                return std::atan2(re, im);
            };

            const auto measured = (phaseOf(host) - phaseOf(out)) / (2.0 * std::numbers::pi * kHz / kHostRate);

            WARN((1 << log2) << "x " << (use == OversamplingUse::Effect ? "effect" : "source")
                             << ": filterDelay " << os.filterDelay() << ", measured " << measured
                             << " host samples");
            CHECK(measured == Catch::Approx(os.filterDelay()).margin(0.01));
            CHECK(os.filterDelay() < 8.0);
        }
}

TEST_CASE("Oversampler output does not depend on block size", "[dsp][oversampling]")
{
    const auto input = sine(3333.0, kHostRate, 9000);
    const std::array<int, 1> even{ kBlock };
    const std::array<int, 7> ragged{ 1, 7, 128, 3, 64, 127, 2 };

    for (const auto mode : kModes)
        for (int log2 = 0; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        {
            Oversampler a{ 1, log2, mode, OversamplingUse::Effect };
            Oversampler b{ 1, log2, mode, OversamplingUse::Effect };
            a.prepare(kBlock);
            b.prepare(kBlock);

            CHECK(roundTrip(a, input, even) == roundTrip(b, input, ragged));
        }
}

TEST_CASE("Oversampler channels are independent", "[dsp][oversampling]")
{
    const auto left = sine(440.0, kHostRate, 4000);
    const auto right = sine(5000.0, kHostRate, 4000);

    for (const auto mode : kModes)
    {
        Oversampler stereo{ 2, 2, mode, OversamplingUse::Effect };
        Oversampler mono{ 1, 2, mode, OversamplingUse::Effect };
        stereo.prepare(kBlock);
        mono.prepare(kBlock);

        std::vector<float> outLeft(left.size());
        std::vector<float> outRight(right.size());
        for (std::size_t pos = 0; pos < left.size(); pos += kBlock)
        {
            const auto n = std::min<std::size_t>(kBlock, left.size() - pos);
            (void)stereo.upsample(0, std::span{ left }.subspan(pos, n));
            (void)stereo.upsample(1, std::span{ right }.subspan(pos, n));
            stereo.downsample(1, std::span{ outRight }.subspan(pos, n));
            stereo.downsample(0, std::span{ outLeft }.subspan(pos, n));
        }

        CHECK(outLeft == roundTrip(mono, left));
    }
}

TEST_CASE("Oversampler does not allocate or lock on the audio thread", "[dsp][oversampling][rt-safety]")
{
    std::vector<float> host(512, 0.25f);

    for (const auto mode : kModes)
        for (int log2 = 0; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        {
            Oversampler effect{ 2, log2, mode, OversamplingUse::Effect };
            Oversampler source{ 2, log2, mode, OversamplingUse::Source };
            effect.prepare(512);
            source.prepare(512);

            const RtGuard::Scope scope;
            for (const auto n : { 1, 7, 128, 512, 33 })
                for (int channel = 0; channel < 2; ++channel)
                {
                    auto block = std::span{ host }.first(static_cast<std::size_t>(n));
                    (void)effect.upsample(channel, block);
                    effect.downsample(channel, block);

                    auto top = source.sourceBlock(channel, n);
                    std::ranges::fill(top, 0.1f);
                    source.downsample(channel, block);
                }
            effect.reset();
            source.reset();
        }

    SUCCEED("no allocation reported");
}

TEST_CASE("Oversampler never produces denormals and decays to exact zero", "[dsp][oversampling]")
{
    // After an impulse, the IIR allpasses ring down geometrically. Without the per-register flush
    // they would pass through the denormal range; with it the output reaches exact zero. Outputs
    // are checked for true subnormals: a normal float of 1e-30 in an output is harmless (relic's
    // isHealthy() is stricter, at 1e-25, because it is about what filter *state* may hold).
    for (const auto mode : kModes)
        for (int log2 = 1; log2 <= Oversampler::kMaxFactorLog2; ++log2)
        {
            Oversampler os{ 1, log2, mode, OversamplingUse::Effect };
            os.prepare(kBlock);

            std::vector<float> in(kBlock, 0.0f);
            in[0] = 1.0f;
            std::vector<float> out(kBlock);
            int subnormals = 0;
            float smallest = 1.0f;
            const auto inspect = [&](std::span<const float> values)
            {
                for (const auto x : values)
                {
                    subnormals += std::fpclassify(x) == FP_SUBNORMAL ? 1 : 0;
                    if (std::fpclassify(x) != FP_ZERO)
                        smallest = std::min(smallest, std::fabs(x));
                }
            };

            for (int block = 0; block < 4000; ++block) // about 11.6 s
            {
                inspect(os.upsample(0, in));
                os.downsample(0, out);
                inspect(out);
                in[0] = 0.0f;
            }

            WARN(nameOf(mode) << " " << (1 << log2) << "x: " << subnormals
                              << " subnormal outputs, smallest nonzero |output| " << smallest);
            CHECK(subnormals == 0);
            CHECK(std::ranges::all_of(out, [](float x) { return x == 0.0f; }));
        }
}

TEST_CASE("A crossfaded factor change does not click", "[dsp][oversampling]")
{
    // Running 1x and 2x Live side by side, a tone differs between them by the 2x path's delay. A
    // hard switch shows that difference as a step; a 20 ms crossfade must not. The hard switch is
    // measured too, to show the measurement can see a click at all.
    constexpr double kHz = 1000.0;
    constexpr int kCount = 8192;
    constexpr int kSwitchAt = 4000;

    Oversampler before{ 1, 0, OversamplingMode::Live, OversamplingUse::Effect };
    Oversampler after{ 1, 1, OversamplingMode::Live, OversamplingUse::Effect };
    before.prepare(kBlock);
    after.prepare(kBlock);

    const auto input = sine(kHz, kHostRate, kCount);
    const auto a = roundTrip(before, input);
    const auto b = roundTrip(after, input);

    Crossfade fade;
    fade.prepare(kHostRate);

    std::vector<float> faded(kCount);
    std::vector<float> hard(kCount);
    for (int i = 0; i < kCount; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        if (i == kSwitchAt)
            fade.start();
        faded[idx] = i < kSwitchAt ? a[idx] : fade.next(a[idx], b[idx]);
        hard[idx] = i < kSwitchAt ? a[idx] : b[idx];
    }

    const auto steady = largestSampleStep(std::span{ a }.subspan(1000, 2000));
    const auto fadedStep = largestSampleStep(std::span{ faded }.subspan(kSwitchAt - 100, 1200));
    const auto hardStep = largestSampleStep(std::span{ hard }.subspan(kSwitchAt - 100, 1200));

    WARN("largest step: steady " << steady << ", crossfaded " << fadedStep << ", hard switch " << hardStep);
    CHECK(fadedStep < steady * 1.01f);
    CHECK(hardStep > steady * 1.5f);
    CHECK_FALSE(fade.active());
}

TEST_CASE("Oversampling lowers the transistor ladder's aliasing", "[dsp][oversampling][ladder]")
{
    // The same measurement as the ladder's own aliasing test (drive 8, open cutoff, 1319.1 Hz
    // sine), with the filter running at the top rate and the result downsampled. 1x is the
    // baseline recorded in DSP_MEASUREMENTS.md. The harness's window floor is near -92 dB, so a
    // figure there means "below what this measurement can see".
    constexpr double kRate = 48000.0;
    constexpr double kInputHz = 1319.1;
    constexpr int kFftOrder = 15;

    float previous = 0.0f;

    for (int log2 = 0; log2 <= 2; ++log2)
    {
        const auto factor = 1 << log2;
        Oversampler os{ 1, log2, OversamplingMode::Live, OversamplingUse::Source };
        os.prepare(kBlock);

        LadderFilter filter;
        filter.prepare(kRate * factor);
        filter.setCutoff(8000.0f);
        filter.setResonance(0.0f);
        filter.setDrive(8.0f);

        Oscillator osc;
        osc.prepare(kRate * factor);
        osc.setShape(Oscillator::Shape::Sine);
        osc.setFrequency(static_cast<float>(kInputHz));
        osc.reset(0.0f);

        const auto total = 4096 + (1 << kFftOrder);
        std::vector<float> out(static_cast<std::size_t>(total));
        for (int pos = 0; pos < total; pos += kBlock)
        {
            auto top = os.sourceBlock(0, kBlock);
            for (auto& sample : top)
                sample = filter.processSample(osc.nextSample());
            os.downsample(0, std::span{ out }.subspan(static_cast<std::size_t>(pos), kBlock));
        }

        const auto spectrum = analyse(std::span{ out }.last(1 << kFftOrder), kRate, kFftOrder);
        const auto mid = measureAliasing(spectrum, kInputHz, 4, 20.0, 8000.0);
        const auto full = measureAliasing(spectrum, kInputHz);

        WARN(factor << "x Live: alias-to-signal " << mid.aliasToSignalDb << " dB below 8k, "
                    << full.aliasToSignalDb << " dB full band");

        // 2x must buy a large improvement. Beyond that the figure sits on the window's floor, so
        // all that can be asserted is that more oversampling does not make it worse.
        if (log2 == 1)
            CHECK(mid.aliasToSignalDb < previous - 20.0f);
        if (log2 == 2)
            CHECK(mid.aliasToSignalDb < previous + 1.0f);
        previous = mid.aliasToSignalDb;
    }
}
