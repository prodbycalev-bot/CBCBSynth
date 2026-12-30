// The mod matrix's editor: the shared model, the list and graph views, the knobs' "Modulate with"
// menu and the panel buttons (brief §6.2, §6.3; ADR-026).
//
// Everything here runs against the plugin's real parameter layout through the test fixture's
// RegistryParameterAccess and RegistryModulationAccess, the same two interfaces the plugin's
// adapters implement, so a pass means the editor drives the real routing and the real
// mod.slotNN.* parameters.

#include "GuiTestSupport.h"

#include "MainView.h"
#include "components/RotaryKnob.h"
#include "display/ModMatrixModel.h"
#include "display/ModViews.h"

#include "core/modulation/ModParams.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <string>

using namespace relic;
using Catch::Approx;

namespace
{

constexpr auto kCutoff = "engine.dream80.filter.cutoff";
constexpr auto kResonance = "engine.dream80.filter.resonance";

/** The first item anywhere in @p menu (submenus included) whose text is @p text. */
const juce::PopupMenu::Item* findItem(const juce::PopupMenu& menu, const juce::String& text)
{
    for (juce::PopupMenu::MenuItemIterator it{ menu, true }; it.next();)
    {
        if (it.getItem().text == text)
            return &it.getItem();
    }

    return nullptr;
}

/** Triggers @p text in @p menu as a click on it would. */
void choose(const juce::PopupMenu& menu, const juce::String& text)
{
    const auto* item = findItem(menu, text);
    INFO("menu item: " << text);
    REQUIRE(item != nullptr);
    REQUIRE(item->isEnabled);
    REQUIRE(item->action != nullptr);
    item->action();
}

template<typename T>
T* findChild(juce::Component& root)
{
    if (auto* hit = dynamic_cast<T*>(&root))
        return hit;

    for (auto* child : root.getChildren())
    {
        if (auto* hit = findChild<T>(*child))
            return hit;
    }

    return nullptr;
}

juce::Button* liveButton(gui::MainView& view, const juce::String& key)
{
    for (const auto& [k, button] : view.controls().liveActions)
    {
        if (k == key)
            return button;
    }

    return nullptr;
}

/** What a click does once JUCE has dispatched it (Button::clicked calls onClick). triggerClick
    would need a message loop, which the test binary does not run. */
void click(juce::Button& button)
{
    REQUIRE(button.onClick != nullptr);
    button.onClick();
}

std::string slotAmountId(int slot)
{
    return std::string{ modSlotAmountId(slot) };
}

} // namespace

TEST_CASE("The matrix model is live over the plugin's routing", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    CHECK(m.isLive());
    CHECK(m.rows().empty());

    // Every destination the registry flags, and only those.
    std::size_t flagged = 0;
    for (int i = 0; i < f.registry.size(); ++i)
        flagged += f.registry.spec(i).isModDestination ? 1u : 0u;
    CHECK(m.destinations().size() == flagged);
    CHECK(m.destinationName(kCutoff) == "Cutoff");
}

TEST_CASE("A route writes the routing and the slot's amount parameter", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    const auto slot = m.addRoute(ModSource::Lfo1, kCutoff, 0.5f);
    REQUIRE(slot == 0);

    CHECK(f.modulation->routing().slots[0].source == ModSource::Lfo1);
    CHECK(f.modulation->routing().slots[0].destination == kCutoff);
    CHECK(m.amount(0) == Approx(0.5f).margin(1.0e-5));

    // -100..100 % on a 0..1 normalised parameter.
    const auto* handle = f.access->handleFor(slotAmountId(0));
    REQUIRE(handle != nullptr);
    CHECK(handle->normalised() == Approx(0.75f).margin(1.0e-5));
    CHECK(handle->writesOutsideGesture == 0);

    CHECK(m.depthInto(kCutoff) == Approx(0.5f).margin(1.0e-5));
    CHECK(m.rows() == std::vector<int>{ 0 });
    CHECK(m.problem(0).empty());
}

TEST_CASE("Matrix edits undo and redo, routing and amounts together", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    REQUIRE(m.addRoute(ModSource::Env2, kCutoff, -0.4f) == 0);
    REQUIRE(m.addRoute(ModSource::Velocity, kResonance, 0.3f) == 1);
    m.setCurve(1, ModCurve::Exponential);
    m.clearAll();

    CHECK(m.rows().empty());
    CHECK(m.amount(0) == Approx(0.0f).margin(1.0e-5));

    REQUIRE(m.undo()); // clearAll
    CHECK(m.rows().size() == 2);
    CHECK(m.amount(0) == Approx(-0.4f).margin(1.0e-5));
    CHECK(m.slot(1).curve == ModCurve::Exponential);

    REQUIRE(m.undo()); // the curve
    CHECK(m.slot(1).curve == ModCurve::Linear);

    REQUIRE(m.redo());
    CHECK(m.slot(1).curve == ModCurve::Exponential);
    CHECK(f.modulation->routing().slots[1].curve == ModCurve::Exponential);
}

TEST_CASE("The model refuses a destination that would make a modulation loop", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    REQUIRE(m.addRoute(ModSource::Lfo1, slotAmountId(1), 0.5f) == 0); // slot 1 modulates slot 2
    REQUIRE(m.addRow(ModSource::Env1) == 1);

    CHECK(m.wouldLoop(1, slotAmountId(0)));
    CHECK_FALSE(m.setDestination(1, slotAmountId(0)));
    CHECK(m.slot(1).destination.empty());

    CHECK_FALSE(m.wouldLoop(1, kCutoff));
    CHECK(m.setDestination(1, kCutoff));
}

TEST_CASE("The model follows routing and amounts changed elsewhere", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    int changes = 0;

    struct Counter final : juce::ChangeListener
    {
        explicit Counter(int& c)
            : count(c)
        {
        }

        void changeListenerCallback(juce::ChangeBroadcaster*) override { ++count; }

        int& count;
    } counter{ changes };

    m.addChangeListener(&counter);

    CHECK_FALSE(m.poll());

    // A project or preset load replaces the routing under an open editor.
    ModRouting loaded;
    loaded.slots[3].source = ModSource::ModWheel;
    loaded.slots[3].destination = kCutoff;
    f.modulation->setRouting(loaded);

    CHECK(m.poll());
    CHECK(m.rows() == std::vector<int>{ 3 });

    // Host automation of an amount.
    f.registry.setNormalised(f.registry.indexOf(slotAmountId(3)), 1.0f);
    CHECK(m.poll());
    CHECK(m.amount(3) == Approx(1.0f).margin(1.0e-5));
    CHECK_FALSE(m.poll());

    CHECK(changes == 2);
    m.removeChangeListener(&counter);
}

TEST_CASE("Dragging a list row's amount is one host gesture", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();
    auto* list = findChild<gui::ModListView>(*f.view);
    REQUIRE(list != nullptr);
    REQUIRE(m.addRoute(ModSource::Lfo1, kCutoff, 0.0f) == 0);

    const auto bar = list->amountBar(0);
    const auto start = bar.getCentre();
    auto* handle = f.access->handleFor(slotAmountId(0));
    const auto begunBefore = handle->gesturesBegun;

    list->mouseDown(test::mouseEventAt(*list, start));
    for (int i = 1; i <= 10; ++i)
        list->mouseDrag(test::mouseEventAt(*list, start.translated(static_cast<float>(i) * 5.0f, 0.0f)));
    list->mouseUp(test::mouseEventAt(*list, start.translated(50.0f, 0.0f)));

    CHECK(handle->gesturesBegun == begunBefore + 1);
    CHECK(handle->gesturesEnded == handle->gesturesBegun);
    CHECK(handle->writesOutsideGesture == 0);

    // 50 px at 200 px per full half-range: +0.5.
    CHECK(m.amount(0) == Approx(0.5f).margin(1.0e-4));

    // Double-click resets to zero.
    list->mouseDoubleClick(test::mouseEventAt(*list, start, {}, 2));
    CHECK(m.amount(0) == Approx(0.0f).margin(1.0e-5));
}

TEST_CASE("The list's pickers make and edit slots", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();
    auto* list = findChild<gui::ModListView>(*f.view);
    REQUIRE(list != nullptr);

    // The first empty row's source picker starts a slot.
    choose(list->sourceMenu(-1), "Velocity");
    REQUIRE(m.rows() == std::vector<int>{ 0 });
    CHECK(m.slot(0).source == ModSource::Velocity);
    CHECK(list->selectedSlot() == 0);

    choose(list->destinationMenu(0), "Cutoff");
    CHECK(m.slot(0).destination == kCutoff);

    // A slot's own amount is a loop: listed, not choosable.
    const auto destinations = list->destinationMenu(0); // findItem points into it
    const auto* own = findItem(destinations, m.destinationName(slotAmountId(0)) + " (would loop)");
    REQUIRE(own != nullptr);
    CHECK_FALSE(own->isEnabled);

    const auto options = list->optionsMenu(0);
    choose(options, "Exponential");
    CHECK(m.slot(0).curve == ModCurve::Exponential);
    choose(list->optionsMenu(0), "Bypass");
    CHECK(m.bypassed(0));
    choose(list->optionsMenu(0), "20 ms");
    CHECK(m.slot(0).lagMs == Approx(20.0f));

    choose(list->optionsMenu(0), "Clear slot");
    CHECK(m.rows().empty());
    CHECK_FALSE(m.bypassed(0));
}

TEST_CASE("The node graph draws the routing's shape", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();
    using Graph = gui::ModGraphView;
    using End = Graph::Cable::End;
    using Op = Graph::Operator;

    REQUIRE(m.addRoute(ModSource::Lfo1, kCutoff, 0.5f) == 0);
    m.setVia(0, ModSource::ModWheel);
    REQUIRE(m.addRoute(ModSource::Env2, kCutoff, 0.2f) == 1);
    REQUIRE(m.addRoute(ModSource::Velocity, kResonance, 0.3f) == 2);
    m.setBypassed(2, true);

    const auto g = Graph::layoutGraph(m);

    CHECK(g.sources.size() == 4); // LFO 1, Mod Wheel, Env 2, Velocity
    CHECK(g.destinations.size() == 2);
    CHECK(g.operatorUsed[static_cast<std::size_t>(Op::Multiply)]);
    CHECK(g.operatorUsed[static_cast<std::size_t>(Op::Add)]);
    CHECK_FALSE(g.operatorUsed[static_cast<std::size_t>(Op::Curve)]);
    CHECK_FALSE(g.operatorUsed[static_cast<std::size_t>(Op::SampleHold)]);

    // Multiply gets the source and the via; the bypassed slot's cable is drawn inactive.
    int intoMultiply = 0;
    int inactive = 0;
    for (const auto& c : g.cables)
    {
        intoMultiply += c.toKind == End::Operator && c.to == static_cast<int>(Op::Multiply) ? 1 : 0;
        inactive += c.active ? 0 : 1;
    }
    CHECK(intoMultiply == 2);
    CHECK(inactive == 1);

    // Depth into cutoff sums its working routes.
    CHECK(g.destinations[0].depth == Approx(0.7f).margin(1.0e-4));
}

TEST_CASE("A knob's Modulate with menu adds and removes routes", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    choose(f.view->modulationMenu(kCutoff), "LFO 1");
    REQUIRE(m.rows() == std::vector<int>{ 0 });
    CHECK(m.slot(0).destination == kCutoff);
    CHECK(m.amount(0) == Approx(0.25f).margin(1.0e-5));
    CHECK(f.view->modulationDepth(kCutoff) == Approx(0.25f).margin(1.0e-5));

    choose(f.view->modulationMenu(kCutoff), "Remove slot 1: LFO 1 (+25 %)");
    CHECK(m.rows().empty());
    CHECK(f.view->modulationDepth(kCutoff) == Approx(0.0f).margin(1.0e-6));
}

TEST_CASE("Cmd or Ctrl+Z undoes a matrix edit from the editor", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();
    REQUIRE(m.addRoute(ModSource::Lfo1, kCutoff, 0.5f) == 0);

    CHECK(f.view->keyPressed(juce::KeyPress{ 'z', juce::ModifierKeys::commandModifier, 0 }));
    CHECK(m.rows().empty());

    CHECK(f.view->keyPressed(
        juce::KeyPress{ 'z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0 }));
    CHECK(m.rows() == std::vector<int>{ 0 });
}

TEST_CASE("The matrix buttons are enabled and act on the routing", "[gui][modmatrix]")
{
    test::EditorFixture f;
    auto& m = f.view->matrix();

    // The matrix's own buttons; the header's preset buttons are tested in PresetGuiTests.cpp.
    for (const auto& [key, button] : f.view->controls().liveActions)
    {
        if (!key.startsWith("mod."))
            continue;
        CAPTURE(key.toStdString());
        CHECK(button->isEnabled());
    }

    auto* add = liveButton(*f.view, "mod.list.add");
    auto* remove = liveButton(*f.view, "mod.list.remove");
    auto* clear = liveButton(*f.view, "mod.list.clear");
    auto* reset = liveButton(*f.view, "mod.list.reset");
    auto* random = liveButton(*f.view, "mod.list.random");
    REQUIRE(add != nullptr);
    REQUIRE(remove != nullptr);
    REQUIRE(clear != nullptr);
    REQUIRE(reset != nullptr);
    REQUIRE(random != nullptr);

    click(*add);
    click(*add);
    REQUIRE(m.rows().size() == 2);

    click(*remove);
    CHECK(m.rows().size() == 1);

    REQUIRE(m.setDestination(m.rows().front(), kCutoff));
    m.setCurve(m.rows().front(), ModCurve::SCurve);
    click(*random);
    click(*reset);
    CHECK(m.slot(m.rows().front()).curve == ModCurve::Linear);
    CHECK(m.slot(m.rows().front()).destination == kCutoff);

    click(*clear);
    CHECK(m.rows().empty());
}

TEST_CASE("Without routing access the matrix is shown but cannot be edited", "[gui][modmatrix]")
{
    ParameterRegistry registry;
    addHostParameters(registry);
    REQUIRE(registry.finalise().empty());
    gui::RegistryParameterAccess access{ registry };
    gui::MainView view{ &access,
                        nullptr,
                        gui::MainView::Options{ .dimUnbound = true, .startTimer = false, .engineName = {} } };

    CHECK_FALSE(view.matrix().isLive());

    for (const auto& [key, button] : view.controls().liveActions)
    {
        CAPTURE(key.toStdString());
        CHECK_FALSE(button->isEnabled());
    }
}
