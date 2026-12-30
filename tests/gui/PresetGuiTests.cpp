// The header's preset controls and the preset browser, against an in-memory PresetAccess.
//
// The plugin-level tests (tests/plugin/PresetProcessorTests.cpp) cover the real library; these
// cover what the GUI does with one: which buttons are live, what the field shows, stepping, the
// browser's filters, auditioning and putting the sound back on cancel.

#include "GuiTestSupport.h"
#include "panels/PresetBrowser.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace relic;

namespace
{

/** A library in memory. The "sound" is just the key of what was loaded last. */
class FakePresets final : public gui::PresetAccess
{
public:
    FakePresets()
    {
        list = {
            { "factory:a",
              "Brass Section",
              "Brass",
              "Relic Factory",
              "Warm brass",
              { "Brass", "warm" },
              true,
              false },
            { "factory:b",
              "Midnight Pad",
              "Pad",
              "Relic Factory",
              "Dark pad",
              { "Pad", "dark" },
              true,
              false },
            { "factory:c", "Round Bass", "Bass", "Relic Factory", "A bass", { "Bass", "warm" }, true, false },
            { "user:mine.json", "My Lead", "Lead", "User", "", { "Lead" }, false, false },
        };
    }

    [[nodiscard]] std::vector<gui::PresetListing> presets() const override { return list; }

    [[nodiscard]] juce::String currentName() const override
    {
        for (const auto& p : list)
            if (p.key == current)
                return p.name;
        return "Init";
    }

    [[nodiscard]] juce::String currentKey() const override { return current; }

    [[nodiscard]] juce::String currentCategory() const override { return {}; }

    bool load(const juce::String& key, juce::String& error) override
    {
        for (const auto& p : list)
            if (p.key == key)
            {
                current = key;
                ++changes;
                ++loads;
                return true;
            }
        error = "no such preset";
        return false;
    }

    void loadInit() override
    {
        current = {};
        ++changes;
    }

    bool save(const juce::String& name, const juce::String& category, bool, juce::String&) override
    {
        const auto key = "user:" + name + ".json";
        list.push_back({ key, name, category, "User", "", { category }, false, false });
        current = key;
        ++changes;
        return true;
    }

    [[nodiscard]] bool userPresetExists(const juce::String& name) const override
    {
        return std::ranges::any_of(list, [&name](const auto& p) { return !p.factory && p.name == name; });
    }

    bool remove(const juce::String& key, juce::String&) override
    {
        std::erase_if(list, [&](const auto& p) { return p.key == key; });
        if (current == key)
            current = {};
        ++changes;
        return true;
    }

    void setFavourite(const juce::String& key, bool favourite) override
    {
        for (auto& p : list)
            if (p.key == key)
                p.favourite = favourite;
        ++changes;
    }

    [[nodiscard]] juce::MemoryBlock captureState() override
    {
        const auto text = "state:" + current; // never empty, as a real state is not
        return { text.toRawUTF8(), text.getNumBytesAsUTF8() };
    }

    void restoreState(const juce::MemoryBlock& state) override
    {
        current = state.toString().fromFirstOccurrenceOf("state:", false, false);
        ++changes;
        ++restores;
    }

    [[nodiscard]] std::uint64_t version() const override { return changes; }

    std::vector<gui::PresetListing> list;
    juce::String current;
    std::uint64_t changes = 0;
    int loads = 0;
    int restores = 0;
};

struct PresetFixture
{
    PresetFixture()
    {
        addHostParameters(registry);
        REQUIRE(registry.finalise().empty());
        access = std::make_unique<gui::RegistryParameterAccess>(registry);
        view = std::make_unique<gui::MainView>(
            access.get(),
            nullptr,
            gui::MainView::Options{ .dimUnbound = true, .startTimer = false, .engineName = {} },
            nullptr,
            &presets);
    }

    ~PresetFixture()
    {
        view.reset();
        access.reset();
    }

    PresetFixture(const PresetFixture&) = delete;
    PresetFixture& operator=(const PresetFixture&) = delete;
    PresetFixture(PresetFixture&&) = delete;
    PresetFixture& operator=(PresetFixture&&) = delete;

    // NOLINTNEXTLINE(readability-make-member-function-const): drives the view it owns
    void frames()
    {
        for (int i = 0; i < gui::tokens::motion::kPollDivider; ++i)
            view->tick();
    }

    ParameterRegistry registry;
    std::unique_ptr<gui::RegistryParameterAccess> access;
    FakePresets presets;
    std::unique_ptr<gui::MainView> view;
};

} // namespace

TEST_CASE("Without a preset library the preset buttons are disabled", "[gui][presets]")
{
    test::EditorFixture f;

    for (const auto* key : { "header.preset.previous",
                             "header.preset.next",
                             "header.preset.browser",
                             "header.preset.favourite",
                             "header.preset.save",
                             "header.preset.copy",
                             "header.preset.delete" })
    {
        CAPTURE(key);
        auto* b = f.view->action(key);
        REQUIRE(b != nullptr);
        CHECK_FALSE(b->isEnabled());
    }

    CHECK(f.view->presetFieldText() == "Init");
    CHECK(f.view->presetBrowser() == nullptr);
}

TEST_CASE("The preset field steps through the library and wraps", "[gui][presets]")
{
    PresetFixture f;
    CHECK(f.view->presetFieldText() == "Init");

    // From Init, next is the first preset and previous the last.
    f.view->stepPreset(1);
    CHECK(f.presets.current == "factory:a");
    CHECK(f.view->presetFieldText() == "Brass Section");

    f.view->stepPreset(1);
    CHECK(f.view->presetFieldText() == "Midnight Pad");

    f.view->stepPreset(-1);
    f.view->stepPreset(-1);
    CHECK(f.view->presetFieldText() == "My Lead"); // wrapped back past the first

    f.presets.loadInit();
    f.view->stepPreset(-1);
    CHECK(f.view->presetFieldText() == "My Lead");

    // The buttons run the same steps.
    auto* next = f.view->action("header.preset.next");
    REQUIRE(next != nullptr);
    REQUIRE(next->isEnabled());
    REQUIRE(next->onClick != nullptr);
    next->onClick(); // what a click runs; triggerClick() would post it to a message loop
    CHECK(f.view->presetFieldText() == "Brass Section");
}

TEST_CASE("The header follows a preset loaded from elsewhere", "[gui][presets]")
{
    PresetFixture f;
    juce::String error;
    REQUIRE(f.presets.load("factory:c", error));

    f.frames();
    CHECK(f.view->presetFieldText() == "Round Bass");
}

TEST_CASE("Favourite and delete follow the current preset", "[gui][presets]")
{
    PresetFixture f;
    auto* favourite = f.view->action("header.preset.favourite");
    auto* remove = f.view->action("header.preset.delete");
    REQUIRE(favourite != nullptr);
    REQUIRE(remove != nullptr);

    // Init is not in the library: nothing to star or delete.
    CHECK_FALSE(favourite->isEnabled());
    CHECK_FALSE(remove->isEnabled());

    juce::String error;
    REQUIRE(f.presets.load("factory:b", error));
    f.frames();
    CHECK(favourite->isEnabled());
    CHECK_FALSE(remove->isEnabled()); // a factory preset cannot be deleted
    CHECK_FALSE(favourite->getToggleState());

    f.view->toggleFavourite();
    CHECK(f.presets.list[1].favourite);
    CHECK(favourite->getToggleState());
    f.view->toggleFavourite();
    CHECK_FALSE(f.presets.list[1].favourite);

    REQUIRE(f.presets.load("user:mine.json", error));
    f.frames();
    CHECK(remove->isEnabled());
}

TEST_CASE("Saving makes the new preset current", "[gui][presets]")
{
    PresetFixture f;
    CHECK(f.view->savePresetAs("  Night Drive ", "Pad", false));
    CHECK(f.presets.current == "user:Night Drive.json");
    CHECK(f.view->presetFieldText() == "Night Drive");

    CHECK_FALSE(f.view->savePresetAs("   ", "Pad", false)); // no name, nothing saved
    CHECK(f.presets.list.size() == 5);
}

TEST_CASE("The browser filters by text, source, favourites and tag", "[gui][presets]")
{
    PresetFixture f;
    auto* browser = f.view->presetBrowser();
    REQUIRE(browser != nullptr);
    browser->open();
    CHECK(browser->isVisible());
    CHECK(browser->numRows() == 4);

    browser->setSearchText("warm");
    CHECK(browser->numRows() == 2); // by tag and description: Brass Section, Round Bass

    browser->setSearchText("warm brass");
    REQUIRE(browser->numRows() == 1);
    CHECK(browser->row(0).name == "Brass Section");

    browser->setSearchText("");
    browser->setSource(gui::PresetBrowser::Source::User);
    REQUIRE(browser->numRows() == 1);
    CHECK(browser->row(0).name == "My Lead");

    browser->setSource(gui::PresetBrowser::Source::Factory);
    CHECK(browser->numRows() == 3);

    f.presets.setFavourite("factory:c", true);
    browser->refresh();
    browser->setSource(gui::PresetBrowser::Source::Favourites);
    REQUIRE(browser->numRows() == 1);
    CHECK(browser->row(0).name == "Round Bass");

    browser->setSource(gui::PresetBrowser::Source::All);
    CHECK(browser->tagChoices().contains("dark"));
    browser->setTag("dark");
    REQUIRE(browser->numRows() == 1);
    CHECK(browser->row(0).name == "Midnight Pad");

    browser->setTag({});
    browser->setSearchText("nothing matches this");
    CHECK(browser->numRows() == 0);
}

TEST_CASE("Browsing auditions and a cancel puts the sound back", "[gui][presets]")
{
    PresetFixture f;
    juce::String error;
    REQUIRE(f.presets.load("factory:a", error));
    f.frames();

    auto* browser = f.view->presetBrowser();
    REQUIRE(browser != nullptr);
    browser->open();
    CHECK(browser->selectedRow() == 0); // opens on the current preset, without reloading it
    const auto loadsAtOpen = f.presets.loads;

    browser->selectRow(2);
    CHECK(f.presets.current == "factory:c"); // selecting is auditioning
    browser->selectRow(1);
    CHECK(f.presets.current == "factory:b");
    CHECK(f.presets.loads == loadsAtOpen + 2);

    browser->close(false);
    CHECK_FALSE(browser->isVisible());
    CHECK(f.presets.current == "factory:a");
    CHECK(f.presets.restores == 1);
    f.frames();
    CHECK(f.view->presetFieldText() == "Brass Section");

    // Keeping: the auditioned preset stays.
    browser->open();
    browser->selectRow(3);
    browser->close(true);
    CHECK(f.presets.current == "user:mine.json");
    CHECK(f.presets.restores == 1);
    CHECK(f.view->presetFieldText() == "My Lead");

    // A cancel with nothing auditioned changes nothing.
    browser->open();
    browser->close(false);
    CHECK(f.presets.restores == 1);
}

TEST_CASE("The browser's keys keep, cancel and audition", "[gui][presets]")
{
    PresetFixture f;
    auto* browser = f.view->presetBrowser();
    REQUIRE(browser != nullptr);

    browser->open();
    browser->selectRow(1);
    CHECK(browser->keyPressed(juce::KeyPress{ juce::KeyPress::escapeKey }));
    CHECK_FALSE(browser->isVisible());
    CHECK(f.presets.current.isEmpty()); // back to Init

    browser->open();
    browser->selectRow(2);
    CHECK(browser->keyPressed(juce::KeyPress{ juce::KeyPress::returnKey }));
    CHECK(f.presets.current == "factory:c");
}
