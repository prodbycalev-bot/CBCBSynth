// The effect panels' type menus and the delay's SYNC (RELIC-037): which effect a slot holds is
// state chosen through EffectSlotAccess (ADR-007), and the panel's knobs present parameter N of
// whatever effect that is.
#include "GuiTestSupport.h"
#include "components/Switches.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace relic;
using relic::test::EditorFixture;

namespace
{

juce::ComboBox& menu(EditorFixture& f, const juce::String& key)
{
    for (const auto& [k, box] : f.view->controls().stateMenus)
        if (k == key)
            return *box;

    FAIL("no state menu " << key);
    throw std::logic_error("unreachable");
}

juce::StringArray items(juce::ComboBox& box)
{
    juce::StringArray out;
    for (int i = 0; i < box.getNumItems(); ++i)
        out.add(box.getItemText(i));
    return out;
}

void choose(juce::ComboBox& box, const juce::String& text)
{
    const auto index = items(box).indexOf(text);
    REQUIRE(index >= 0);
    box.setSelectedItemIndex(index, juce::sendNotificationSync);
}

std::string nameOf(EditorFixture& f, std::string_view key)
{
    return f.view->control(key)->binding().name().toStdString();
}

const juce::KeyPress kUndo{ 'z', juce::ModifierKeys::commandModifier, 0 };
const juce::KeyPress kRedo{ 'z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0 };

} // namespace

TEST_CASE("The type menus offer their category's effects and show the slot's", "[gui][fx]")
{
    EditorFixture f;
    auto& delay = menu(f, "fx.delay.type");
    auto& reverb = menu(f, "fx.reverb.type");

    CHECK(delay.isEnabled());
    CHECK(items(delay) == juce::StringArray{ "BBD Delay", "Tape Delay" });
    CHECK(delay.getText() == "Tape Delay");
    CHECK(items(reverb) == juce::StringArray{ "Hall", "Plate", "Spring Reverb" });
    CHECK(reverb.getText() == "Plate");
}

TEST_CASE("Choosing an effect puts it in the slot and the knobs present its parameters", "[gui][fx]")
{
    EditorFixture f;

    choose(menu(f, "fx.reverb.type"), "Spring Reverb");
    CHECK(f.slots.types[2] == "springReverb");
    CHECK(nameOf(f, "fx.reverb.size") == "Length");
    CHECK(nameOf(f, "fx.reverb.damp") == "Tone");
    // The slot's parameter is unchanged; only its presentation follows the effect.
    CHECK(f.view->control("fx.reverb.size")->binding().spec()->id == std::string_view{ "fx.slot3.p02" });

    choose(menu(f, "fx.delay.type"), "BBD Delay");
    CHECK(f.slots.types[1] == "bbdDelay");
    CHECK(nameOf(f, "fx.delay.lpf") == "Tone");
    CHECK(nameOf(f, "fx.delay.time") == "Time");
    // Choosing the effect the slot already holds changes nothing.
    const auto changes = f.slots.changes;
    choose(menu(f, "fx.delay.type"), "BBD Delay");
    CHECK(f.slots.changes == changes);
}

TEST_CASE("Effect changes undo and redo from the editor", "[gui][fx]")
{
    EditorFixture f;
    auto& reverb = menu(f, "fx.reverb.type");

    choose(reverb, "Hall");
    choose(reverb, "Spring Reverb");
    REQUIRE(f.slots.types[2] == "springReverb");

    CHECK(f.view->keyPressed(kUndo));
    f.pollFrames();
    CHECK(f.slots.types[2] == "hall");
    CHECK(reverb.getText() == "Hall");

    CHECK(f.view->keyPressed(kUndo));
    f.pollFrames();
    CHECK(f.slots.types[2] == "plateReverb");
    CHECK(nameOf(f, "fx.reverb.size") == "Size");

    CHECK(f.view->keyPressed(kRedo));
    f.pollFrames();
    CHECK(f.slots.types[2] == "hall");
}

TEST_CASE("The panels follow an effect changed elsewhere", "[gui][fx]")
{
    EditorFixture f;

    // A preset load: the hall in slot 3, and a phaser (not a delay) in slot 2.
    f.slots.setSlotType(2, "hall");
    f.slots.setSlotType(1, "phaser");
    f.pollFrames();

    CHECK(menu(f, "fx.reverb.type").getText() == "Hall");
    CHECK(f.view->control("fx.reverb.decay")->binding().text(1.0f).contains("s"));

    // An effect of another category is listed so the menu can show it.
    auto& delay = menu(f, "fx.delay.type");
    CHECK(delay.getText() == "Phaser");
    CHECK(items(delay).contains("BBD Delay"));
    CHECK(items(delay).contains("Phaser"));

    // An empty slot shows as Empty, and its knobs as the plain slot parameter.
    f.slots.setSlotType(2, "");
    f.pollFrames();
    CHECK(menu(f, "fx.reverb.type").getText() == "Empty");
    CHECK(nameOf(f, "fx.reverb.size") == f.registry.spec(f.registry.indexOf("fx.slot3.p02")).name);
}

TEST_CASE("SYNC switches the delay between free time and a note value", "[gui][fx]")
{
    EditorFixture f;
    auto* sync = dynamic_cast<gui::LedToggle*>(f.view->control("fx.delay.sync"));
    REQUIRE(sync != nullptr);
    auto* time = f.view->control("fx.delay.time");
    const auto syncIndex = f.registry.indexOf("fx.slot2.p02");

    CHECK_FALSE(sync->isOn()); // the tape delay starts free-running
    CHECK(time->binding().spec()->id == std::string_view{ "fx.slot2.p01" });

    sync->toggle();
    f.pollFrames();
    CHECK(sync->isOn());
    CHECK(time->binding().spec()->id == std::string_view{ "fx.slot2.p02" });
    CHECK(time->binding().text() == "1/4");

    // TIME now sets the note value; switching SYNC off and on comes back to it.
    time->binding().setAsGesture(time->binding().valueForStep(3)); // 1/8
    CHECK(time->binding().text() == "1/8");
    sync->toggle();
    f.pollFrames();
    CHECK_FALSE(sync->isOn());
    CHECK(f.registry.plain(syncIndex) == 0.0f);
    CHECK(time->binding().spec()->id == std::string_view{ "fx.slot2.p01" });
    CHECK(time->binding().text().contains("ms"));

    sync->toggle();
    f.pollFrames();
    CHECK(time->binding().text() == "1/8");

    // Sync set by the host (automation, a preset) moves TIME too.
    f.registry.setPlain(syncIndex, 0.0f);
    f.pollFrames();
    CHECK(time->binding().spec()->id == std::string_view{ "fx.slot2.p01" });
}

TEST_CASE("Without the plugin's slots the type menus show the defaults, disabled", "[gui][fx]")
{
    ParameterRegistry registry;
    addHostParameters(registry);
    REQUIRE(registry.finalise().empty());
    gui::RegistryParameterAccess access{ registry };
    gui::MainView view{ &access,
                        nullptr,
                        gui::MainView::Options{ .dimUnbound = true, .startTimer = false, .engineName = {} } };

    for (const auto& [key, box] : view.controls().stateMenus)
    {
        CAPTURE(key.toStdString());
        CHECK_FALSE(box->isEnabled());
    }

    CHECK(view.control("fx.reverb.size")->binding().name() == "Size");
}
