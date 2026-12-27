// Analog drift: DriftSource (one wander) and AnalogDrift (tolerance + drift + thermal).
//
// Every statistic is checked against a number derived before the C++ existed, in
// tools/dsp/drift_bspline.py: RMS sqrt(151/945), the autocorrelation at four lags, and the
// up-crossing rate. The rest pins the contract the engines rely on: bounded, smooth, identical at
// any block size and sample rate, seeded by unit, and RT-safe.

#include "core/dsp/AgeModel.h"
#include "core/dsp/AnalogDrift.h"
#include "core/dsp/DriftSource.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using Catch::Approx;

namespace
{
constexpr double kSampleRate = 48000.0;

/** A fast rate for the statistical tests, chosen to make a segment exactly 400 samples, so
    thousands of segments fit in a short run and lags of whole and half segments are whole
    numbers of samples. The shape is the same at any rate; only the segment length changes. */
constexpr int kTestSegment = 400;
constexpr float kTestRateHz =
    static_cast<float>(DriftSource::kUpCrossingsPerSegment * kSampleRate / static_cast<double>(kTestSegment));

/** One wander sampled every @p stride samples, for @p count values. */
[[nodiscard]] std::vector<double> sampleWander(std::uint64_t seed, int stride, int count)
{
    DriftSource source;
    source.prepare(kSampleRate, kTestRateHz);
    source.seed(seed);

    std::vector<double> out(static_cast<std::size_t>(count));
    for (auto& value : out)
    {
        value = source.value();
        source.advance(stride);
    }
    return out;
}

[[nodiscard]] double meanSquare(const std::vector<double>& x)
{
    return std::accumulate(x.begin(), x.end(), 0.0, [](double a, double v) { return a + v * v; }) /
           static_cast<double>(x.size());
}

[[nodiscard]] double autocorrelation(const std::vector<double>& x, std::size_t lag)
{
    auto sum = 0.0;
    for (std::size_t i = 0; i + lag < x.size(); ++i)
        sum += x[i] * x[i + lag];
    return sum / static_cast<double>(x.size() - lag);
}
} // namespace

TEST_CASE("A drift wander stays within its bounds with the predicted RMS", "[dsp][drift]")
{
    // 40 seeds x 2,000 segments, sampled 8 times a segment.
    DriftSource probe;
    probe.prepare(kSampleRate, kTestRateHz);
    REQUIRE(probe.segmentLength() == kTestSegment);
    constexpr int kStride = kTestSegment / 8;

    auto sumSquares = 0.0;
    auto count = 0.0;
    auto peak = 0.0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed)
    {
        const auto x = sampleWander(seed, kStride, 16000);
        sumSquares += meanSquare(x) * static_cast<double>(x.size());
        count += static_cast<double>(x.size());
        for (const auto v : x)
            peak = std::max(peak, std::fabs(v));
    }

    const auto rms = std::sqrt(sumSquares / count);
    const auto predicted = std::sqrt(151.0 / 945.0);
    WARN("RMS " << rms << " against " << predicted << ", peak " << peak);

    CHECK(peak <= 1.0);
    CHECK(rms == Approx(predicted).epsilon(0.01));
}

TEST_CASE("A drift wander has the predicted autocorrelation", "[dsp][drift]")
{
    // Sampled at quarter segments, so lags of 2, 4, 8 and 16 steps are half, one, two and four
    // segments.
    DriftSource probe;
    probe.prepare(kSampleRate, kTestRateHz);
    REQUIRE(probe.segmentLength() == kTestSegment);
    constexpr int kStride = kTestSegment / 4;

    struct Lag
    {
        std::size_t steps;
        double predicted;
    };

    constexpr Lag kLags[] = { { 2, 0.839853 }, { 4, 0.492964 }, { 8, 0.049669 }, { 16, 0.0 } };

    std::vector<double> sums(std::size(kLags), 0.0);
    auto zeroLag = 0.0;
    for (std::uint64_t seed = 100; seed < 140; ++seed)
    {
        const auto x = sampleWander(seed, kStride, 20000);
        zeroLag += autocorrelation(x, 0);
        for (std::size_t i = 0; i < std::size(kLags); ++i)
            sums[i] += autocorrelation(x, kLags[i].steps);
    }

    for (std::size_t i = 0; i < std::size(kLags); ++i)
    {
        const auto measured = sums[i] / zeroLag;
        WARN("lag " << static_cast<double>(kLags[i].steps) / 4.0 << " segments: " << measured << " against "
                    << kLags[i].predicted);
        CHECK(measured == Approx(kLags[i].predicted).margin(0.01));
    }
}

TEST_CASE("A drift wander crosses its centre at the rate it was given", "[dsp][drift]")
{
    // The rate is defined as upward zero crossings per second, so count them.
    for (const auto rateHz : { 50.0f, 200.0f })
    {
        DriftSource source;
        source.prepare(kSampleRate, rateHz);
        source.seed(9);

        constexpr int kSeconds = 400;
        const auto stride = 16;
        auto previous = source.value();
        auto upward = 0;
        for (auto i = 0; i < kSeconds * static_cast<int>(kSampleRate) / stride; ++i)
        {
            source.advance(stride);
            const auto now = source.value();
            if (previous < 0.0f && now >= 0.0f)
                ++upward;
            previous = now;
        }

        const auto measured = static_cast<double>(upward) / kSeconds;
        WARN(rateHz << " Hz: " << measured << " upward crossings per second over " << kSeconds << " s");
        // 20,000 to 80,000 crossings, so the count's own scatter is under 1 %.
        CHECK(measured == Approx(rateHz).epsilon(0.03));
    }
}

TEST_CASE("A drift wander is smooth", "[dsp][drift]")
{
    // A cubic B-spline's slope is a quadratic B-spline of the point differences, which are at
    // most 2, so it never moves more than 2 per segment. Its curvature never jumps either; the
    // second difference per sample is bounded by 4 per segment squared.
    DriftSource source;
    source.prepare(kSampleRate, 200.0f);
    source.seed(3);
    const auto segment = static_cast<double>(source.segmentLength());

    auto previous = static_cast<double>(source.value());
    auto previousStep = 0.0;
    auto worstStep = 0.0;
    auto worstBend = 0.0;
    for (auto i = 0; i < 480000; ++i)
    {
        source.advance(1);
        const auto now = static_cast<double>(source.value());
        const auto step = now - previous;
        worstStep = std::max(worstStep, std::fabs(step));
        if (i > 0)
            worstBend = std::max(worstBend, std::fabs(step - previousStep));
        previous = now;
        previousStep = step;
    }

    WARN("largest step " << worstStep * segment << " per segment, largest bend "
                         << worstBend * segment * segment << " per segment squared");
    CHECK(worstStep <= 2.0 / segment + 1.0e-6);
    CHECK(worstBend <= 4.0 / (segment * segment) + 1.0e-6);
}

TEST_CASE("Drift is identical at any block size", "[dsp][drift]")
{
    // Every value is read at the end of a block. Blocks of 1 to 4096 samples, chosen at random,
    // land on the same samples as a reference run one sample at a time.
    AnalogDrift reference;
    AnalogDrift chunked;
    reference.prepare(kSampleRate, 4, 11);
    chunked.prepare(kSampleRate, 4, 11);

    Rng blocks{ 5 };
    auto position = 0;
    auto mismatches = 0;
    auto checked = 0;
    for (auto block = 0; block < 2000; ++block)
    {
        const auto length = 1 + static_cast<int>(blocks.nextUnipolar() * 4095.0f);
        chunked.advance(length);
        for (auto i = 0; i < length; ++i)
            reference.advance(1);
        position += length;

        for (auto voice = 0; voice < 4; ++voice)
            for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            {
                ++checked;
                if (reference.oscillatorWander(voice, osc) != chunked.oscillatorWander(voice, osc))
                    ++mismatches;
            }
        if (reference.thermalWander() != chunked.thermalWander())
            ++mismatches;
    }

    WARN(checked << " values over " << position << " samples, " << mismatches << " differ");
    CHECK(mismatches == 0);
}

TEST_CASE("Drift follows time, not the sample rate", "[dsp][drift]")
{
    // The same unit at three rates, read at the same moments.
    constexpr double kRates[] = { 44100.0, 48000.0, 96000.0 };
    AnalogDrift drifts[3];
    for (auto i = 0; i < 3; ++i)
        drifts[i].prepare(kRates[i], 1, 21);

    auto worst = 0.0f;
    for (auto second = 1; second <= 120; ++second)
    {
        for (auto i = 0; i < 3; ++i)
            drifts[i].advance(static_cast<int>(kRates[i]));

        for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            for (auto i = 1; i < 3; ++i)
                worst = std::max(
                    worst,
                    std::fabs(drifts[i].oscillatorWander(0, osc) - drifts[0].oscillatorWander(0, osc)));
        for (auto i = 1; i < 3; ++i)
            worst = std::max(worst, std::fabs(drifts[i].thermalWander() - drifts[0].thermalWander()));
    }

    // Segment lengths round to whole samples, so the three drift apart by at most one sample in
    // about 9,000 at 44.1 kHz. Over two minutes that moves the wander by well under a thousandth
    // of its range.
    WARN("largest difference between rates over two minutes: " << worst);
    CHECK(worst < 1.0e-3f);
}

TEST_CASE("Each oscillator wanders on its own; the thermal wander is shared", "[dsp][drift]")
{
    constexpr int kVoices = 8;
    AnalogDrift drift;
    drift.prepare(kSampleRate, kVoices, 4);

    // Ten minutes, read once a second.
    constexpr int kReads = 600;
    std::vector<std::vector<double>> series(static_cast<std::size_t>(kVoices) *
                                            AgeModel::kMaxOscillatorsPerVoice);
    for (auto read = 0; read < kReads; ++read)
    {
        drift.advance(static_cast<int>(kSampleRate));
        for (auto voice = 0; voice < kVoices; ++voice)
            for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
                series[(static_cast<std::size_t>(voice) * AgeModel::kMaxOscillatorsPerVoice) +
                       static_cast<std::size_t>(osc)]
                    .push_back(drift.oscillatorWander(voice, osc));
    }

    auto worstCorrelation = 0.0;
    auto sumCorrelation = 0.0;
    auto pairs = 0;
    for (std::size_t a = 0; a < series.size(); ++a)
        for (std::size_t b = a + 1; b < series.size(); ++b)
        {
            auto ab = 0.0;
            for (std::size_t i = 0; i < kReads; ++i)
                ab += series[a][i] * series[b][i];
            const auto r = ab / std::sqrt(meanSquare(series[a]) * meanSquare(series[b])) / kReads;
            worstCorrelation = std::max(worstCorrelation, std::fabs(r));
            sumCorrelation += r;
            ++pairs;
        }

    // Ten minutes is about 250 segments, so a chance correlation between two independent wanders
    // scatters by about 0.07; across 496 pairs the largest is expected near 0.24 and the mean
    // near 0. Measured: largest 0.217, mean -0.002.
    WARN(pairs << " pairs: mean correlation " << sumCorrelation / pairs << ", largest " << worstCorrelation);
    CHECK(std::fabs(sumCorrelation / pairs) < 0.02);
    CHECK(worstCorrelation < 0.4);

    // The thermal part is common: two oscillators differ only by their tolerance and own wander.
    AgeModel age;
    age.prepare(kVoices, 4);
    age.setAgePercent(100.0f);
    for (auto voice = 0; voice < kVoices; ++voice)
    {
        const auto difference = drift.pitchOffsetCents(age, voice, 0) - drift.pitchOffsetCents(age, voice, 1);
        const auto expected =
            age.oscTuningCents(voice, 0) - age.oscTuningCents(voice, 1) +
            age.driftDepthCents() * (drift.oscillatorWander(voice, 0) - drift.oscillatorWander(voice, 1));
        CHECK(difference == Approx(expected).margin(1.0e-5));
    }
}

TEST_CASE("The pitch offset adds tolerance, drift and thermal, scaled by Age", "[dsp][drift]")
{
    constexpr int kVoices = 4;
    AnalogDrift drift;
    drift.prepare(kSampleRate, kVoices, 77);
    AgeModel age;
    age.prepare(kVoices, 77);

    SECTION("at Age 0 there is no offset at all")
    {
        age.setAgePercent(0.0f);
        for (auto block = 0; block < 200; ++block)
        {
            drift.advance(4096);
            for (auto voice = 0; voice < kVoices; ++voice)
                for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
                    REQUIRE(drift.pitchOffsetCents(age, voice, osc) == 0.0f);
        }
    }

    SECTION("at Age 100 the wandering part never exceeds its depths")
    {
        age.setAgePercent(100.0f);
        auto worst = 0.0f;
        for (auto block = 0; block < 20000; ++block)
        {
            drift.advance(4096);
            for (auto voice = 0; voice < kVoices; ++voice)
                for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
                    worst = std::max(
                        worst,
                        std::fabs(drift.pitchOffsetCents(age, voice, osc) - age.oscTuningCents(voice, osc)));
        }
        WARN("largest wandering offset over 28 minutes: " << worst << " cents");
        CHECK(worst <= AgeModel::kMaxDriftDepthCents + AgeModel::kMaxThermalDepthCents);
    }

    SECTION("and the depth scales linearly, so Age reveals a wander already in progress")
    {
        drift.advance(static_cast<int>(kSampleRate) * 30);
        age.setAgePercent(100.0f);
        const auto full = drift.pitchOffsetCents(age, 1, 2);
        age.setAgePercent(25.0f);
        CHECK(drift.pitchOffsetCents(age, 1, 2) == Approx(0.25f * full).margin(1.0e-5));
    }

    SECTION("out-of-range indices wander by the shared thermal part only")
    {
        age.setAgePercent(100.0f);
        drift.advance(static_cast<int>(kSampleRate) * 30);
        for (const auto& [voice, osc] : { std::pair{ -1, 0 },
                                          std::pair{ kVoices, 0 },
                                          std::pair{ 0, -1 },
                                          std::pair{ 0, AgeModel::kMaxOscillatorsPerVoice } })
        {
            CHECK(drift.oscillatorWander(voice, osc) == 0.0f);
            CHECK(drift.pitchOffsetCents(age, voice, osc) ==
                  Approx(age.thermalDepthCents() * drift.thermalWander()));
        }
    }
}

TEST_CASE("The unit seed decides the wander, and reset replays it", "[dsp][drift]")
{
    AnalogDrift a;
    AnalogDrift b;
    AnalogDrift other;
    a.prepare(kSampleRate, 2, 5);
    b.prepare(kSampleRate, 2, 5);
    other.prepare(kSampleRate, 2, 6);

    std::vector<float> first;
    auto differs = false;
    for (auto block = 0; block < 300; ++block)
    {
        a.advance(4800);
        b.advance(4800);
        other.advance(4800);
        first.push_back(a.oscillatorWander(1, 3));
        REQUIRE(a.oscillatorWander(1, 3) == b.oscillatorWander(1, 3));
        REQUIRE(a.thermalWander() == b.thermalWander());
        differs = differs || a.oscillatorWander(1, 3) != other.oscillatorWander(1, 3);
    }
    CHECK(differs);

    a.reset();
    for (const auto expected : first)
    {
        a.advance(4800);
        REQUIRE(a.oscillatorWander(1, 3) == expected);
    }

    // Reseeding to the same unit is a reset too.
    other.reseed(5);
    for (const auto expected : first)
    {
        other.advance(4800);
        REQUIRE(other.oscillatorWander(1, 3) == expected);
    }
}

TEST_CASE("Drift is RT-safe", "[dsp][drift][rt-safety]")
{
    AnalogDrift drift;
    drift.prepare(kSampleRate, 32, 1);
    AgeModel age;
    age.prepare(32, 1);
    age.setAgePercent(80.0f);

    const auto violationsBefore = RtGuard::violationCount();
    auto accumulated = 0.0f;
    {
        const RtGuard::Scope scope;
        for (auto block = 0; block < 1000; ++block)
        {
            drift.advance(1 + block % 4096);
            for (auto voice = 0; voice < 32; ++voice)
                for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
                    accumulated += drift.pitchOffsetCents(age, voice, osc);
            drift.reset();
            drift.reseed(static_cast<std::uint32_t>(block));
        }
    }

    CHECK(RtGuard::violationCount() == violationsBefore);
    CHECK(std::isfinite(accumulated));
}
