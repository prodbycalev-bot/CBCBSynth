#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <relic/RelicConfig.h>

#include "core/params/GlobalParams.h"
#include "core/params/Migrations.h"
#include "core/params/ParamFormat.h"
#include "core/params/ParamFrame.h"
#include "core/params/ParamRange.h"
#include "core/params/ParameterRegistry.h"
#include "core/params/ValueSmoother.h"
#include "core/util/RtGuard.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

using namespace relic;
using Catch::Approx;

namespace
{
/** How far master gain's plain value may sit from an exact decibel figure after a trip through the
    normalised float the registry stores.

    One float ULP at 0.83 (where 0 dB sits in -60..+12) is 2^-24, which is 72 * 2^-24 = 4.3e-6 dB
    on that span. Whether the conversion lands on the figure or a ULP away depends on the target:
    x86-64 baseline rounds the product and happens to recover 0 exactly, Apple arm64 fuses it into an
    FMA and reports -1.43e-6. Both are correct; a test that wants an exact zero is testing luck.
*/
constexpr double kMasterGainResolutionDb = 1.0e-5;

/** A finalised registry holding the global table.

    ParameterRegistry is deliberately neither copyable nor movable: the audio thread reads it in
    place and hands out pointers into it, so tests hold one in a fixture rather than returning one
    by value.
*/
struct GlobalRegistry
{
    ParameterRegistry registry;

    GlobalRegistry()
    {
        registry.add(globalParams());
        const auto error = registry.finalise();
        REQUIRE(error.empty());
    }
};

std::string formatted(const ParamSpec& spec, float plain)
{
    char buffer[64]{};
    const auto written = formatValue(spec, plain, buffer, static_cast<int>(sizeof(buffer)));
    CHECK(written == static_cast<int>(std::string{ buffer }.size()));
    return buffer;
}

const ParamSpec& globalSpec(std::string_view id)
{
    for (const auto& spec : globalParams())
        if (spec.id == id)
            return spec;

    throw std::runtime_error("no such global parameter");
}
} // namespace

// ================================================================================================
// ParamRange
// ================================================================================================

TEST_CASE("ParamRange maps linearly and round-trips", "[params][range]")
{
    const auto range = ParamRange::linear(-60.0f, 12.0f);

    CHECK(range.toNormalised(-60.0f) == Approx(0.0f));
    CHECK(range.toNormalised(12.0f) == Approx(1.0f));
    CHECK(range.toNormalised(-24.0f) == Approx(0.5f));

    CHECK(range.fromNormalised(0.0f) == Approx(-60.0f));
    CHECK(range.fromNormalised(1.0f) == Approx(12.0f));
    CHECK(range.fromNormalised(0.5f) == Approx(-24.0f));

    for (int i = 0; i <= 20; ++i)
    {
        const auto normalised = static_cast<float>(i) / 20.0f;
        CHECK(range.toNormalised(range.fromNormalised(normalised)) == Approx(normalised).margin(1.0e-5));
    }
}

TEST_CASE("ParamRange clamps rather than extrapolating", "[params][range]")
{
    const auto range = ParamRange::linear(0.0f, 100.0f);

    CHECK(range.toNormalised(-50.0f) == Approx(0.0f));
    CHECK(range.toNormalised(500.0f) == Approx(1.0f));
    CHECK(range.fromNormalised(-1.0f) == Approx(0.0f));
    CHECK(range.fromNormalised(2.0f) == Approx(100.0f));
}

TEST_CASE("ParamRange::centred puts the chosen value at the midpoint", "[params][range]")
{
    // The reason skew exists: on a linear 20 Hz - 20 kHz control, 1 kHz sits at 5% of the travel,
    // which makes most of the musically useful range unusable.
    const auto range = ParamRange::centred(20.0f, 20000.0f, 1000.0f);

    CHECK(range.fromNormalised(0.5f) == Approx(1000.0f).margin(1.0));
    CHECK(range.toNormalised(1000.0f) == Approx(0.5f).margin(1.0e-4));

    CHECK(range.fromNormalised(0.0f) == Approx(20.0f));
    CHECK(range.fromNormalised(1.0f) == Approx(20000.0f));

    // Monotonic, which a bad skew implementation easily breaks.
    float previous = -1.0f;
    for (int i = 0; i <= 100; ++i)
    {
        const auto value = range.fromNormalised(static_cast<float>(i) / 100.0f);
        CHECK(value > previous);
        previous = value;
    }
}

TEST_CASE("ParamRange snaps to its interval and counts steps", "[params][range]")
{
    const auto range = ParamRange::integral(0, 255);

    CHECK(range.numSteps() == 256);
    CHECK(range.snap(3.4f) == Approx(3.0f));
    CHECK(range.snap(3.6f) == Approx(4.0f));
    CHECK(range.snap(-10.0f) == Approx(0.0f));
    CHECK(range.snap(999.0f) == Approx(255.0f));

    CHECK(ParamRange::linear(0.0f, 1.0f).numSteps() == 0); // continuous

    const auto quarters = ParamRange::linear(0.0f, 1.0f, 0.25f);
    CHECK(quarters.numSteps() == 5);
    CHECK(quarters.snap(0.3f) == Approx(0.25f));
}

TEST_CASE("ParamRange handles a degenerate range without dividing by zero", "[params][range]")
{
    const ParamRange degenerate{ 5.0f, 5.0f, 1.0f, 0.0f };

    CHECK(degenerate.toNormalised(5.0f) == Approx(0.0f));
    CHECK(std::isfinite(degenerate.fromNormalised(0.5f)));
    CHECK(ParamRange::skewForCentre(1.0f, 1.0f, 1.0f) == Approx(1.0f));
}

// ================================================================================================
// Formatting and parsing
// ================================================================================================

TEST_CASE("formatValue renders units the way a readout should", "[params][format]")
{
    const auto& master = globalSpec(ids::kMasterGain);
    CHECK(formatted(master, 0.0f) == "+0.0 dB");
    CHECK(formatted(master, -6.5f) == "-6.5 dB");
    CHECK(formatted(master, -60.0f) == "-inf dB"); // bottom of the range means silence

    const auto& age = globalSpec(ids::kAge);
    CHECK(formatted(age, 25.0f) == "25.0 %");

    const auto& mode = globalSpec(ids::kVoiceMode);
    CHECK(formatted(mode, 0.0f) == "Poly");
    CHECK(formatted(mode, 3.0f) == "Unison");
    CHECK(formatted(mode, 99.0f) == "99"); // out of range: show the number, never the wrong name

    const auto& extended = globalSpec(ids::kExtendedVoices);
    CHECK(formatted(extended, 0.0f) == "Off");
    CHECK(formatted(extended, 1.0f) == "On");

    const auto& unit = globalSpec(ids::kUnitSeed);
    CHECK(formatted(unit, 7.0f) == "7");
}

TEST_CASE("formatValue never shows a negative zero", "[params][format]")
{
    // A value that rounds to zero at the readout's precision must read as zero. The concrete case:
    // master gain defaults to 0 dB, is stored normalised as 60/72, and comes back as -1.43e-6 dB
    // wherever the compiler fuses the conversion into an FMA (Apple arm64 does, x86-64 baseline
    // does not). printf's "%+.1f" renders that as "-0.0 dB", which is what a Mac user would see.
    const auto& master = globalSpec(ids::kMasterGain);
    CHECK(formatted(master, -1.43e-6f) == "+0.0 dB");
    CHECK(formatted(master, -0.04f) == "+0.0 dB");
    CHECK(formatted(master, -0.06f) == "-0.1 dB"); // rounds away from zero: keeps its sign

    const auto& age = globalSpec(ids::kAge);
    CHECK(formatted(age, -1.0e-6f) == "0.0 %");

    const auto& bend = globalSpec(ids::kBendRange);
    CHECK(formatted(bend, -1.0e-6f) == "0 st");

    const auto& unit = globalSpec(ids::kUnitSeed);
    CHECK(formatted(unit, -0.2f) == "0");
}

TEST_CASE("formatValue switches to kHz and seconds where it reads better", "[params][format]")
{
    const ParamSpec frequency{ .id = "test.freq",
                               .name = "Freq",
                               .range = ParamRange::centred(20.0f, 20000.0f, 1000.0f),
                               .defaultPlain = 1000.0f,
                               .unit = ParamUnit::Hertz };

    CHECK(formatted(frequency, 5.5f) == "5.50 Hz");
    CHECK(formatted(frequency, 44.0f) == "44.0 Hz");
    CHECK(formatted(frequency, 440.0f) == "440 Hz");
    CHECK(formatted(frequency, 12400.0f) == "12.40 kHz");

    const ParamSpec time{ .id = "test.time",
                          .name = "Time",
                          .range = ParamRange::linear(0.1f, 5000.0f),
                          .defaultPlain = 100.0f,
                          .unit = ParamUnit::Milliseconds };

    CHECK(formatted(time, 2.5f) == "2.50 ms");
    CHECK(formatted(time, 250.0f) == "250 ms");
    CHECK(formatted(time, 2500.0f) == "2.50 s");
}

TEST_CASE("formatValue respects a tiny buffer and always terminates", "[params][format]")
{
    const auto& master = globalSpec(ids::kMasterGain);

    char small[4]{};
    const auto written = formatValue(master, -6.5f, small, 4);

    CHECK(written <= 3);
    CHECK(small[3] == '\0');

    char single[1]{ 'x' };
    CHECK(formatValue(master, -6.5f, single, 1) == 0);

    CHECK(formatValue(master, 0.0f, nullptr, 0) == 0); // must not dereference null
}

TEST_CASE("parseValue is the inverse of formatValue for typed-in values", "[params][format]")
{
    const auto& master = globalSpec(ids::kMasterGain);
    float value = 999.0f;

    CHECK(parseValue(master, "-6.5", value));
    CHECK(value == Approx(-6.5f));

    CHECK(parseValue(master, "-6.5 dB", value)); // with the suffix, as displayed
    CHECK(value == Approx(-6.5f));

    CHECK(parseValue(master, "  +3  ", value)); // whitespace and sign
    CHECK(value == Approx(3.0f));

    CHECK(parseValue(master, "100", value)); // out of range: clamped, not rejected
    CHECK(value == Approx(12.0f));

    CHECK_FALSE(parseValue(master, "loud", value));
    CHECK_FALSE(parseValue(master, "", value));
    CHECK_FALSE(parseValue(master, nullptr, value));
    CHECK(value == Approx(12.0f)); // a failed parse must not disturb the output
}

TEST_CASE("parseValue understands kHz and seconds", "[params][format]")
{
    const ParamSpec frequency{ .id = "test.freq",
                               .name = "Freq",
                               .range = ParamRange::linear(20.0f, 20000.0f),
                               .defaultPlain = 1000.0f,
                               .unit = ParamUnit::Hertz };

    float value = 0.0f;
    CHECK(parseValue(frequency, "12.4 kHz", value));
    CHECK(value == Approx(12400.0f));

    CHECK(parseValue(frequency, "440 Hz", value));
    CHECK(value == Approx(440.0f));

    const ParamSpec time{ .id = "test.time",
                          .name = "Time",
                          .range = ParamRange::linear(0.1f, 5000.0f),
                          .defaultPlain = 100.0f,
                          .unit = ParamUnit::Milliseconds };

    CHECK(parseValue(time, "1.5 s", value));
    CHECK(value == Approx(1500.0f));

    CHECK(parseValue(time, "250 ms", value));
    CHECK(value == Approx(250.0f));
}

TEST_CASE("parseValue accepts choice and bool names as well as indices", "[params][format]")
{
    const auto& mode = globalSpec(ids::kVoiceMode);
    float value = -1.0f;

    CHECK(parseValue(mode, "Legato", value));
    CHECK(value == Approx(2.0f));

    CHECK(parseValue(mode, "unison", value)); // case-insensitive
    CHECK(value == Approx(3.0f));

    CHECK(parseValue(mode, "1", value)); // index also works
    CHECK(value == Approx(1.0f));

    const auto& extended = globalSpec(ids::kExtendedVoices);
    CHECK(parseValue(extended, "On", value));
    CHECK(value == Approx(1.0f));
    CHECK(parseValue(extended, "off", value));
    CHECK(value == Approx(0.0f));
    CHECK(parseValue(extended, "1", value));
    CHECK(value == Approx(1.0f));
}

// ================================================================================================
// ParameterRegistry
// ================================================================================================

TEST_CASE("ParameterRegistry finalises the global table and finds every id", "[params][registry]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;

    CHECK(registry.isFinalised());
    CHECK(registry.size() == static_cast<int>(globalParams().size()));

    for (const auto& spec : globalParams())
    {
        const auto index = registry.indexOf(spec.id);
        REQUIRE(index >= 0);
        CHECK(registry.spec(index).id == spec.id);
    }

    CHECK(registry.indexOf("global.doesNotExist") == -1);
    CHECK(registry.indexOf("") == -1);
}

TEST_CASE("ParameterRegistry starts at the specified defaults", "[params][registry]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;

    CHECK(registry.plain(registry.indexOf(ids::kMasterGain)) == Approx(0.0f).margin(kMasterGainResolutionDb));
    CHECK(registry.plain(registry.indexOf(ids::kAge)) == Approx(25.0f));
    CHECK(registry.plain(registry.indexOf(ids::kUnitSeed)) == Approx(0.0f));
    CHECK(registry.plain(registry.indexOf(ids::kVoiceMode)) == Approx(0.0f));
    CHECK(registry.plain(registry.indexOf(ids::kExtendedVoices)) == Approx(0.0f));

    // modDivisor default is choice index 5, which must mean 32 samples.
    const auto divisorChoice =
        static_cast<int>(std::lround(registry.plain(registry.indexOf(ids::kModDivisor))));
    CHECK(divisorChoice == 5);
    CHECK(modDivisorForChoice(divisorChoice) == 32);
}

TEST_CASE("ParameterRegistry round-trips plain and normalised values", "[params][registry]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto master = registry.indexOf(ids::kMasterGain);

    registry.setPlain(master, -12.0f);
    CHECK(registry.plain(master) == Approx(-12.0f));

    registry.setNormalised(master, 1.0f);
    CHECK(registry.plain(master) == Approx(12.0f));

    registry.setNormalised(master, -5.0f); // clamped, not wrapped
    CHECK(registry.normalised(master) == Approx(0.0f));

    registry.setPlain(master, 1000.0f);
    CHECK(registry.plain(master) == Approx(12.0f));

    registry.resetToDefaults();
    CHECK(registry.plain(master) == Approx(0.0f).margin(kMasterGainResolutionDb));
}

TEST_CASE("ParameterRegistry value pointers alias the stored atomics", "[params][registry]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto age = registry.indexOf(ids::kAge);

    auto* pointer = registry.valuePointer(age);
    REQUIRE(pointer != nullptr);

    // This is how the host parameter adapter writes values, so the aliasing has to hold.
    pointer->store(1.0f, std::memory_order_relaxed);
    CHECK(registry.plain(age) == Approx(100.0f));

    registry.setPlain(age, 50.0f);
    CHECK(pointer->load(std::memory_order_relaxed) == Approx(0.5f));
}

TEST_CASE("ParameterRegistry rejects malformed spec tables", "[params][registry]")
{
    SECTION("geometric smoothing on a range that reaches zero")
    {
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "a.cutoff",
                       .name = "Cutoff",
                       .range = ParamRange::linear(0.0f, 20000.0f),
                       .smoothing = SmoothMode::SampleGeometric },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        const auto error = registry.finalise();
        CHECK(error.find("a.cutoff") != std::string::npos);
        CHECK(error.find("geometric") != std::string::npos);
    }

    SECTION("duplicate id")
    {
        static constexpr std::array<ParamSpec, 2> kSpecs{
            ParamSpec{ .id = "a.b", .name = "One", .range = ParamRange::linear(0.0f, 1.0f) },
            ParamSpec{ .id = "a.b", .name = "Two", .range = ParamRange::linear(0.0f, 1.0f) },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        const auto error = registry.finalise();
        CHECK(error.find("duplicate") != std::string::npos);
        CHECK(error.find("a.b") != std::string::npos);
    }

    SECTION("empty id")
    {
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "", .name = "Nameless", .range = ParamRange::linear(0.0f, 1.0f) },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        CHECK_FALSE(registry.finalise().empty());
    }

    SECTION("inverted range")
    {
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "a.b", .name = "Backwards", .range = ParamRange{ 1.0f, 0.0f } },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        CHECK_FALSE(registry.finalise().empty());
    }

    SECTION("default outside the range")
    {
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "a.b",
                       .name = "Impossible",
                       .range = ParamRange::linear(0.0f, 1.0f),
                       .defaultPlain = 5.0f },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        const auto error = registry.finalise();
        CHECK(error.find("outside its range") != std::string::npos);
    }

    SECTION("version hint below 1")
    {
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "a.b",
                       .name = "No hint",
                       .range = ParamRange::linear(0.0f, 1.0f),
                       .defaultPlain = 0.0f,
                       .versionHint = 0 },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        CHECK(registry.finalise().find("versionHint") != std::string::npos);
    }

    SECTION("choice without choices")
    {
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "a.b",
                       .name = "Unnamed choices",
                       .range = ParamRange::integral(0, 2),
                       .defaultPlain = 0.0f,
                       .type = ParamType::Choice },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        CHECK_FALSE(registry.finalise().empty());
    }

    SECTION("choice count disagrees with the range")
    {
        static constexpr std::array<std::string_view, 2> kTwoChoices{ "A", "B" };
        static constexpr std::array<ParamSpec, 1> kSpecs{
            ParamSpec{ .id = "a.b",
                       .name = "Mismatched",
                       .range = ParamRange::integral(0, 5), // 6 steps, 2 names
                       .defaultPlain = 0.0f,
                       .type = ParamType::Choice,
                       .choices = std::span<const std::string_view>{ kTwoChoices } },
        };

        ParameterRegistry registry;
        registry.add(kSpecs);
        const auto error = registry.finalise();
        CHECK(error.find("choices") != std::string::npos);
    }
}

TEST_CASE("ParameterRegistry value access does not allocate", "[params][registry][rt-safety]")
{
    if constexpr (!RtGuard::checksEnabled())
    {
        SUCCEED();
        return;
    }

    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto master = registry.indexOf(ids::kMasterGain);
    const auto age = registry.indexOf(ids::kAge);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    float accumulated = 0.0f;
    {
        const RtGuard::Scope scope;

        for (int i = 0; i < 128; ++i)
        {
            registry.setNormalised(master, static_cast<float>(i) / 128.0f);
            accumulated += registry.plain(master) + registry.normalised(age);
        }
    }

    const auto violations = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation(previousAbort);

    CHECK(violations == 0);
    CHECK(std::isfinite(accumulated));
}

// ================================================================================================
// Manifest
// ================================================================================================

TEST_CASE("parameter manifest matches the checked-in snapshot", "[params][manifest]")
{
    // Guards the host automation contract: if this fails, a released parameter's id, type, range,
    // default or step count changed. That is either a mistake, or a deliberate change that needs a
    // migration and a regenerated manifest (scripts/update_param_manifest.sh).
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto generated = registry.toManifestJson();

    const std::string path = std::string{ RELIC_RESOURCE_DIR } + "/param_manifest.json";
    std::ifstream file{ path, std::ios::binary };
    REQUIRE_FALSE(file.fail());

    const std::string stored{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };

    if (generated != stored)
    {
        WARN("generated manifest differs from " << path << "\n--- generated ---\n" << generated);
    }

    CHECK(generated == stored);
}

TEST_CASE("manifest is deterministic and sorted by id", "[params][manifest]")
{
    GlobalRegistry firstFixture;
    GlobalRegistry secondFixture;

    CHECK(firstFixture.registry.toManifestJson() == secondFixture.registry.toManifestJson());

    const auto json = firstFixture.registry.toManifestJson();
    std::vector<std::string> ids;
    std::size_t position = 0;

    while ((position = json.find(R"("id": ")", position)) != std::string::npos)
    {
        position += 7;
        const auto end = json.find('"', position);
        ids.push_back(json.substr(position, end - position));
        position = end;
    }

    CHECK(ids.size() == globalParams().size());
    CHECK(std::is_sorted(ids.begin(), ids.end()));
}

// ================================================================================================
// ValueSmoother
// ================================================================================================

TEST_CASE("ValueSmoother linear ramp lands exactly on target after the ramp length", "[params][smoothing]")
{
    ValueSmoother smoother;
    smoother.snapTo(0.0f);
    smoother.prepare(48000.0, 10.0f, SmoothMode::SampleLinear); // 480 samples

    smoother.setTarget(1.0f);
    CHECK(smoother.isSmoothing());

    for (int i = 0; i < 479; ++i)
        smoother.nextSample();

    CHECK(smoother.current() < 1.0f);

    const auto final = smoother.nextSample();
    CHECK(final == Approx(1.0f));
    CHECK_FALSE(smoother.isSmoothing()); // and it stops, rather than creeping forever

    // Overshoot check: continuing to call must not move past the target.
    for (int i = 0; i < 100; ++i)
        CHECK(smoother.nextSample() == Approx(1.0f));
}

TEST_CASE("ValueSmoother linear ramp is monotonic in both directions", "[params][smoothing]")
{
    ValueSmoother smoother;
    smoother.snapTo(1.0f);
    smoother.prepare(48000.0, 5.0f, SmoothMode::SampleLinear);
    smoother.setTarget(-1.0f);

    auto previous = smoother.current();
    for (int i = 0; i < 240; ++i)
    {
        const auto value = smoother.nextSample();
        CHECK(value <= previous);
        previous = value;
    }

    CHECK(smoother.current() == Approx(-1.0f));
}

TEST_CASE("ValueSmoother one-pole approach settles and reaches target exactly", "[params][smoothing]")
{
    ValueSmoother smoother;
    smoother.snapTo(0.0f);
    smoother.prepare(48000.0, 20.0f, SmoothMode::SampleOnePole);
    smoother.setTarget(1.0f);

    // One time constant: about 63% of the way.
    for (int i = 0; i < 960; ++i)
        smoother.nextSample();

    CHECK(smoother.current() == Approx(0.632f).margin(0.02));

    // It must actually arrive, or isSmoothing() never goes false and state decays into denormals.
    for (int i = 0; i < 48000; ++i)
        smoother.nextSample();

    CHECK(smoother.current() == Approx(1.0f));
    CHECK_FALSE(smoother.isSmoothing());
}

TEST_CASE("ValueSmoother one-pole approach handles a zero target", "[params][smoothing]")
{
    // A geometric ramp cannot go to zero; a one-pole can, which is why gain in dB-to-zero cases uses it.
    ValueSmoother smoother;
    smoother.snapTo(1.0f);
    smoother.prepare(48000.0, 5.0f, SmoothMode::SampleOnePole);
    smoother.setTarget(0.0f);

    for (int i = 0; i < 48000; ++i)
    {
        const auto value = smoother.nextSample();
        REQUIRE(std::isfinite(value));
    }

    CHECK(smoother.current() == Approx(0.0f));
    CHECK_FALSE(smoother.isSmoothing());
}

TEST_CASE("ValueSmoother geometric ramp moves by equal ratios and lands exactly", "[params][smoothing]")
{
    // 100 Hz to 6400 Hz is six octaves over 600 samples: one octave every 100 samples.
    ValueSmoother smoother;
    smoother.snapTo(100.0f);
    smoother.prepare(48000.0, 12.5f, SmoothMode::SampleGeometric); // 600 samples
    smoother.setTarget(6400.0f);

    double worstOctaves = 0.0;
    for (int i = 1; i <= 600; ++i)
    {
        const auto value = smoother.nextSample();
        const auto expectedOctaves = static_cast<double>(i) / 100.0;
        worstOctaves = std::max(worstOctaves, std::fabs(std::log2(value / 100.0) - expectedOctaves));
    }

    WARN("geometric ramp, worst deviation from a straight line in octaves: " << worstOctaves);
    CHECK(worstOctaves < 1.0e-4);
    CHECK(smoother.current() == 6400.0f); // exactly, not approximately
    CHECK_FALSE(smoother.isSmoothing());

    SECTION("down takes the same time as up, octave for octave")
    {
        smoother.setTarget(100.0f);
        for (int i = 0; i < 300; ++i)
            (void)smoother.nextSample();
        CHECK(smoother.current() == Approx(800.0f).epsilon(1.0e-4)); // three octaves down
    }
}

TEST_CASE("ValueSmoother one-pole is wrong for frequency, which is why geometric exists",
          "[params][smoothing]")
{
    // Documenting the measured difference rather than asserting a preference: a one-pole on hertz
    // covers most octaves of an upward sweep in its first time constant, and few of a downward one.
    const auto octavesAfterOneTau = [](float from, float to)
    {
        ValueSmoother smoother;
        smoother.snapTo(from);
        smoother.prepare(48000.0, 10.0f, SmoothMode::SampleOnePole); // tau 480 samples
        smoother.setTarget(to);
        for (int i = 0; i < 480; ++i)
            (void)smoother.nextSample();
        return std::fabs(std::log2(smoother.current() / from));
    };

    const auto up = octavesAfterOneTau(100.0f, 10000.0f);
    const auto down = octavesAfterOneTau(10000.0f, 100.0f);
    WARN("one-pole over 6.64 octaves, after one time constant: up " << up << ", down " << down);
    CHECK(up > 5.5f);
    CHECK(down < 1.5f);
}

TEST_CASE("ValueSmoother geometric ramp retargets mid-ramp without a step", "[params][smoothing]")
{
    ValueSmoother smoother;
    smoother.snapTo(200.0f);
    smoother.prepare(48000.0, 10.0f, SmoothMode::SampleGeometric); // 480 samples
    smoother.setTarget(3200.0f);

    for (int i = 0; i < 240; ++i)
        (void)smoother.nextSample();
    const auto midway = smoother.current();
    CHECK(midway == Approx(800.0f).epsilon(1.0e-4)); // two of four octaves

    smoother.setTarget(100.0f);
    const auto next = smoother.nextSample();
    CHECK(next < midway);
    CHECK(next > midway * 0.98f); // a small step down, not a jump

    for (int i = 0; i < 479; ++i)
        (void)smoother.nextSample();
    CHECK(smoother.current() == 100.0f);
}

TEST_CASE("ValueSmoother geometric ramp falls back to linear across zero", "[params][smoothing]")
{
    // The registry refuses geometric smoothing on a range that reaches zero, so this is a safety
    // net, not a feature: the value must still arrive, finite, in the configured time.
    ValueSmoother smoother;
    smoother.snapTo(-1.0f);
    smoother.prepare(48000.0, 10.0f, SmoothMode::SampleGeometric);
    smoother.setTarget(1.0f);

    for (int i = 0; i < 480; ++i)
        REQUIRE(std::isfinite(smoother.nextSample()));
    CHECK(smoother.current() == 1.0f);
    CHECK_FALSE(smoother.isSmoothing());
}

TEST_CASE("ValueSmoother times do not depend on the sample rate", "[params][smoothing]")
{
    for (const auto rate : { 44100.0, 96000.0, 192000.0 })
    {
        const auto samplesIn10Ms = static_cast<int>(std::lround(0.010 * rate));

        for (const auto mode : { SmoothMode::SampleLinear, SmoothMode::SampleGeometric })
        {
            ValueSmoother smoother;
            smoother.snapTo(1.0f);
            smoother.prepare(rate, 10.0f, mode);
            smoother.setTarget(4.0f);
            for (int i = 0; i < samplesIn10Ms - 1; ++i)
                (void)smoother.nextSample();
            CHECK(smoother.isSmoothing());
            (void)smoother.nextSample();
            CHECK(smoother.current() == 4.0f);
        }

        ValueSmoother onePole;
        onePole.snapTo(0.0f);
        onePole.prepare(rate, 10.0f, SmoothMode::SampleOnePole);
        onePole.setTarget(1.0f);
        for (int i = 0; i < samplesIn10Ms; ++i)
            (void)onePole.nextSample();
        CHECK(onePole.current() == Approx(1.0 - std::exp(-1.0)).margin(1.0e-3));
    }
}

TEST_CASE("ValueSmoother skip() agrees with stepping sample by sample", "[params][smoothing]")
{
    for (const auto mode :
         { SmoothMode::SampleLinear, SmoothMode::SampleOnePole, SmoothMode::SampleGeometric })
    {
        ValueSmoother stepped;
        stepped.snapTo(0.5f);
        stepped.prepare(48000.0, 10.0f, mode);
        stepped.setTarget(2.0f);

        ValueSmoother skipped;
        skipped.snapTo(0.5f);
        skipped.prepare(48000.0, 10.0f, mode);
        skipped.setTarget(2.0f);

        for (int i = 0; i < 100; ++i)
            stepped.nextSample();

        skipped.skip(100);

        CHECK(skipped.current() == Approx(stepped.current()).margin(1.0e-4));
    }
}

TEST_CASE("ValueSmoother block and none modes jump", "[params][smoothing]")
{
    for (const auto mode : { SmoothMode::Block, SmoothMode::None })
    {
        ValueSmoother smoother;
        smoother.prepare(48000.0, 50.0f, mode);
        smoother.snapTo(0.0f);
        smoother.setTarget(1.0f);

        CHECK(smoother.current() == Approx(1.0f));
        CHECK_FALSE(smoother.isSmoothing());
    }
}

TEST_CASE("ValueSmoother with a zero time constant jumps immediately", "[params][smoothing]")
{
    for (const auto mode :
         { SmoothMode::SampleLinear, SmoothMode::SampleOnePole, SmoothMode::SampleGeometric })
    {
        ValueSmoother smoother;
        smoother.snapTo(0.5f);
        smoother.prepare(48000.0, 0.0f, mode);
        smoother.setTarget(1.0f);

        CHECK(smoother.nextSample() == Approx(1.0f));
        CHECK_FALSE(smoother.isSmoothing());
    }
}

// ================================================================================================
// ParamFrame
// ================================================================================================

TEST_CASE("ParamFrame tracks only the parameters it was given", "[params][frame]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto master = registry.indexOf(ids::kMasterGain);
    const auto age = registry.indexOf(ids::kAge);
    const auto unitSeed = registry.indexOf(ids::kUnitSeed);

    const std::array<int, 2> tracked{ master, age };

    ParamFrame frame;
    frame.prepare(registry, tracked, 48000.0);

    CHECK(frame.numSlots() == 2);
    CHECK(frame.slotFor(master) >= 0);
    CHECK(frame.slotFor(age) >= 0);
    CHECK(frame.slotFor(unitSeed) == -1); // not in the frame
    CHECK(frame.slotFor(-1) == -1);
    CHECK(frame.slotFor(99999) == -1);

    CHECK(frame.registryIndexFor(frame.slotFor(master)) == master);
}

TEST_CASE("ParamFrame starts snapped to current values, not to zero", "[params][frame]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto age = registry.indexOf(ids::kAge);
    registry.setPlain(age, 80.0f);

    const std::array<int, 1> tracked{ age };
    ParamFrame frame;
    frame.prepare(registry, tracked, 48000.0);

    // If it started at zero, the first block after a preset load would audibly sweep.
    CHECK(frame.base(frame.slotFor(age)) == Approx(80.0f));
    CHECK_FALSE(frame.isSmoothing());
}

TEST_CASE("ParamFrame snapshotTargets picks up host changes and smooths them", "[params][frame]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto master = registry.indexOf(ids::kMasterGain);

    const std::array<int, 1> tracked{ master };
    ParamFrame frame;
    frame.prepare(registry, tracked, 48000.0);
    const auto slot = frame.slotFor(master);

    CHECK(frame.base(slot) == Approx(0.0f).margin(kMasterGainResolutionDb));

    registry.setPlain(master, -24.0f);
    frame.snapshotTargets(registry);

    // Master is SampleOnePole, so it must approach rather than jump.
    CHECK(frame.isSmoothing());
    CHECK(frame.base(slot) > -24.0f);

    for (int i = 0; i < 48000; ++i)
        frame.nextSample(slot);

    CHECK(frame.base(slot) == Approx(-24.0f));
    CHECK_FALSE(frame.isSmoothing());
}

TEST_CASE("ParamFrame snapAll bypasses smoothing for a preset load", "[params][frame]")
{
    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    const auto master = registry.indexOf(ids::kMasterGain);

    const std::array<int, 1> tracked{ master };
    ParamFrame frame;
    frame.prepare(registry, tracked, 48000.0);

    registry.setPlain(master, -40.0f);
    frame.snapAll(registry);

    CHECK(frame.base(frame.slotFor(master)) == Approx(-40.0f));
    CHECK_FALSE(frame.isSmoothing());
}

TEST_CASE("ParamFrame per-block work does not allocate", "[params][frame][rt-safety]")
{
    if constexpr (!RtGuard::checksEnabled())
    {
        SUCCEED();
        return;
    }

    GlobalRegistry fixture;
    auto& registry = fixture.registry;
    std::vector<int> all;
    all.reserve(static_cast<std::size_t>(registry.size()));
    for (int i = 0; i < registry.size(); ++i)
        all.push_back(i);

    ParamFrame frame;
    frame.prepare(registry, all, 48000.0);

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    float accumulated = 0.0f;
    {
        const RtGuard::Scope scope;

        for (int block = 0; block < 16; ++block)
        {
            frame.snapshotTargets(registry);

            for (int slot = 0; slot < frame.numSlots(); ++slot)
                for (int sample = 0; sample < 128; ++sample)
                    accumulated += frame.nextSample(slot);
        }
    }

    const auto violations = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation(previousAbort);

    CHECK(violations == 0);
    CHECK(std::isfinite(accumulated));
}

// ================================================================================================
// Migrations
// ================================================================================================

TEST_CASE("StateValues stores, finds, renames and removes", "[params][migration]")
{
    StateValues values;
    values.set("global.master", -6.0);
    values.set("global.age", 25.0);

    CHECK(values.size() == 2);
    CHECK(values.get("global.master") == std::optional{ -6.0 });
    CHECK_FALSE(values.get("nope").has_value());
    CHECK(values.contains("global.age"));

    values.set("global.master", -12.0); // set replaces rather than duplicating
    CHECK(values.size() == 2);
    CHECK(values.get("global.master") == std::optional{ -12.0 });

    CHECK(values.rename("global.master", "global.output"));
    CHECK_FALSE(values.contains("global.master"));
    CHECK(values.get("global.output") == std::optional{ -12.0 });
    CHECK_FALSE(values.rename("not.there", "whatever"));

    CHECK(values.transform("global.age", [](double v) { return v * 2.0; }));
    CHECK(values.get("global.age") == std::optional{ 50.0 });
    CHECK_FALSE(values.transform("not.there", [](double v) { return v; }));

    CHECK(values.remove("global.age"));
    CHECK_FALSE(values.remove("global.age"));
    CHECK(values.size() == 1);
}

TEST_CASE("StateValues rename onto an existing id keeps the stored value", "[params][migration]")
{
    StateValues values;
    values.set("old.id", 1.0);
    values.set("new.id", 2.0);

    CHECK(values.rename("old.id", "new.id"));
    CHECK(values.size() == 1);
    CHECK(values.get("new.id") == std::optional{ 1.0 }); // the user's stored value wins
}

TEST_CASE("StateValues preserves insertion order", "[params][migration]")
{
    StateValues values;
    values.set("c", 3.0);
    values.set("a", 1.0);
    values.set("b", 2.0);

    const auto all = values.all();
    REQUIRE(all.size() == 3);
    CHECK(all[0].id == "c");
    CHECK(all[1].id == "a");
    CHECK(all[2].id == "b");
}

TEST_CASE("migrate is a no-op at the current schema version", "[params][migration]")
{
    StateValues values;
    values.set("global.master", -6.0);

    const auto result = migrate(values, kStateSchemaVersion);

    CHECK(result.ok());
    CHECK(result.outcome == MigrationOutcome::upToDate);
    CHECK(result.stepsApplied == 0);
    CHECK(values.get("global.master") == std::optional{ -6.0 });
}

TEST_CASE("migrate refuses state from a newer schema rather than loading it partially", "[params][migration]")
{
    StateValues values;
    values.set("global.master", -6.0);

    const auto result = migrate(values, kStateSchemaVersion + 1);

    CHECK_FALSE(result.ok());
    CHECK(result.outcome == MigrationOutcome::futureVersion);
    CHECK_FALSE(result.message.empty());
    CHECK(values.get("global.master") == std::optional{ -6.0 }); // untouched
}

TEST_CASE("migrate reports a gap in the chain instead of guessing", "[params][migration]")
{
    // Version 0 predates the first released schema, so no step exists for it. The point of the
    // test is that a missing step is an explicit, reported failure.
    StateValues values;
    values.set("global.master", -6.0);

    const auto result = migrate(values, 0, kStateSchemaVersion);

    if constexpr (kStateSchemaVersion > 0)
    {
        CHECK_FALSE(result.ok());
        CHECK(result.outcome == MigrationOutcome::missingStep);
        CHECK(result.message.find("no migration registered") != std::string::npos);
    }
}

TEST_CASE("migration table is contiguous and ordered", "[params][migration]")
{
    // Whenever a step is added this is what catches an off-by-one in its fromVersion.
    const auto table = migrationTable();

    for (std::size_t i = 0; i + 1 < table.size(); ++i)
        CHECK(table[i + 1].fromVersion == table[i].fromVersion + 1);

    if (!table.empty())
    {
        CHECK(table.front().fromVersion >= 1);
        CHECK(table.back().fromVersion == kStateSchemaVersion - 1);
    }

    for (const auto& step : table)
    {
        CHECK(step.apply != nullptr);
        CHECK_FALSE(step.description.empty());
    }
}
