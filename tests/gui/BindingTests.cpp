// The editor's contract with the parameters (handoff, "Connect every control to a plugin
// parameter"; docs/GUI_PARAMETER_REVIEW.md).
//
// What is checked: which controls are bound and to what; that an unbound control can neither be
// used nor write anything; that every user edit reaches the parameter as exactly one host gesture
// with no write outside it; and that a change made by the host (automation, a preset) reaches the
// control on the next poll.

#include "GuiTestSupport.h"

#include "components/RotaryKnob.h"
#include "components/Widgets.h"
#include "theme/Tokens.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <map>
#include <set>
#include <string>

using namespace relic;
using relic::test::EditorFixture;
using relic::test::mouseEventAt;

namespace tokens = relic::gui::tokens;

namespace
{

int totalWrites(gui::RegistryParameterAccess& access, const ParameterRegistry& registry)
{
    int writes = 0;
    for (int i = 0; i < registry.size(); ++i)
        writes += access.handleFor(registry.spec(i).id)->writes;
    return writes;
}

gui::RotaryKnob& ageKnob(EditorFixture& f)
{
    auto* knob = dynamic_cast<gui::RotaryKnob*>(f.view->control("voice.age"));
    REQUIRE(knob != nullptr);
    return *knob;
}

} // namespace

TEST_CASE("Exactly the controls with a registered parameter are bound", "[gui][binding]")
{
    EditorFixture f;

    std::map<std::string, std::string> bound;
    for (const auto* control : f.view->controls().controls)
    {
        const auto& binding = control->binding();

        // A control that names a parameter must find it: a typo in the catalogue would otherwise
        // leave a control silently dead.
        if (!binding.definition().paramId.empty())
            CHECK(binding.isBound());

        if (binding.isBound())
            bound.emplace(std::string{ binding.definition().key }, std::string{ binding.spec()->id });
    }

    // The two the project has parameters for today (docs/GUI_PARAMETER_REVIEW.md). When a phase
    // registers more, this list grows with the catalogue.
    const std::map<std::string, std::string> expected{
        { "voice.age", std::string{ ids::kAge } },
        { "voice.mode", std::string{ ids::kVoiceMode } },
    };
    CHECK(bound == expected);
}

TEST_CASE("Every control has a unique key", "[gui][binding]")
{
    EditorFixture f;

    std::set<std::string> keys;
    for (const auto* control : f.view->controls().controls)
    {
        const std::string key{ control->binding().definition().key };
        CHECK_FALSE(key.empty());
        CHECK(keys.insert(key).second);
    }

    for (const auto& [key, component] : f.view->controls().actions)
        CHECK(keys.insert(key.toStdString()).second);

    // Looking a control up by its key finds that control.
    for (auto* control : f.view->controls().controls)
        CHECK(f.view->control(control->binding().definition().key) == control);
}

TEST_CASE("Unbound controls are disabled, faded and show no value", "[gui][binding]")
{
    EditorFixture f;

    for (auto* control : f.view->controls().controls)
    {
        const auto& binding = control->binding();
        const std::string key{ binding.definition().key };
        CAPTURE(key);

        if (binding.isBound() || control->isViewState())
        {
            CHECK(control->isEnabled());
            CHECK(control->getAlpha() == 1.0f);
            continue;
        }

        CHECK_FALSE(control->isEnabled());
        CHECK_FALSE(control->getWantsKeyboardFocus());
        CHECK(control->getAlpha() == Catch::Approx(tokens::alpha::kUnbound).margin(0.01));
        CHECK(binding.text() == juce::String::fromUTF8("\xe2\x80\x94")); // an em dash, not a made-up value
        CHECK(control->getDescription().isNotEmpty());                   // screen readers say why
    }
}

TEST_CASE("Action buttons for systems that do not exist yet are disabled", "[gui][binding]")
{
    EditorFixture f;

    REQUIRE_FALSE(f.view->controls().actions.empty());
    for (const auto& [key, component] : f.view->controls().actions)
    {
        CAPTURE(key);
        CHECK_FALSE(component->isEnabled());
    }
}

TEST_CASE("Unbound controls never write a parameter", "[gui][binding]")
{
    EditorFixture f;

    for (auto* control : f.view->controls().controls)
    {
        if (control->binding().isBound())
            continue;

        if (auto* knob = dynamic_cast<gui::RotaryKnob*>(control))
        {
            knob->nudge(1);
            knob->mouseDoubleClick(mouseEventAt(*knob, knob->knobCentre(), {}, 2));
        }

        control->binding().setAsGesture(1.0f);
    }

    CHECK(totalWrites(*f.access, f.registry) == 0);
}

TEST_CASE("A knob drag is one gesture, and shift makes it finer", "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);
    const auto centre = knob.knobCentre();

    const auto drag = [&](float pixelsUp, juce::ModifierKeys mods)
    {
        const auto start = f.registry.normalised(index);
        knob.mouseDown(mouseEventAt(knob, centre, mods));
        for (int step = 1; step <= 4; ++step)
            knob.mouseDrag(mouseEventAt(
                knob, centre.translated(0.0f, -pixelsUp * static_cast<float>(step) / 4.0f), mods));
        knob.mouseUp(mouseEventAt(knob, centre.translated(0.0f, -pixelsUp), mods));
        return f.registry.normalised(index) - start;
    };

    const auto coarse = drag(36.0f, {});
    CHECK(handle->gesturesBegun == 1);
    CHECK(handle->gesturesEnded == 1);
    CHECK(handle->writes == 4);
    CHECK(handle->writesOutsideGesture == 0);
    CHECK(coarse == Catch::Approx(36.0f / tokens::knob::kDragPixels).margin(1e-5));

    const auto fine = drag(36.0f, juce::ModifierKeys::shiftModifier);
    CHECK(handle->gesturesBegun == 2);
    CHECK(handle->gesturesEnded == 2);
    CHECK(handle->writesOutsideGesture == 0);
    CHECK(fine == Catch::Approx(36.0f / tokens::knob::kFineDragPixels).margin(1e-5));
}

TEST_CASE("Double-click resets to the default as one gesture", "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);

    f.registry.setNormalised(index, 0.9f);
    f.pollFrames();
    REQUIRE(knob.binding().value() == Catch::Approx(0.9f));

    // A double-click arrives as down, up, double-click: the down/up pair is an empty gesture, and
    // the reset is its own.
    const auto centre = knob.knobCentre();
    knob.mouseDown(mouseEventAt(knob, centre));
    knob.mouseUp(mouseEventAt(knob, centre));
    knob.mouseDoubleClick(mouseEventAt(knob, centre, {}, 2));

    CHECK(f.registry.normalised(index) == Catch::Approx(knob.binding().defaultValue()));
    CHECK(handle->gesturesBegun == 2);
    CHECK(handle->gesturesEnded == 2);
    CHECK(handle->writesOutsideGesture == 0);
}

TEST_CASE("Wheel and arrow keys step a knob one gesture at a time", "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);
    const auto start = f.registry.normalised(index);

    CHECK(knob.keyPressed(juce::KeyPress{ juce::KeyPress::upKey }));
    CHECK(knob.keyPressed(juce::KeyPress{ juce::KeyPress::upKey }));
    CHECK(knob.keyPressed(juce::KeyPress{ juce::KeyPress::downKey }));

    juce::MouseWheelDetails wheel{};
    wheel.deltaY = 0.1f;
    knob.mouseWheelMove(mouseEventAt(knob, knob.knobCentre()), wheel);

    CHECK(f.registry.normalised(index) ==
          Catch::Approx(start + 2.0f * tokens::knob::kWheelStep).margin(1e-5));
    CHECK(handle->gesturesBegun == 4);
    CHECK(handle->gesturesEnded == 4);
    CHECK(handle->writes == 4);
    CHECK(handle->writesOutsideGesture == 0);
}

TEST_CASE("The voice mode menu offers the parameter's choices and writes one gesture",
          "[gui][binding][gesture]")
{
    EditorFixture f;
    auto* menu = dynamic_cast<gui::ChoiceBox*>(f.view->control("voice.mode"));
    REQUIRE(menu != nullptr);

    auto& box = menu->comboBox();
    REQUIRE(box.getNumItems() == 4);
    CHECK(box.getItemText(0) == "Poly");
    CHECK(box.getItemText(1) == "Mono");
    CHECK(box.getItemText(2) == "Legato");
    CHECK(box.getItemText(3) == "Unison");

    box.setSelectedItemIndex(2, juce::sendNotificationSync);

    const auto index = f.registry.indexOf(ids::kVoiceMode);
    auto* handle = f.access->handleFor(ids::kVoiceMode);
    CHECK(f.registry.plain(index) == Catch::Approx(2.0f));
    CHECK(handle->gesturesBegun == 1);
    CHECK(handle->gesturesEnded == 1);
    CHECK(handle->writes == 1);
    CHECK(handle->writesOutsideGesture == 0);
}

TEST_CASE("Host changes reach the controls on the next poll", "[gui][binding][poll]")
{
    EditorFixture f;
    const auto age = f.registry.indexOf(ids::kAge);
    const auto mode = f.registry.indexOf(ids::kVoiceMode);
    auto* menu = dynamic_cast<gui::ChoiceBox*>(f.view->control("voice.mode"));
    REQUIRE(menu != nullptr);

    // As automation or a preset load would: straight into the parameter, no GUI involved.
    f.registry.setPlain(age, 80.0f);
    f.registry.setPlain(mode, 3.0f);

    // Not before the poll frame...
    for (int i = 1; i < tokens::motion::kPollDivider; ++i)
        f.view->tick();
    CHECK(menu->comboBox().getSelectedItemIndex() == 0);

    // ...and on it.
    f.view->tick();
    CHECK(menu->comboBox().getSelectedItemIndex() == 3);
    CHECK(f.view->control("voice.age")->binding().value() == Catch::Approx(f.registry.normalised(age)));
    CHECK(f.view->control("voice.age")->binding().text().contains("80"));

    // The poll reads; it never writes back.
    CHECK(totalWrites(*f.access, f.registry) == 0);
}

TEST_CASE("Bound controls announce the parameter's name", "[gui][binding][accessibility]")
{
    EditorFixture f;

    CHECK(f.view->control("voice.age")->getTitle() == "Age");
    CHECK(f.view->control("voice.age")->getWantsKeyboardFocus());
    CHECK(f.view->control("voice.age")->getDescription().isEmpty());
}

TEST_CASE("Typing a value sets it as one gesture; bad text and Escape change nothing",
          "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);

    const auto openTypeIn = [&]() -> juce::TextEditor&
    {
        REQUIRE(knob.keyPressed(juce::KeyPress{ juce::KeyPress::returnKey }));
        juce::TextEditor* editor = nullptr;
        for (auto* child : knob.getChildren())
            if (auto* e = dynamic_cast<juce::TextEditor*>(child))
                editor = e;
        REQUIRE(editor != nullptr);
        return *editor;
    };

    auto& typed = openTypeIn();
    typed.setText("60", false);
    REQUIRE(typed.onReturnKey != nullptr);
    typed.onReturnKey();

    CHECK(f.registry.plain(index) == Catch::Approx(60.0f));
    CHECK(handle->gesturesBegun == 1);
    CHECK(handle->gesturesEnded == 1);
    CHECK(handle->writes == 1);
    CHECK(handle->writesOutsideGesture == 0);

    auto& garbage = openTypeIn();
    garbage.setText("loud", false);
    garbage.onReturnKey();
    CHECK(handle->writes == 1);

    auto& cancelled = openTypeIn();
    cancelled.setText("10", false);
    REQUIRE(cancelled.onEscapeKey != nullptr);
    cancelled.onEscapeKey();
    CHECK(handle->writes == 1);
    CHECK(f.registry.plain(index) == Catch::Approx(60.0f));
}
