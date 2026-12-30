// Presets through the real processor: the embedded factory bank, saving and loading user presets,
// Init, and the preset's name surviving a host save.
//
// The brief (§9) asks for every factory preset to load and render non-silent audio in a test, and
// for a state round-trip that gives identical output for every preset.

#include "plugin/RelicProcessor.h"

#include "core/presets/StateStore.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>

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

/** A preset stores plain values in six decimals and no exact normalised form (ADR-028), so a value
    read and written back passes through a float `toNormalised`/`fromNormalised`, which rounds a
    little differently on each architecture: the factory files are written on Linux x86-64, and on
    Apple arm64 the same value comes back as -5.000001 for -5.000000. Allow a few float steps of
    the value, never more than a millionth of a unit. */
constexpr double kValueTolerance = 1.0e-6;
constexpr double kRelativeTolerance = 4.0e-7;

/** Checks two preset documents agree: every line identical except a parameter line's value,
    which may differ by float rounding. Returns the first disagreement, or empty. */
std::string documentsDiffer(const juce::String& written, const juce::String& file)
{
    juce::StringArray a;
    juce::StringArray b;
    a.addLines(written);
    b.addLines(file);

    if (a.size() != b.size())
        return "line counts differ: " + std::to_string(a.size()) + " and " + std::to_string(b.size());

    const auto valueOf = [](const juce::String& line, juce::String& prefix) -> std::optional<double>
    {
        const auto at = line.indexOf("\"value\": ");
        if (!line.trimStart().startsWith("{\"id\"") || at < 0)
            return std::nullopt;
        prefix = line.substring(0, at);
        return line.substring(at + 9).getDoubleValue();
    };

    for (int i = 0; i < a.size(); ++i)
    {
        if (a[i] == b[i])
            continue;

        juce::String prefixA;
        juce::String prefixB;
        const auto va = valueOf(a[i], prefixA);
        const auto vb = valueOf(b[i], prefixB);
        const auto close =
            va && vb && std::abs(*va - *vb) <= std::max(kValueTolerance, kRelativeTolerance * std::abs(*vb));

        if (!close || prefixA != prefixB)
            return "line " + std::to_string(i + 1) + ": " + a[i].toStdString() + " | " + b[i].toStdString();
    }

    return {};
}

} // namespace

TEST_CASE("The preset comparison allows float rounding and nothing more", "[plugin][presets]")
{
    const juce::String file = "{\n  \"parameters\": [\n"
                              "    {\"id\": \"a\", \"value\": -5.000000},\n"
                              "    {\"id\": \"b\", \"value\": 1500.000000}\n  ]\n}\n";

    CHECK(documentsDiffer(file, file).empty());
    // What Apple arm64 writes back for the same values: within a few float steps.
    CHECK(documentsDiffer(file.replace("-5.000000", "-5.000001").replace("1500.000000", "1499.999878"), file)
              .empty());

    CHECK_FALSE(documentsDiffer(file.replace("-5.000000", "-5.000100"), file).empty()); // a real change
    CHECK_FALSE(documentsDiffer(file.replace("1500.000000", "1500.010000"), file).empty());
    CHECK_FALSE(documentsDiffer(file.replace("\"a\"", "\"c\""), file).empty());       // another parameter
    CHECK_FALSE(documentsDiffer(file.replace("parameters", "params"), file).empty()); // not a value line
    CHECK_FALSE(documentsDiffer(file + "\n", file).empty());
}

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

        // Round trip: the loaded state written as a preset is the factory file. Byte for byte
        // except values, which may differ in the last float step across architectures.
        const auto written = h.processor->presetDocument(entry.metadata);
        CHECK(documentsDiffer(written, library.document(i)) == std::string{});

        const auto played = h.chord(96); // half a second, past the slowest attack in the bank
        CHECK(played.finite);
        CHECK(played.rms > kAudibleRms);

        // Silence between presets, so one's tail does not count for the next.
        h.processor->releaseResources();
        h.processor->prepareToPlay(kRate, kBlock);
    }
}

TEST_CASE("Every factory preset saved as a user preset reloads to the identical file", "[plugin][presets]")
{
    // The brief's state round trip (§10): save, load, save gives identical output. Byte for byte
    // on any one machine, where the factory comparison above has to allow for the architecture.
    Host h;
    const auto entries = h.processor->presetLibrary().entries();

    for (const auto& entry : entries)
    {
        if (!entry.factory)
            continue;
        CAPTURE(entry.key.toStdString());

        juce::String error;
        REQUIRE(h.processor->loadPreset(entry.key, error));
        REQUIRE(h.processor->saveUserPreset(entry.metadata, true, error));
        const auto userKey = h.processor->currentPresetKey();
        REQUIRE(userKey.startsWith("user:"));

        const auto first = h.processor->presetDocument(entry.metadata);
        REQUIRE(h.processor->loadPreset(userKey, error));
        const auto second = h.processor->presetDocument(entry.metadata);
        CHECK(second == first);

        const auto file = h.processor->presetLibrary().userFolder().getChildFile(
            userKey.fromFirstOccurrenceOf("user:", false, false));
        CHECK(file.loadFileAsString() == first);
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
