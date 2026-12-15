// Envelope tests.
//
// The timing semantics (ADR-021) are the contract presets depend on, so they are pinned to the
// sample: decay and release take their set time from wherever they start, attack runs at a fixed
// rate toward its peak, every segment lands exactly on its end level. Curves are checked against
// the closed form Envelope::shape(), which is also what the GUI's editor will draw.

#include "DspTestUtils.h"

#include "core/dsp/Envelope.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace relic;
using namespace relic::dsp;
using namespace relic::test;
using Catch::Approx;
using Stage = Envelope::Stage;

namespace
{

constexpr double kRate = 48000.0;

std::vector<float> render(Envelope& env, int count)
{
    std::vector<float> out(static_cast<std::size_t>(count));
    env.process(out);
    return out;
}

EnvelopeParams linear()
{
    EnvelopeParams p;
    p.attackCurve = 0.0f;
    p.decayCurve = 0.0f;
    p.releaseCurve = 0.0f;
    return p;
}

Envelope prepared(const EnvelopeParams& p, double rate = kRate)
{
    Envelope env;
    env.setParams(p);
    env.prepare(rate);
    return env;
}

bool monotonic(std::span<const float> s, bool rising)
{
    for (std::size_t i = 1; i < s.size(); ++i)
        if (rising ? s[i] < s[i - 1] : s[i] > s[i - 1])
            return false;
    return true;
}

} // namespace

TEST_CASE("Linear segments land exactly on their levels at their times", "[dsp][envelope]")
{
    auto p = linear();
    p.attack = 0.010f; // 480 samples
    p.decay = 0.020f;  // 960
    p.sustain = 0.5f;
    p.release = 0.030f; // 1440
    auto env = prepared(p);

    env.gateOn();
    const auto attack = render(env, 480);
    CHECK(attack[0] == Approx(1.0 / 480.0).margin(1e-7));
    CHECK(attack[239] == Approx(0.5).margin(1e-7));
    CHECK(attack[479] == 1.0f);
    CHECK(env.stage() == Stage::Decay); // zero hold is skipped

    const auto decay = render(env, 960);
    CHECK(decay[479] == Approx(0.75).margin(1e-7));
    CHECK(decay[959] == 0.5f);
    CHECK(env.stage() == Stage::Sustain);
    CHECK(std::ranges::all_of(render(env, 1000), [](float x) { return x == 0.5f; }));

    env.gateOff();
    const auto release = render(env, 1440);
    CHECK(release[719] == Approx(0.25).margin(1e-7));
    CHECK(release[1439] == 0.0f);
    CHECK(env.stage() == Stage::Idle);
    CHECK_FALSE(env.active());
}

TEST_CASE("RC segments follow the closed-form curve", "[dsp][envelope]")
{
    // Decay from the peak to sustain over 4800 samples, for curves on both sides of linear.
    constexpr int kDecay = 4800;

    for (const auto curve : { -1.0f, -0.5f, 0.0f, 0.25f, 0.5f, 1.0f })
    {
        auto p = linear();
        p.attack = 0.0f; // straight to the peak
        p.decay = 0.1f;
        p.sustain = 0.2f;
        p.decayCurve = curve;
        auto env = prepared(p);

        env.gateOn();
        REQUIRE(env.value() == 1.0f);
        const auto out = render(env, kDecay);

        const auto k = Envelope::curveSharpness(curve);
        double worst = 0.0;
        for (int i = 0; i < kDecay; ++i)
        {
            const auto expected = 1.0 + (0.2 - 1.0) * Envelope::shape(k, (i + 1.0) / kDecay);
            worst = std::max(worst, std::fabs(out[static_cast<std::size_t>(i)] - expected));
        }

        INFO("curve " << curve);
        CHECK(worst < 1.0e-6);
        CHECK(out.back() == 0.2f);

        // Pin the curve definition itself, which presets store (ADR-021): at full curve the RC
        // spans 60 dB, so halfway through it has covered (1 - 1000^-0.5) / (1 - 1000^-1) of the way.
        if (curve == 1.0f)
            CHECK(out[kDecay / 2 - 1] ==
                  Approx(1.0 - 0.8 * (1.0 - 1.0 / std::sqrt(1000.0)) / (1.0 - 1.0e-3)).margin(1e-5));
        if (curve == 0.0f)
            CHECK(out[kDecay / 2 - 1] == Approx(0.6).margin(1e-6));
    }
}

TEST_CASE("Decay and release take their set time from any starting level", "[dsp][envelope]")
{
    SECTION("release from part-way up the attack")
    {
        auto p = EnvelopeParams{};
        p.attack = 1.0f;
        p.release = 0.05f; // 2400 samples
        auto env = prepared(p);

        env.gateOn();
        (void)render(env, 14400); // 0.3 s into a 1 s attack
        const auto from = env.value();
        REQUIRE(from > 0.1f);
        REQUIRE(from < 0.9f);

        env.gateOff();
        const auto out = render(env, 2400);
        CHECK(out[2398] > 0.0f);
        CHECK(out[2399] == 0.0f);
        CHECK(env.stage() == Stage::Idle);
    }

    SECTION("decay to any sustain level")
    {
        for (const auto sustain : { 0.0f, 0.3f, 0.9f })
        {
            auto p = EnvelopeParams{};
            p.attack = 0.0f;
            p.decay = 0.02f; // 960
            p.sustain = sustain;
            auto env = prepared(p);

            env.gateOn();
            (void)render(env, 959);
            CHECK(env.stage() == Stage::Decay);
            (void)render(env, 1);
            CHECK(env.stage() == Stage::Sustain);
            CHECK(env.value() == sustain);
        }
    }
}

TEST_CASE("Attack runs at a fixed rate, so a retrigger from higher up is shorter", "[dsp][envelope]")
{
    auto p = EnvelopeParams{}; // default attack curve 0.2: an RC charging past the peak
    p.attack = 0.1f;           // 4800 samples from the start level
    p.decay = 0.05f;
    p.sustain = 0.5f;
    p.release = 0.5f;
    auto env = prepared(p);

    env.gateOn();
    auto first = render(env, 4800);
    CHECK(first.back() == 1.0f);
    const auto fullAttackStep = largestSampleStep(first);

    // Let it settle at sustain, then retrigger legato from 0.5.
    (void)render(env, 4800);
    REQUIRE(env.value() == 0.5f);

    const auto k = Envelope::curveSharpness(p.attackCurve);
    const auto target = 1.0 / (1.0 - std::exp(-k)); // start 0, peak 1
    const auto c = std::exp(-k / 4800.0);
    const auto expected =
        static_cast<int>(std::ceil(std::log((1.0 - target) / (0.5 - target)) / std::log(c)));

    env.gateOn();
    const auto second = render(env, 4800);
    const auto reached = static_cast<int>(std::ranges::find(second, 1.0f) - second.begin()) + 1;

    WARN("attack from 0: 4800 samples; from 0.5: " << reached << " (predicted " << expected << ")");
    CHECK(reached == expected);
    CHECK(reached < 4800);

    // No step at the retrigger: the first sample continues from 0.5.
    CHECK(std::fabs(second[0] - 0.5f) <= fullAttackStep);
}

TEST_CASE("Retriggering from the start level restarts the attack there", "[dsp][envelope]")
{
    auto p = linear();
    p.attack = 0.01f;
    p.sustain = 0.6f;
    p.decay = 0.01f;
    p.retriggerFromStart = true;
    auto env = prepared(p);

    env.gateOn();
    (void)render(env, 2000);
    REQUIRE(env.value() == 0.6f);

    env.gateOn();
    const auto out = render(env, 480);
    CHECK(out[0] == Approx(1.0 / 480.0).margin(1e-7));
    CHECK(out[479] == 1.0f);
}

TEST_CASE("Delay and hold last exactly their set times", "[dsp][envelope]")
{
    auto p = linear();
    p.delay = 0.005f;  // 240
    p.attack = 0.010f; // 480
    p.hold = 0.010f;   // 480
    p.decay = 0.010f;
    p.sustain = 0.25f;
    auto env = prepared(p);

    env.gateOn();
    const auto out = render(env, 240 + 480 + 480 + 480);

    CHECK(std::all_of(out.begin(), out.begin() + 240, [](float x) { return x == 0.0f; }));
    CHECK(out[240] > 0.0f);
    CHECK(out[719] == 1.0f);
    CHECK(std::all_of(out.begin() + 720, out.begin() + 1200, [](float x) { return x == 1.0f; }));
    CHECK(out[1200] < 1.0f);
    CHECK(out[1679] == 0.25f);
}

TEST_CASE("Start, peak and end levels shape the whole envelope", "[dsp][envelope]")
{
    // The CS-80-style shape: start at an initial level, rise to an attack level, settle, return.
    auto p = EnvelopeParams{};
    p.startLevel = 0.3f;
    p.peakLevel = 0.8f;
    p.sustain = 0.5f;
    p.endLevel = 0.3f;
    p.attack = 0.02f;
    p.decay = 0.02f;
    p.release = 0.02f;
    auto env = prepared(p);

    CHECK(env.value() == 0.3f);
    env.gateOn();
    const auto attack = render(env, 960);
    CHECK(attack.back() == 0.8f);
    const auto decay = render(env, 960);
    CHECK(decay.back() == 0.5f);
    env.gateOff();
    const auto release = render(env, 960);
    CHECK(release.back() == 0.3f);

    for (const auto* part : { &attack, &decay, &release })
        CHECK(std::ranges::all_of(*part, [](float x) { return x >= 0.3f && x <= 0.8f; }));

    // A falling "attack" (peak below start) works the same way.
    p.startLevel = 1.0f;
    p.peakLevel = 0.0f;
    p.sustain = 0.4f;
    auto falling = prepared(p);
    falling.gateOn();
    const auto down = render(falling, 960);
    CHECK(monotonic(down, false));
    CHECK(down.back() == 0.0f);
}

TEST_CASE("Every curve is monotonic and stays between its end points", "[dsp][envelope]")
{
    for (int step = -4; step <= 4; ++step)
    {
        const auto curve = 0.25f * static_cast<float>(step);
        auto p = EnvelopeParams{};
        p.attack = 0.01f;
        p.decay = 0.01f;
        p.sustain = 0.4f;
        p.release = 0.01f;
        p.attackCurve = curve;
        p.decayCurve = curve;
        p.releaseCurve = curve;
        auto env = prepared(p);

        env.gateOn();
        const auto attack = render(env, 480);
        const auto decay = render(env, 480);
        env.gateOff();
        const auto release = render(env, 480);

        INFO("curve " << curve);
        CHECK(monotonic(attack, true));
        CHECK(monotonic(decay, false));
        CHECK(monotonic(release, false));
        CHECK(std::ranges::all_of(attack, [](float x) { return x >= 0.0f && x <= 1.0f; }));
        CHECK(std::ranges::all_of(decay, [](float x) { return x >= 0.4f && x <= 1.0f; }));
        CHECK(std::ranges::all_of(release, [](float x) { return x >= 0.0f && x <= 0.4f; }));
        CHECK(release.back() == 0.0f);
    }
}

TEST_CASE("Sustain follows a changed level without a step", "[dsp][envelope]")
{
    auto p = EnvelopeParams{};
    p.attack = 0.0f;
    p.decay = 0.02f; // 960 samples: the RC that sustain follows with
    p.sustain = 0.7f;
    auto env = prepared(p);

    env.gateOn();
    (void)render(env, 2000);
    REQUIRE(env.value() == 0.7f);

    p.sustain = 0.3f;
    env.setParams(p);
    const auto out = render(env, 960);

    // An RC that covers 60 dB of the distance in the decay time: a first step of about
    // 0.4 * ln(1000) / 960, and within 0.1% of the distance by the end.
    CHECK(largestSampleStep(out) < 0.4f * 7.0f / 960.0f);
    CHECK(std::fabs(out.back() - 0.3f) < 0.4f * 0.0011f);
    CHECK(monotonic(out, false));
}

TEST_CASE("Changing a time mid-segment keeps the level and the progress", "[dsp][envelope]")
{
    auto p = linear();
    p.attack = 0.0f;
    p.decay = 0.1f; // 4800
    p.sustain = 0.0f;
    auto env = prepared(p);

    env.gateOn();
    (void)render(env, 2400);
    REQUIRE(env.value() == Approx(0.5f).margin(1e-6));

    // Half done; doubling the time leaves half of 9600 samples to go, from where it is.
    p.decay = 0.2f;
    env.setParams(p);
    const auto out = render(env, 4800);
    CHECK(out[0] == Approx(0.5 - 0.5 / 4800.0).margin(1e-6));
    CHECK(out[4798] > 0.0f);
    CHECK(out[4799] == 0.0f);
    CHECK(env.stage() == Stage::Sustain);
}

TEST_CASE("Modulating a time every block neither stalls nor steps the segment", "[dsp][envelope]")
{
    // The mod matrix sets params per block. Nudging the decay time each block must not restart the
    // segment (it would never finish) or step the level.
    auto p = EnvelopeParams{};
    p.attack = 0.0f;
    p.decay = 0.1f;
    p.sustain = 0.0f;
    auto env = prepared(p);
    env.gateOn();

    std::vector<float> out;
    for (int block = 0; block < 200 && env.stage() == Stage::Decay; ++block)
    {
        p.decay = (block % 2 == 0) ? 0.1f : 0.1001f;
        env.setParams(p);
        const auto part = render(env, 32);
        out.insert(out.end(), part.begin(), part.end());
    }

    WARN("decay of 4800 nominal samples finished after " << out.size());
    CHECK(env.stage() == Stage::Sustain);
    CHECK(out.size() < 4800 + 64);
    CHECK(monotonic(out, false));
}

TEST_CASE("Trapezoid mode cycles attack, on, decay and off", "[dsp][envelope]")
{
    auto p = linear();
    p.trapezoid = true;
    p.loop = true;
    p.attack = 0.01f; // 480
    p.hold = 0.02f;   // 960 ("on")
    p.decay = 0.01f;  // 480
    p.off = 0.03f;    // 1440
    constexpr int kPeriod = 480 + 960 + 480 + 1440;
    auto env = prepared(p);

    env.gateOn();
    env.gateOff(); // a trapezoid is triggered, not gated: this changes nothing
    const auto out = render(env, kPeriod * 3);

    CHECK(out[479] == 1.0f);
    CHECK(out[1439] == 1.0f);
    CHECK(out[1919] == 0.0f);
    for (int i = 0; i < kPeriod * 2; ++i)
        REQUIRE(out[static_cast<std::size_t>(i)] == out[static_cast<std::size_t>(i + kPeriod)]);

    SECTION("one-shot when not looping")
    {
        p.loop = false;
        auto once = prepared(p);
        once.gateOn();
        (void)render(once, kPeriod);
        CHECK(once.stage() == Stage::Idle);
        CHECK(once.value() == 0.0f);
    }
}

TEST_CASE("Zero times jump without producing NaN", "[dsp][envelope]")
{
    auto p = EnvelopeParams{};
    p.attack = 0.0f;
    p.decay = 0.0f;
    p.release = 0.0f;
    p.sustain = 0.6f;
    auto env = prepared(p);

    env.gateOn();
    CHECK(env.nextSample() == 0.6f);
    env.gateOff();
    CHECK(env.nextSample() == 0.0f);
    CHECK_FALSE(env.active());

    p.trapezoid = true;
    p.loop = true;
    p.hold = 0.0f;
    p.off = 0.0f;
    auto spin = prepared(p);
    spin.gateOn();
    CHECK(allFinite(render(spin, 1000))); // bounded: Off lasts a sample when looping
}

TEST_CASE("Envelope times do not depend on the sample rate", "[dsp][envelope]")
{
    for (const auto rate : { 44100.0, 96000.0, 192000.0 })
    {
        auto p = EnvelopeParams{};
        p.attack = 0.01f;
        auto env = prepared(p, rate);
        env.gateOn();

        const auto expected = static_cast<int>(std::lround(0.01 * rate));
        (void)render(env, expected - 1);
        CHECK(env.stage() == Stage::Attack);
        (void)render(env, 1);
        CHECK(env.value() == 1.0f);
    }
}

TEST_CASE("Envelope does not allocate or lock on the audio thread", "[dsp][envelope][rt-safety]")
{
    auto p = EnvelopeParams{};
    auto env = prepared(p);
    std::vector<float> block(256);

    {
        const RtGuard::Scope scope;
        for (int i = 0; i < 50; ++i)
        {
            p.decay = 0.1f + 0.001f * static_cast<float>(i);
            env.setParams(p);
            if (i % 10 == 0)
                env.gateOn();
            if (i % 10 == 5)
                env.gateOff();
            env.process(block);
        }
    }
    SUCCEED("no allocation reported");
}

TEST_CASE("Envelope never produces denormals and settles to exact values", "[dsp][envelope]")
{
    auto p = EnvelopeParams{};
    p.attack = 0.0f;
    p.decay = 0.01f; // the sustain-follow rate: 60 dB per 480 samples
    p.sustain = 1.0f;
    auto env = prepared(p);
    env.gateOn();
    (void)render(env, 1000);
    REQUIRE(env.stage() == Stage::Sustain);

    // Sustain chasing a change to 0 is an RC that never arrives on its own; the flush makes it.
    // Unflushed, it would pass through the float subnormals about 7000 samples in.
    p.sustain = 0.0f;
    env.setParams(p);
    const auto out = render(env, static_cast<int>(kRate));

    CHECK(std::ranges::none_of(out, [](float x) { return std::fpclassify(x) == FP_SUBNORMAL; }));
    CHECK(out.back() == 0.0f);
}

TEST_CASE("Random settings and gates keep the envelope finite and within its levels", "[dsp][envelope]")
{
    Rng rng{ 20261215 };
    Envelope env;
    env.prepare(kRate);

    float low = 0.0f;
    float high = 0.0f;
    std::vector<float> block(64);

    for (int i = 0; i < 20000; ++i)
    {
        EnvelopeParams p;
        p.delay = rng.nextUnipolar() < 0.2f ? rng.nextUnipolar() * 0.01f : 0.0f;
        p.attack = rng.nextUnipolar() * 0.05f;
        p.hold = rng.nextUnipolar() < 0.2f ? rng.nextUnipolar() * 0.01f : 0.0f;
        p.decay = rng.nextUnipolar() * 0.05f;
        p.release = rng.nextUnipolar() * 0.05f;
        p.sustain = rng.nextUnipolar() * 2.0f - 1.0f;
        p.startLevel = rng.nextUnipolar() * 2.0f - 1.0f;
        p.peakLevel = rng.nextUnipolar() * 2.0f - 1.0f;
        p.endLevel = rng.nextUnipolar() * 2.0f - 1.0f;
        p.attackCurve = rng.nextUnipolar() * 2.0f - 1.0f;
        p.decayCurve = rng.nextUnipolar() * 2.0f - 1.0f;
        p.releaseCurve = rng.nextUnipolar() * 2.0f - 1.0f;
        p.retriggerFromStart = rng.nextUnipolar() < 0.3f;
        p.trapezoid = rng.nextUnipolar() < 0.1f;
        p.loop = rng.nextUnipolar() < 0.5f;
        p.off = rng.nextUnipolar() * 0.01f;

        // Every level the envelope has been asked to reach bounds where it may be.
        for (const auto level : { p.sustain, p.startLevel, p.peakLevel, p.endLevel })
        {
            low = std::min(low, level);
            high = std::max(high, level);
        }

        env.setParams(p);
        const auto action = rng.nextUnipolar();
        if (action < 0.15f)
            env.gateOn();
        else if (action < 0.3f)
            env.gateOff();

        env.process(block);
        for (const auto x : block)
        {
            REQUIRE(std::isfinite(x));
            REQUIRE(x >= low - 1.0e-6f);
            REQUIRE(x <= high + 1.0e-6f);
        }
    }
}
