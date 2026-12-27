// Oscillator sync: hard sync and reversing soft sync.
//
// What is asserted: a synced oscillator takes the master's pitch; the sync event is band-limited,
// measured as aliasing against the same sync done naively (the reset or reversal falling on the
// nearest sample, with no correction); a sync that coincides with the slave's own wrap changes
// nothing; reversing sync keeps the value continuous; the master reports where between samples it
// wrapped; and the whole thing stays bounded and RT-safe under audio-rate modulation.

#include "DspTestUtils.h"

#include "core/dsp/Oscillator.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kFftOrder = 15;
constexpr int kLength = 1 << kFftOrder;
constexpr int kSettle = 4800;

using Shape = Oscillator::Shape;
using SyncMode = Oscillator::SyncMode;

/** A master driving a slave through Oscillator's own sync. */
[[nodiscard]] std::vector<float> renderSynced(Shape shape, float masterHz, float slaveHz, SyncMode mode)
{
    Oscillator master;
    Oscillator slave;
    master.prepare(kSampleRate);
    slave.prepare(kSampleRate);
    master.setFrequency(masterHz);
    slave.setFrequency(slaveHz);
    slave.setShape(shape);

    std::vector<float> out(static_cast<std::size_t>(kLength));
    for (auto i = 0; i < kSettle + kLength; ++i)
    {
        (void)master.nextSample();
        if (master.wrapped())
            slave.sync(mode, master.samplesSinceWrap());
        const auto value = slave.nextSample();
        if (i >= kSettle)
            out[static_cast<std::size_t>(i - kSettle)] = value;
    }
    return out;
}

[[nodiscard]] float naiveShape(Shape shape, float p)
{
    switch (shape)
    {
    case Shape::Saw: return 2.0f * p - 1.0f;
    case Shape::Pulse: return p < 0.5f ? 1.0f : -1.0f;
    case Shape::Triangle: return p < 0.5f ? (4.0f * p - 1.0f) : (3.0f - 4.0f * p);
    case Shape::Sine: return std::sin(kTwoPi * p);
    }
    return 0.0f;
}

/** The same sync done the obvious way: the slave resets (or reverses) on the sample after the
    master wraps, with no band-limiting of the shape or of the event. The known-bad reference. */
[[nodiscard]] std::vector<float> renderNaiveSynced(Shape shape, float masterHz, float slaveHz, SyncMode mode)
{
    const auto masterStep = masterHz / static_cast<float>(kSampleRate);
    const auto slaveStep = slaveHz / static_cast<float>(kSampleRate);
    auto masterPhase = 0.0f;
    auto slavePhase = 0.0f;
    auto direction = 1.0f;

    std::vector<float> out(static_cast<std::size_t>(kLength));
    for (auto i = 0; i < kSettle + kLength; ++i)
    {
        if (i >= kSettle)
            out[static_cast<std::size_t>(i - kSettle)] = naiveShape(shape, slavePhase);

        masterPhase += masterStep;
        const auto masterWrapped = masterPhase >= 1.0f;
        if (masterWrapped)
            masterPhase -= 1.0f;

        if (masterWrapped && mode == SyncMode::Hard)
        {
            slavePhase = 0.0f;
            continue;
        }
        if (masterWrapped)
            direction = -direction;

        slavePhase += direction * slaveStep;
        slavePhase -= std::floor(slavePhase);
    }
    return out;
}

[[nodiscard]] AliasReport aliasBelow8k(const std::vector<float>& signal, double fundamentalHz)
{
    return measureAliasing(analyse(signal, kSampleRate, kFftOrder), fundamentalHz, 4, 20.0, 8000.0);
}

struct SyncCase
{
    float masterHz;
    float ratio; // slave frequency over master frequency
};

constexpr SyncCase kCases[] = {
    { 1319.1f, 1.53f },
    { 1319.1f, 2.71f },
    { 523.3f, 3.9f },
};
} // namespace

TEST_CASE("A hard-synced oscillator takes the master's pitch", "[dsp][oscillator][sync]")
{
    // Master at 480 Hz: a period of exactly 100 samples. Whatever the slave's own frequency, the
    // synced waveform repeats with the master's period.
    const auto out = renderSynced(Shape::Saw, 480.0f, 480.0f * 2.37f, SyncMode::Hard);

    auto worst = 0.0f;
    for (std::size_t i = 0; i + 100 < out.size(); ++i)
        worst = std::max(worst, std::fabs(out[i + 100] - out[i]));

    WARN("largest difference between one master period and the next: " << worst);
    CHECK(worst < 1.0e-3f);
}

TEST_CASE("Hard sync is band-limited", "[dsp][oscillator][sync]")
{
    for (const auto shape : { Shape::Saw, Shape::Pulse, Shape::Triangle, Shape::Sine })
    {
        for (const auto& c : kCases)
        {
            const auto slaveHz = c.masterHz * c.ratio;
            const auto corrected =
                aliasBelow8k(renderSynced(shape, c.masterHz, slaveHz, SyncMode::Hard), c.masterHz);
            const auto naive =
                aliasBelow8k(renderNaiveSynced(shape, c.masterHz, slaveHz, SyncMode::Hard), c.masterHz);

            WARN("hard sync, shape " << static_cast<int>(shape) << ", master " << c.masterHz << " Hz, ratio "
                                     << c.ratio << ": " << corrected.aliasToSignalDb << " dB below 8k, naive "
                                     << naive.aliasToSignalDb << " dB");

            // Measured: 34 to 80 dB below the fundamental, 25 to 57 dB better than the naive sync.
            // The limits leave about 5 dB.
            CHECK(corrected.aliasToSignalDb < -30.0f);
            CHECK(corrected.aliasToSignalDb < naive.aliasToSignalDb - 20.0f);
        }
    }
}

TEST_CASE("Reversing soft sync is band-limited", "[dsp][oscillator][sync]")
{
    // The pulse is left out: reversing a pulse is continuous in both value and slope at the event,
    // so there is nothing for the sync itself to correct.
    //
    // The slave changes direction on every master cycle, so its waveform repeats every two: the
    // fundamental is half the master's, and its odd multiples are real harmonics, not aliases.
    for (const auto shape : { Shape::Saw, Shape::Triangle, Shape::Sine })
    {
        for (const auto& c : kCases)
        {
            const auto slaveHz = c.masterHz * c.ratio;
            const auto fundamentalHz = 0.5 * static_cast<double>(c.masterHz);
            const auto corrected =
                aliasBelow8k(renderSynced(shape, c.masterHz, slaveHz, SyncMode::Reverse), fundamentalHz);
            const auto naive =
                aliasBelow8k(renderNaiveSynced(shape, c.masterHz, slaveHz, SyncMode::Reverse), fundamentalHz);

            WARN("reverse sync, shape " << static_cast<int>(shape) << ", master " << c.masterHz
                                        << " Hz, ratio " << c.ratio << ": " << corrected.aliasToSignalDb
                                        << " dB below 8k, naive " << naive.aliasToSignalDb << " dB");

            // Measured: 24 to 79 dB below the fundamental, 31 to 78 dB better than the naive
            // reversal. The limits leave about 4 dB and 11 dB.
            CHECK(corrected.aliasToSignalDb < -20.0f);
            CHECK(corrected.aliasToSignalDb < naive.aliasToSignalDb - 20.0f);
        }
    }
}

TEST_CASE("Hard sync at the slave's own frequency changes nothing", "[dsp][oscillator][sync]")
{
    // Every sync event lands on the slave's own wrap, so the reset is a no-op and its correction
    // must cancel exactly against the one the shape already applies.
    for (const auto shape : { Shape::Saw, Shape::Pulse, Shape::Triangle, Shape::Sine })
    {
        Oscillator master;
        Oscillator synced;
        Oscillator free;
        for (auto* osc : { &master, &synced, &free })
        {
            osc->prepare(kSampleRate);
            osc->setFrequency(1319.1f);
        }
        synced.setShape(shape);
        free.setShape(shape);

        auto worst = 0.0f;
        for (auto i = 0; i < 48000; ++i)
        {
            (void)master.nextSample();
            if (master.wrapped())
                synced.sync(SyncMode::Hard, master.samplesSinceWrap());
            worst = std::max(worst, std::fabs(synced.nextSample() - free.nextSample()));
        }

        WARN("shape " << static_cast<int>(shape) << ": worst difference from the unsynced oscillator "
                      << worst);
        CHECK(worst < 1.0e-4f);
    }
}

TEST_CASE("Reversing sync keeps the value continuous", "[dsp][oscillator][sync]")
{
    // Shapes with no jumps of their own, so any step larger than the shape's steepest slope would be
    // the reversal's. A triangle at f moves at most 4f/fs per sample, a sine 2 pi f/fs.
    constexpr float kSlaveHz = 2000.0f;
    const auto perSampleRate = kSlaveHz / static_cast<float>(kSampleRate);

    for (const auto& [shape, steepest] : { std::pair{ Shape::Triangle, 4.0f * perSampleRate },
                                           std::pair{ Shape::Sine, kTwoPi * perSampleRate } })
    {
        const auto out = renderSynced(shape, 523.3f, kSlaveHz, SyncMode::Reverse);
        const auto worst = largestSampleStep(out);

        WARN("shape " << static_cast<int>(shape) << ": largest step " << worst << ", steepest slope "
                      << steepest);
        CHECK(worst < 1.05f * steepest);
    }

    // And the direction toggles on every master wrap.
    Oscillator master;
    Oscillator slave;
    master.prepare(kSampleRate);
    slave.prepare(kSampleRate);
    master.setFrequency(1000.0f);
    slave.setFrequency(3000.0f);
    auto toggles = 0;
    auto wasReversed = slave.reversed();
    for (auto i = 0; i < 4800; ++i)
    {
        (void)master.nextSample();
        if (master.wrapped())
            slave.sync(SyncMode::Reverse, master.samplesSinceWrap());
        (void)slave.nextSample();
        if (slave.reversed() != wasReversed)
            ++toggles;
        wasReversed = slave.reversed();
    }
    CHECK(toggles >= 99);
    CHECK(toggles <= 100);
}

TEST_CASE("The master reports where between samples it wrapped", "[dsp][oscillator][sync]")
{
    // Against a mirror of the oscillator's own float phase accumulator, with the expected position
    // computed from it in double. (Against a double-precision accumulator the two drift apart by
    // a few millionths of a cycle per second, as the wrap test in OscillatorTests describes, and
    // that drift would swamp what this checks: the arithmetic that turns the phase after a wrap
    // into a time.)
    for (const auto hz : { 1319.1f, 5234.7f, -2000.0f })
    {
        Oscillator osc;
        osc.prepare(kSampleRate);
        osc.setFrequency(hz);

        const auto step = hz / static_cast<float>(kSampleRate);
        auto phase = 0.0f;
        auto worst = 0.0;
        auto wraps = 0;

        for (auto i = 0; i < 48000; ++i)
        {
            (void)osc.nextSample();
            phase += step;
            auto expectedWrap = false;
            if (phase >= 1.0f)
            {
                phase -= 1.0f;
                expectedWrap = true;
            }
            else if (phase < 0.0f)
            {
                phase += 1.0f;
                expectedWrap = true;
            }

            REQUIRE(osc.wrapped() == expectedWrap);
            if (!expectedWrap)
                continue;

            ++wraps;
            const auto p = static_cast<double>(phase);
            const auto dt = std::fabs(static_cast<double>(step));
            const auto expectedAge = step > 0.0f ? p / dt : (1.0 - p) / dt;
            worst = std::max(worst, std::fabs(static_cast<double>(osc.samplesSinceWrap()) - expectedAge));
        }

        WARN(hz << " Hz: " << wraps << " wraps, worst samplesSinceWrap error " << worst);
        CHECK(wraps > 1000);
        CHECK(worst < 1.0e-5);
    }
}

TEST_CASE("Sync stays bounded and RT-safe under audio-rate modulation", "[dsp][oscillator][sync][rt-safety]")
{
    Rng rng{ 7 };
    Oscillator master;
    Oscillator slave;
    master.prepare(kSampleRate);
    slave.prepare(kSampleRate);

    std::vector<float> out(48000);
    {
        const RtGuard::Scope scope;
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            if (i % 64 == 0)
            {
                master.setFrequency(50.0f + 5000.0f * rng.nextUnipolar());
                slave.setFrequency(-8000.0f + 20000.0f * rng.nextUnipolar());
                slave.setShape(static_cast<Shape>(static_cast<int>(i / 64) % 4));
                slave.setPulseWidth(rng.nextUnipolar());
            }
            (void)master.nextSample();
            if (master.wrapped())
                slave.sync(i % 3 == 0 ? SyncMode::Reverse : SyncMode::Hard, master.samplesSinceWrap());
            out[i] = slave.nextSample();
        }
    }

    CHECK(allFinite(out));
    CHECK(peakMagnitude(out) < 2.5f);
}
