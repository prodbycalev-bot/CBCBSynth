// Preset files and the preset library (Phase 7).
//
// A preset file is the state serializer's JSON with a `preset` metadata section ahead of the
// parameters (ADR-011, ARCHITECTURE.md §9). These check that the section round-trips byte for
// byte, that a state without it is unchanged, and that the library lists, filters, saves, deletes
// and stars presets without ever writing to a factory preset.

#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"
#include "core/presets/PresetLibrary.h"
#include "core/presets/StateStore.h"

#include <relic/RelicConfig.h>

#include <catch2/catch_test_macros.hpp>

#include <string_view>

using namespace relic;

namespace
{

struct Fixture
{
    ParameterRegistry registry;

    Fixture()
    {
        registry.add(globalParams());
        const auto error = registry.finalise();
        REQUIRE(error.empty());
    }
};

/** A temporary folder, removed when the test ends. */
struct TempFolder
{
    // A unique name: ctest runs test cases as parallel processes, and a "first free name" can be
    // picked by two of them at once, one then deleting the other's folder.
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("relic_preset_test_" + juce::Uuid().toString());

    TempFolder() { REQUIRE(root.createDirectory().wasOk()); }

    ~TempFolder() { (void)root.deleteRecursively(); }

    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
    TempFolder(TempFolder&&) = delete;
    TempFolder& operator=(TempFolder&&) = delete;
};

PresetMetadata sampleMetadata(const juce::String& name, const juce::String& category)
{
    PresetMetadata m;
    m.name = name;
    m.author = "Relic";
    m.engine = "dream80";
    m.category = category;
    m.character = { "warm", "wide" };
    m.genre = { "ambient" };
    m.description = "A test preset with \"quotes\" and a\nnew line.";
    return m;
}

juce::String presetDocument(Fixture& f, const PresetMetadata& m)
{
    StateSaveOptions options;
    options.pretty = true;
    options.metadata = &m;
    return StateStore::save(f.registry, options);
}

} // namespace

TEST_CASE("A preset's metadata round-trips byte for byte", "[state][preset]")
{
    Fixture f;
    const auto m = sampleMetadata("Glass Pad", "Pad");
    const auto first = presetDocument(f, m);

    CHECK(first.contains("\"preset\": {"));

    const auto loaded = StateStore::load(f.registry, first);
    REQUIRE(loaded.ok);
    CHECK(loaded.metadata == m);
    CHECK(StateStore::readMetadata(first) == m);

    CHECK(presetDocument(f, loaded.metadata) == first);
}

TEST_CASE("A state without metadata writes no preset section", "[state][preset]")
{
    Fixture f;
    const PresetMetadata none;

    StateSaveOptions withEmpty;
    withEmpty.metadata = &none;

    const auto plain = StateStore::save(f.registry);
    CHECK_FALSE(plain.contains("\"preset\""));
    CHECK(StateStore::save(f.registry, withEmpty) == plain);
    CHECK(StateStore::load(f.registry, plain).metadata.empty());
}

TEST_CASE("readMetadata and readPluginVersion tolerate anything", "[state][preset]")
{
    CHECK(StateStore::readMetadata("").empty());
    CHECK(StateStore::readMetadata("not json").empty());
    CHECK(StateStore::readMetadata("[1, 2]").empty());
    CHECK(StateStore::readMetadata("{\"preset\": 3}").empty());
    CHECK(StateStore::readPluginVersion("{}").isEmpty());

    Fixture f;
    CHECK(StateStore::readPluginVersion(StateStore::save(f.registry)) == juce::String{ kVersionString });
}

TEST_CASE("The library lists factory presets in browser order and skips non-presets", "[preset][library]")
{
    Fixture f;
    PresetLibrary library;
    library.setFactory({ { "b.json", presetDocument(f, sampleMetadata("Zeta", "Bass")) },
                         { "a.json", presetDocument(f, sampleMetadata("alpha", "Pad")) },
                         { "c.json", presetDocument(f, sampleMetadata("Beta", "bass")) },
                         { "state.json", StateStore::save(f.registry) },
                         { "junk.json", "{" } });

    REQUIRE(library.entries().size() == 3);
    CHECK(library.entries()[0].metadata.name == "Beta"); // bass < Pad, case ignored; Beta < Zeta
    CHECK(library.entries()[1].metadata.name == "Zeta");
    CHECK(library.entries()[2].metadata.name == "alpha");
    CHECK(library.entries()[0].factory);
    CHECK(library.entries()[0].key == "factory:c.json");
    CHECK(library.skippedFiles().size() == 2);
    CHECK(library.document(library.indexOf("factory:a.json")).contains("\"alpha\""));
    CHECK(library.indexOf("factory:missing.json") == -1);
    CHECK(library.document(-1).isEmpty());
}

TEST_CASE("The library filters by words, tag, favourites, source and engine", "[preset][library]")
{
    Fixture f;
    TempFolder temp;
    PresetLibrary library;

    auto other = sampleMetadata("Brass Stab", "Brass");
    other.engine = "matrixVc";
    other.character = { "bright" };
    other.genre = {};
    other.description = "Short.";
    auto any = sampleMetadata("Init", "Init");
    any.engine = {};
    any.character = {};
    any.genre = {};
    any.description = "Where every patch starts.";

    library.setFactory({ { "pad.json", presetDocument(f, sampleMetadata("Glass Pad", "Pad")) },
                         { "brass.json", presetDocument(f, other) },
                         { "init.json", presetDocument(f, any) } });
    library.setUserFolder(temp.root);

    juce::String key;
    REQUIRE(library.saveUser("My Lead", presetDocument(f, sampleMetadata("My Lead", "Lead")), false, key)
                .wasOk());

    const auto names = [&library](const std::vector<int>& indices)
    {
        juce::StringArray out;
        for (const auto i : indices)
            out.add(library.entries()[static_cast<std::size_t>(i)].metadata.name);
        return out;
    };

    PresetFilter all;
    CHECK(library.filter(all).size() == 4);

    PresetFilter words;
    words.text = "glass  WARM";
    CHECK(names(library.filter(words)) == juce::StringArray{ "Glass Pad" });

    PresetFilter description;
    description.text = "quotes";
    CHECK(library.filter(description).size() == 2); // both sample presets carry that description

    PresetFilter tag;
    tag.tag = "bright";
    CHECK(names(library.filter(tag)) == juce::StringArray{ "Brass Stab" });

    PresetFilter engine;
    engine.engine = "dream80";
    // Factory first, by category (Init before Pad), then the user's; Init has no engine, so it
    // matches any.
    CHECK(names(library.filter(engine)) == juce::StringArray{ "Init", "Glass Pad", "My Lead" });

    PresetFilter user;
    user.source = PresetFilter::Source::user;
    CHECK(names(library.filter(user)) == juce::StringArray{ "My Lead" });

    PresetFilter factory;
    factory.source = PresetFilter::Source::factory;
    CHECK(library.filter(factory).size() == 3);

    PresetFilter favourites;
    favourites.favouritesOnly = true;
    CHECK(library.filter(favourites).empty());
    REQUIRE(library.setFavourite("factory:pad.json", true).wasOk());
    CHECK(names(library.filter(favourites)) == juce::StringArray{ "Glass Pad" });

    CHECK(library.allTags() ==
          juce::StringArray{ "ambient", "Brass", "bright", "Init", "Lead", "Pad", "warm", "wide" });
}

TEST_CASE("User presets save, refuse to overwrite unless asked, and delete", "[preset][library]")
{
    Fixture f;
    TempFolder temp;
    PresetLibrary library;
    library.setFactory({ { "pad.json", presetDocument(f, sampleMetadata("Glass Pad", "Pad")) } });
    library.setUserFolder(temp.root.getChildFile("not yet made"));

    const auto document = presetDocument(f, sampleMetadata("Night Drive", "Lead"));
    juce::String key;
    REQUIRE(library.saveUser("Night Drive", document, false, key).wasOk());
    CHECK(key == "user:Night Drive.json");
    CHECK(library.userFolder().getChildFile("Night Drive.json").loadFileAsString() == document);

    const auto index = library.indexOf(key);
    REQUIRE(index >= 0);
    CHECK_FALSE(library.entries()[static_cast<std::size_t>(index)].factory);
    CHECK(library.document(index) == document);

    juce::String again;
    CHECK(library.saveUser("Night Drive", document, false, again).failed());
    CHECK(library.saveUser("Night Drive", document, true, again).wasOk());
    CHECK(library.saveUser("   ", document, true, again).failed());

    CHECK(library.removeUser("factory:pad.json").failed());
    CHECK(library.indexOf("factory:pad.json") >= 0);

    REQUIRE(library.setFavourite(key, true).wasOk());
    REQUIRE(library.removeUser(key).wasOk());
    CHECK(library.indexOf(key) == -1);
    CHECK_FALSE(library.isFavourite(key));
    CHECK_FALSE(library.userFolder().getChildFile("Night Drive.json").exists());
    CHECK(library.removeUser(key).failed());
}

TEST_CASE("The user folder is scanned with its subfolders, and bad files are skipped", "[preset][library]")
{
    Fixture f;
    TempFolder temp;

    const auto sub = temp.root.getChildFile("Basses");
    REQUIRE(sub.createDirectory().wasOk());
    REQUIRE(sub.getChildFile("Deep.json").replaceWithText(presetDocument(f, sampleMetadata("Deep", "Bass"))));
    REQUIRE(temp.root.getChildFile("broken.json").replaceWithText("{ nope"));
    REQUIRE(temp.root.getChildFile("notes.txt").replaceWithText("not a preset"));

    PresetLibrary library;
    library.setUserFolder(temp.root);

    REQUIRE(library.entries().size() == 1);
    CHECK(library.entries()[0].key == "user:Basses/Deep.json");
    CHECK(library.skippedFiles() == juce::StringArray{ "broken.json" });
}

TEST_CASE("Favourites persist in their own file and never touch a preset", "[preset][library]")
{
    Fixture f;
    TempFolder temp;
    const auto factoryDocument = presetDocument(f, sampleMetadata("Glass Pad", "Pad"));

    {
        PresetLibrary library;
        library.setFactory({ { "pad.json", factoryDocument } });
        library.setUserFolder(temp.root);
        REQUIRE(library.setFavourite("factory:pad.json", true).wasOk());
        REQUIRE(library.setFavourite("factory:pad.json", true).wasOk()); // twice is once
    }

    PresetLibrary reopened;
    reopened.setFactory({ { "pad.json", factoryDocument } });
    reopened.setUserFolder(temp.root);

    CHECK(reopened.isFavourite("factory:pad.json"));
    CHECK(reopened.document(0) == factoryDocument);
    CHECK(reopened.entries().size() == 1); // the favourites file is not listed as a preset

    REQUIRE(reopened.setFavourite("factory:pad.json", false).wasOk());
    reopened.rescan();
    CHECK_FALSE(reopened.isFavourite("factory:pad.json"));
}

TEST_CASE("Preset names become safe file names", "[preset][library]")
{
    CHECK(PresetLibrary::fileNameFor("Glass Pad") == "Glass Pad.json");
    CHECK(PresetLibrary::fileNameFor("  a/b:c*d?  ") == "a-b-c-d-.json");
    CHECK(PresetLibrary::fileNameFor("Ending. ") == "Ending.json");
    CHECK(PresetLibrary::fileNameFor("...") == "Preset.json");
    CHECK(PresetLibrary::fileNameFor(".hidden") == "Preset.hidden.json");
    CHECK(PresetLibrary::fileNameFor(juce::String::repeatedString("x", 200)).length() == 80 + 5);
}
