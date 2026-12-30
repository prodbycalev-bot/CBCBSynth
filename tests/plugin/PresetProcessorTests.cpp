// Presets through the real processor: the embedded factory bank, saving and loading user presets,
// Init, and the preset's name surviving a host save.
//
// The brief (§9) asks for every factory preset to load and render non-silent audio in a test, and
// for a state round-trip that gives identical output for every preset.

#include "plugin/RelicProcessor.h"

#include "core/presets/StateStore.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>

using relic::PresetMetadata;
using relic::RelicProcessor;

namespace
{

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;

/** A processor whose user presets go to a fresh temporary folder, never the machine's own. */
struct Host
{
    Host()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("relic_presets_" + juce::Uuid().toString())) // unique per process
    {
        processor = std::make_unique<RelicProcessor>();
        processor->setUserPresetFolder(folder);
        processor->setPlayConfigDetails(0, 2, kRate, kBlock);
        processor->prepareToPlay(kRate, kBlock);
    }

    ~Host()
    {
        processor->releaseResources();
        folder.deleteRecursively();
    }

    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    Host(Host&&) = delete;
    Host& operator=(Host&&) = delete;

    struct Result
    {
        float rms = 0.0f;
        bool finite = true;
    };

    /** Holds a three-note chord for @p blocks blocks. */
    // NOLINTNEXTLINE(readability-make-member-function-const): drives the processor it owns
    Result chord(int blocks)
    {
        Result r;
        double sum = 0.0;
        long count = 0;

        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buffer(2, kBlock);
            buffer.clear();
            juce::MidiBuffer midi;
            if (b == 0)
                for (const auto note : { 48, 55, 64 })
                    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);

            processor->processBlock(buffer, midi);

            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < kBlock; ++i)
                {
                    const auto s = buffer.getSample(c, i);
                    r.finite = r.finite && std::isfinite(s);
                    sum += static_cast<double>(s) * s;
                    ++count;
                }
        }

        r.rms = static_cast<float>(std::sqrt(sum / static_cast<double>(count)));
        return r;
    }

    // NOLINTNEXTLINE(readability-make-member-function-const): drives the processor it owns
    std::vector<float> values()
    {
        auto& registry = processor->parameters();
        std::vector<float> v(static_cast<std::size_t>(registry.size()));
        for (int i = 0; i < registry.size(); ++i)
            v[static_cast<std::size_t>(i)] = registry.plain(i);
        return v;
    }

    juce::File folder;
    std::unique_ptr<RelicProcessor> processor;
};

/** -60 dBFS RMS: well under any patch meant to be heard, well over a silent one's zeros. */
constexpr float kAudibleRms = 0.001f;

} // namespace

TEST_CASE("The factory bank holds the Dream80 presets", "[plugin][presets]")
{
    Host h;
    const auto& entries = h.processor->presetLibrary().entries();

    int dream80 = 0;
    for (const auto& e : entries)
    {
        CHECK(e.factory);
        CHECK(e.key.startsWith("factory:dream80/"));
        CHECK(e.metadata.author == "Relic Factory");
        CHECK(e.metadata.category.isNotEmpty());
        CHECK(e.metadata.description.isNotEmpty());
        dream80 += e.metadata.engine == "dream80" ? 1 : 0;
    }

    CHECK(dream80 == 25); // brief §9: at least 25 per shipped engine
    CHECK(h.processor->presetLibrary().skippedFiles().isEmpty());
}

TEST_CASE("Every factory preset loads, plays and writes back the file it came from", "[plugin][presets]")
{
    Host h;
    auto& library = h.processor->presetLibrary();
    const auto count = static_cast<int>(library.entries().size());
    REQUIRE(count > 0);

    for (int i = 0; i < count; ++i)
    {
        const auto entry = library.entries()[static_cast<std::size_t>(i)];
        CAPTURE(entry.key.toStdString());

        juce::String error;
        REQUIRE(h.processor->loadPreset(entry.key, error));
        CHECK(error.isEmpty());
        CHECK(h.processor->currentPresetKey() == entry.key);
        CHECK(h.processor->currentPreset() == entry.metadata);
        CHECK(h.processor->getProgramName(0) == entry.metadata.name);

        // Round trip: the loaded state written as a preset is the factory file, byte for byte.
        CHECK(h.processor->presetDocument(entry.metadata) == library.document(i));

        const auto played = h.chord(96); // half a second, past the slowest attack in the bank
        CHECK(played.finite);
        CHECK(played.rms > kAudibleRms);

        // Silence between presets, so one's tail does not count for the next.
        h.processor->releaseResources();
        h.processor->prepareToPlay(kRate, kBlock);
    }
}

TEST_CASE("A host save keeps the preset's name, and a reload finds it in the library",
          "[plugin][presets][state]")
{
    Host a;
    const auto key = a.processor->presetLibrary().entries().front().key;
    juce::String error;
    REQUIRE(a.processor->loadPreset(key, error));

    juce::MemoryBlock state;
    a.processor->getStateInformation(state);

    Host b;
    b.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(b.processor->currentPreset() == a.processor->currentPreset());
    CHECK(b.processor->currentPresetKey() == key);
    CHECK(b.values() == a.values());

    juce::MemoryBlock again;
    b.processor->getStateInformation(again);
    CHECK(again == state);
}

TEST_CASE("Init returns every parameter to its default and names no preset", "[plugin][presets]")
{
    Host fresh;
    const auto defaults = fresh.values();

    Host h;
    juce::String error;
    REQUIRE(h.processor->loadPreset(h.processor->presetLibrary().entries().back().key, error));
    REQUIRE(h.values() != defaults);

    h.processor->loadInitPreset();
    CHECK(h.values() == defaults);
    CHECK(h.processor->currentPreset().empty());
    CHECK(h.processor->currentPresetKey().isEmpty());
    CHECK(h.processor->getProgramName(0) == "Init");
}

TEST_CASE("A user preset saves, reloads to the same sound and deletes", "[plugin][presets]")
{
    Host h;
    juce::String error;
    REQUIRE(h.processor->loadPreset(h.processor->presetLibrary().entries()[3].key, error));
    const auto sound = h.values();
    const auto versionBefore = h.processor->presetVersion();

    PresetMetadata m;
    m.name = "  My Patch  ";
    m.author = "User";
    m.engine = "dream80";
    m.category = "Pad";
    REQUIRE(h.processor->saveUserPreset(m, false, error));
    CHECK(h.processor->currentPreset().name == "My Patch");
    CHECK(h.processor->presetVersion() != versionBefore);

    const auto key = h.processor->currentPresetKey();
    CHECK(key.startsWith("user:"));
    CHECK(h.folder.getChildFile("My Patch.json").existsAsFile());

    // A second save under the same name is refused unless told to replace it.
    CHECK_FALSE(h.processor->saveUserPreset(m, false, error));
    CHECK(error.isNotEmpty());
    REQUIRE(h.processor->saveUserPreset(m, true, error));

    h.processor->loadInitPreset();
    REQUIRE(h.processor->loadPreset(key, error));
    CHECK(h.values() == sound);

    REQUIRE(h.processor->removeUserPreset(key, error));
    CHECK_FALSE(h.folder.getChildFile("My Patch.json").existsAsFile());
    CHECK(h.processor->presetLibrary().indexOf(key) < 0);
    CHECK(h.values() == sound); // deleting the file keeps the sound
    CHECK(h.processor->currentPresetKey().isEmpty());
}

TEST_CASE("Loading a missing preset fails and changes nothing", "[plugin][presets]")
{
    Host h;
    juce::String error;
    REQUIRE(h.processor->loadPreset(h.processor->presetLibrary().entries().front().key, error));
    const auto sound = h.values();
    const auto name = h.processor->currentPreset();

    CHECK_FALSE(h.processor->loadPreset("factory:no/such.json", error));
    CHECK(error.isNotEmpty());
    CHECK(h.values() == sound);
    CHECK(h.processor->currentPreset() == name);

    // A user file that is not a preset is refused the same way.
    REQUIRE(h.folder.createDirectory().wasOk());
    REQUIRE(h.folder.getChildFile("broken.json").replaceWithText("{ not json"));
    h.processor->presetLibrary().rescan();
    CHECK(h.processor->presetLibrary().indexOf("user:broken.json") < 0);
}

TEST_CASE("Favourites persist in the user folder without touching factory files", "[plugin][presets]")
{
    juce::String key;
    juce::File folder;
    {
        Host h;
        key = h.processor->presetLibrary().entries()[5].key;
        h.processor->setPresetFavourite(key, true);
        CHECK(h.processor->presetLibrary().isFavourite(key));
        CHECK(h.folder.getChildFile("favourites.json").existsAsFile());

        // Read back by a second processor on the same folder.
        auto other = std::make_unique<RelicProcessor>();
        other->setUserPresetFolder(h.folder);
        CHECK(other->presetLibrary().isFavourite(key));
    }
}
