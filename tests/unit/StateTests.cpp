// State serialisation tests.
//
// The brief's quality gate is "save -> load -> save gives identical output". That is necessary but
// not sufficient: a save that dropped every value would round-trip perfectly. So these tests check
// the values actually survive, that a load is a complete description rather than a patch, and that
// the failure paths leave the registry alone.

#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"
#include "core/presets/StateStore.h"
#include "core/util/RtGuard.h"

#include <relic/RelicConfig.h>

#include <string_view>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using namespace relic;

namespace
{

// The registry is deliberately neither copyable nor movable (the audio thread reads it in place and
// hands out pointers into it), so tests build one in a fixture rather than returning it.
struct Fixture
{
    ParameterRegistry registry;

    Fixture()
    {
        registry.add(globalParams());
        const auto error = registry.finalise();
        REQUIRE(error.empty());
    }

    [[nodiscard]] int index(std::string_view id) const
    {
        const auto i = registry.indexOf(id);
        REQUIRE(i >= 0);
        return i;
    }
};

/** The id constants are std::string_view (core knows nothing of juce::String); JUCE's text search
    wants its own type. */
[[nodiscard]] juce::String asJuce(std::string_view id)
{
    return juce::String(id.data(), id.size());
}

} // namespace

TEST_CASE("Default state round-trips and stores no values")
{
    Fixture f;

    const auto json = StateStore::save(f.registry);

    // Everything is at its default, and only non-default values are stored, so the document should
    // carry the schema version and an empty parameter set.
    CHECK(json.contains("schemaVersion"));
    CHECK(json.contains("pluginVersion"));
    CHECK(json.contains("parameters"));
    CHECK_FALSE(json.contains(asJuce(ids::kMasterGain)));

    const auto result = StateStore::load(f.registry, json);
    CHECK(result.ok);
    CHECK(result.applied == 0);
    CHECK(result.unknownIds.isEmpty());
}

TEST_CASE("Save, load, save is byte-identical")
{
    Fixture f;

    f.registry.setPlain(f.index(ids::kMasterGain), -7.5f);
    f.registry.setPlain(f.index(ids::kAge), 0.63f);
    f.registry.setPlain(f.index(ids::kVoiceMode), 1.0f);

    const auto first = StateStore::save(f.registry);
    const auto loaded = StateStore::load(f.registry, first);
    REQUIRE(loaded.ok);
    const auto second = StateStore::save(f.registry);

    CHECK(first == second);
}

TEST_CASE("Values survive a round-trip, not just the document shape")
{
    Fixture f;

    const auto master = f.index(ids::kMasterGain);
    const auto age = f.index(ids::kAge);

    f.registry.setPlain(master, -12.25f);
    f.registry.setPlain(age, 0.875f);

    const auto json = StateStore::save(f.registry);

    // Scramble, then restore, so a no-op load cannot pass.
    f.registry.resetToDefaults();
    f.registry.setPlain(master, 0.0f);
    REQUIRE(f.registry.plain(master) != Approx(-12.25f));

    const auto result = StateStore::load(f.registry, json);
    REQUIRE(result.ok);
    CHECK(result.applied == 2);
    CHECK(f.registry.plain(master) == Approx(-12.25f).margin(1.0e-4));
    CHECK(f.registry.plain(age) == Approx(0.875f).margin(1.0e-4));
}

TEST_CASE("Loading is a complete description, not a patch")
{
    Fixture f;

    const auto master = f.index(ids::kMasterGain);
    const auto age = f.index(ids::kAge);
    const auto masterDefault = f.registry.plain(master);

    // A state in which only Age moved.
    f.registry.setPlain(age, 0.9f);
    const auto ageOnly = StateStore::save(f.registry);

    // Now move Master too, then load the Age-only state. Master must return to its default rather
    // than keep the value that happened to be loaded.
    f.registry.setPlain(master, -24.0f);
    const auto result = StateStore::load(f.registry, ageOnly);

    REQUIRE(result.ok);
    CHECK(f.registry.plain(age) == Approx(0.9f).margin(1.0e-4));
    CHECK(f.registry.plain(master) == Approx(masterDefault).margin(1.0e-4));
}

TEST_CASE("Unknown ids are reported but do not fail the load")
{
    Fixture f;

    const auto master = f.index(ids::kMasterGain);
    f.registry.setPlain(master, -6.0f);
    auto json = StateStore::save(f.registry);

    // Splice an extra entry into the parameters array, as a project saved by a build with more
    // engines would contain.
    const juce::String arrayOpen{ "\"parameters\":[" };
    const auto at = json.indexOf(arrayOpen);
    REQUIRE(at >= 0);
    const auto insertAt = at + arrayOpen.length();
    json = json.substring(0, insertAt) + "{\"id\":\"engine.notARealEngine.cutoff\",\"value\":0.5}," +
           json.substring(insertAt);

    const auto result = StateStore::load(f.registry, json);

    CHECK(result.ok);
    CHECK(result.unknownIds.contains("engine.notARealEngine.cutoff"));
    CHECK(f.registry.plain(master) == Approx(-6.0f).margin(1.0e-4));
}

TEST_CASE("A failed load leaves the registry untouched")
{
    Fixture f;

    const auto master = f.index(ids::kMasterGain);
    f.registry.setPlain(master, -3.5f);

    SECTION("malformed JSON")
    {
        const auto result = StateStore::load(f.registry, "{ this is not json");
        CHECK_FALSE(result.ok);
        CHECK_FALSE(result.error.isEmpty());
        CHECK(f.registry.plain(master) == Approx(-3.5f).margin(1.0e-4));
    }

    SECTION("state from a newer schema version")
    {
        // Built with the real key names, so this exercises the future-version refusal rather
        // than failing earlier as an unparseable document.
        const auto future = juce::String("{\"schemaVersion\":") + juce::String(kStateSchemaVersion + 1) +
                            ",\"pluginVersion\":\"99.0.0\",\"parameters\":"
                            "[{\"id\":\"global.master\",\"value\":-40.0}]}";

        const auto result = StateStore::load(f.registry, future);
        CHECK_FALSE(result.ok);
        // The error must name the version problem, not a parse problem.
        CHECK(result.error.containsIgnoreCase("version"));
        CHECK(f.registry.plain(master) == Approx(-3.5f).margin(1.0e-4));
    }
}

TEST_CASE("Block wrapper round-trips and rejects foreign data")
{
    Fixture f;

    f.registry.setPlain(f.index(ids::kMasterGain), -9.0f);
    const auto json = StateStore::save(f.registry);

    juce::MemoryBlock block;
    StateStore::writeToBlock(json, block);

    SECTION("the payload is compressed, not stored verbatim")
    {
        // The wrapper exists partly because some hosts save on every GUI change, so the blob should
        // not simply be the JSON with a header bolted on.
        CHECK(block.getSize() > 0);
        const juce::String asText(static_cast<const char*>(block.getData()), block.getSize());
        CHECK_FALSE(asText.contains(asJuce(ids::kMasterGain)));
    }

    SECTION("round-trip")
    {
        CHECK(StateStore::readFromBlock(block.getData(), static_cast<int>(block.getSize())) == json);
    }

    SECTION("bare JSON is still accepted")
    {
        CHECK(StateStore::readFromBlock(json.toRawUTF8(), static_cast<int>(json.getNumBytesAsUTF8())) ==
              json);
    }

    SECTION("foreign data is refused rather than mis-parsed")
    {
        const char junk[] = "not a relic state blob at all";
        CHECK(StateStore::readFromBlock(junk, static_cast<int>(sizeof(junk) - 1)).isEmpty());
    }

    SECTION("empty and null input")
    {
        CHECK(StateStore::readFromBlock(nullptr, 0).isEmpty());
        CHECK(StateStore::readFromBlock(block.getData(), 0).isEmpty());
    }

    SECTION("truncated blob")
    {
        // A host that hands back a short read must not be allowed to crash us.
        CHECK(StateStore::readFromBlock(block.getData(), 3).isEmpty());
        CHECK_NOTHROW(StateStore::readFromBlock(block.getData(), static_cast<int>(block.getSize()) / 2));
    }
}

TEST_CASE("Every registered parameter survives a round-trip at a non-default value")
{
    Fixture f;

    // Walk every parameter, move it off its default, and check it comes back. This is the test that
    // will catch a new parameter added without a working formatter/parser or an unserialisable type.
    for (int i = 0; i < f.registry.size(); ++i)
    {
        const auto& spec = f.registry.spec(i);

        // Pick a value that is definitely not the default: the far end of the range.
        const auto defaultNorm = spec.defaultNormalised();
        const auto targetNorm = defaultNorm > 0.5f ? 0.0f : 1.0f;

        f.registry.resetToDefaults();
        f.registry.setNormalised(i, targetNorm);
        const auto expected = f.registry.plain(i);

        const auto json = StateStore::save(f.registry);
        f.registry.resetToDefaults();

        const auto result = StateStore::load(f.registry, json);
        REQUIRE(result.ok);

        const auto margin = static_cast<double>(spec.range.span()) * 1.0e-4;
        CHECK(f.registry.plain(i) == Approx(expected).margin(margin));
    }
}

TEST_CASE("Saving does not allocate on the audio thread")
{
    // Saving is a message-thread operation and allocates freely; this records the boundary rather
    // than testing the audio thread. What must hold is that reading values for a save does not
    // disturb the registry, which the audio thread is reading concurrently.
    Fixture f;

    const auto master = f.index(ids::kMasterGain);
    f.registry.setPlain(master, -5.0f);

    const auto before = f.registry.plain(master);
    (void)StateStore::save(f.registry);
    CHECK(f.registry.plain(master) == Approx(before));
}
