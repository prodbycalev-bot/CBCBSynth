// Engine views and the MODEL menu (ADR-034): switching engines swaps the editor's panels, every
// Matrix VC parameter has a control, and the pin matrix edits pins as undoable actions.

#include "FactoryEngineAccess.h"
#include "GuiTestSupport.h"

#include "components/PinMatrixGrid.h"
#include "components/StepPatternEditor.h"
#include "engine_views/MatrixVC/MatrixVCLayout.h"
#include "engine_views/MatrixVC/MatrixVCView.h"
#include "engine_views/SixteenSteps/SixteenStepsLayout.h"
#include "engine_views/SixteenSteps/SixteenStepsView.h"
#include "panels/EnginePage.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <map>
#include <set>

using namespace relic;
using Catch::Matchers::WithinAbs;

namespace
{

/** The editor over the real registry, with both engines behind it, as the plugin builds it. */
struct EngineFixture
{
    EngineFixture()
    {
        gui::registerAllEngineViews();
        addHostParameters(registry);
        REQUIRE(registry.finalise().empty());
        access = std::make_unique<gui::RegistryParameterAccess>(registry);
        modulation = std::make_unique<gui::RegistryModulationAccess>(registry);
        engines = std::make_unique<tools::FactoryEngineAccess>();
        view = std::make_unique<gui::MainView>(
            access.get(),
            nullptr,
            gui::MainView::Options{ .dimUnbound = true, .startTimer = false, .engineName = "Dream80" },
            modulation.get(),
            nullptr,
            nullptr,
            engines.get());
        view->setBounds(0, 0, gui::layout::kWidth, gui::layout::kHeight);
    }

    ~EngineFixture()
    {
        view.reset();
        modulation.reset();
        access.reset();
    }

    EngineFixture(const EngineFixture&) = delete;
    EngineFixture& operator=(const EngineFixture&) = delete;

    void pollFrames() const
    {
        for (int i = 0; i < gui::tokens::motion::kPollDivider; ++i)
            view->tick();
    }

    /** The first visible child of the view whose bounds are exactly @p box. */
    [[nodiscard]] juce::Component* visibleAt(gui::layout::Box box) const
    {
        for (auto* child : view->getChildren())
            if (child->isVisible() && child->getBounds() == box.rect())
                return child;
        return nullptr;
    }

    [[nodiscard]] gui::PinMatrixGrid& grid() const
    {
        auto* mvc = dynamic_cast<gui::MatrixVCView*>(view->engineView("matrixvc"));
        REQUIRE(mvc != nullptr);
        REQUIRE(mvc->grid() != nullptr);
        return *mvc->grid();
    }

    ParameterRegistry registry;
    std::unique_ptr<gui::RegistryParameterAccess> access;
    std::unique_ptr<gui::RegistryModulationAccess> modulation;
    std::unique_ptr<tools::FactoryEngineAccess> engines;
    std::unique_ptr<gui::MainView> view;
};

/** A drag that started at @p from and is now at @p to, in @p target's coordinates. */
juce::MouseEvent dragEvent(juce::Component& target, juce::Point<float> from, juce::Point<float> to)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             to,
             {},
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &target,
             &target,
             now,
             from,
             now,
             1,
             true };
}

int indexOf(const tools::FactoryEngineAccess& engines, const juce::String& id)
{
    const auto all = engines.engines();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].id == id)
            return static_cast<int>(i);
    return -1;
}

} // namespace

TEST_CASE("Every Matrix VC parameter has a control in its view", "[gui][binding][engineview]")
{
    test::EditorFixture f;

    std::set<std::string> bound;
    for (const auto* control : f.view->controls().controls)
        if (control->binding().isBound())
            bound.emplace(control->binding().spec()->id);

    int checked = 0;
    for (int i = 0; i < f.registry.size(); ++i)
    {
        const std::string id{ f.registry.spec(i).id };
        if (!id.starts_with("engine.matrixvc."))
            continue;

        CAPTURE(id);
        CHECK(bound.count(id) == 1);
        ++checked;
    }

    CHECK(checked == 34);
}

TEST_CASE("MODEL lists every engine and switches the panels", "[gui][engineview]")
{
    EngineFixture f;
    namespace L = gui::layout;

    auto* model = f.view->action("header.model");
    REQUIRE(model != nullptr);
    CHECK(model->isEnabled());
    CHECK(model->getButtonText() == "Dream80");

    // The menu has one ticked item per engine.
    const auto menu = f.view->modelMenu();
    int items = 0;
    int ticked = 0;
    for (juce::PopupMenu::MenuItemIterator it{ menu }; it.next();)
    {
        ++items;
        ticked += it.getItem().isTicked ? 1 : 0;
    }
    CHECK(items == static_cast<int>(f.engines->engines().size()));
    CHECK(ticked == 1);

    // Dream80 shows the built-in panels.
    CHECK(f.view->shownEngine() == "dream80");
    CHECK(f.visibleAt(L::osc::kPanel) != nullptr);
    CHECK(f.visibleAt(L::matrixvc::sources::kPanel) == nullptr);

    SECTION("choosing Matrix VC swaps the panels and opens its pin page")
    {
        const auto mvc = indexOf(*f.engines, "matrixvc");
        REQUIRE(mvc >= 0);
        f.view->chooseModel(mvc + 1);

        CHECK(f.engines->currentEngine() == "matrixvc");
        CHECK(f.view->shownEngine() == "matrixvc");
        CHECK(model->getButtonText() == "Matrix VC");
        CHECK(f.visibleAt(L::osc::kPanel) == nullptr);
        CHECK(f.visibleAt(L::lfo::kPanel) == nullptr);
        CHECK(f.visibleAt(L::filter::kPanel) == nullptr);
        CHECK(f.visibleAt(L::env::kPanel) == nullptr);
        CHECK(f.visibleAt(L::matrixvc::sources::kPanel) != nullptr);
        CHECK(f.visibleAt(L::matrixvc::shaper::kPanel) != nullptr);

        // The shell stays: voice panel, mod list, scope.
        CHECK(f.visibleAt(L::voice::kPanel) != nullptr);
        CHECK(f.visibleAt(L::modlist::kPanel) != nullptr);
        CHECK(f.visibleAt(L::centre::kScopePanel) != nullptr);

        auto* page = f.view->currentEnginePage();
        REQUIRE(page != nullptr);
        CHECK(page != f.view->enginePage());
        CHECK(page->isVisible());
        CHECK_FALSE(f.view->enginePage()->isVisible());
        CHECK(f.view->action("header.engine.page")->getToggleState());

        // ENGINE closes it and opens it again; CLOSE closes it.
        f.view->action("header.engine.page")->onClick();
        CHECK_FALSE(page->isVisible());
        f.view->action("header.engine.page")->onClick();
        CHECK(page->isVisible());
        f.view->action("mvc.pins.close")->onClick();
        CHECK_FALSE(page->isVisible());
        CHECK_FALSE(f.view->action("header.engine.page")->getToggleState());

        // And back to Dream80: its panels return and its own page is the one ENGINE opens.
        f.view->chooseModel(indexOf(*f.engines, "dream80") + 1);
        CHECK(f.visibleAt(L::osc::kPanel) != nullptr);
        CHECK(f.visibleAt(L::matrixvc::sources::kPanel) == nullptr);
        CHECK(f.view->currentEnginePage() == f.view->enginePage());
        CHECK_FALSE(f.view->enginePage()->isVisible()); // Dream80 has no view page to open
    }

    SECTION("an engine change from elsewhere (a preset) swaps the panels on the next poll")
    {
        f.engines->selectEngine("matrixvc");
        CHECK(f.view->shownEngine() == "dream80"); // not until the editor polls
        f.pollFrames();
        CHECK(f.view->shownEngine() == "matrixvc");
        CHECK(f.visibleAt(L::matrixvc::sources::kPanel) != nullptr);
        CHECK_FALSE(f.view->currentEnginePage()->isVisible()); // only a choice in MODEL opens it
    }

    SECTION("choosing the engine already selected changes nothing")
    {
        const auto before = f.engines->version();
        f.view->chooseModel(indexOf(*f.engines, "dream80") + 1);
        CHECK(f.engines->version() == before);
        f.view->chooseModel(0);
        f.view->chooseModel(99);
        CHECK(f.engines->version() == before);
    }
}

TEST_CASE("Without engines to choose from MODEL only names the engine", "[gui][engineview]")
{
    test::EditorFixture f;
    auto* model = f.view->action("header.model");
    REQUIRE(model != nullptr);
    CHECK_FALSE(model->isEnabled());
    CHECK(f.view->modelMenu().getNumItems() == 0);
    CHECK(f.view->shownEngine().isEmpty());
}

TEST_CASE("The pin matrix places, sets and removes pins as undoable edits", "[gui][engineview][pins]")
{
    EngineFixture f;
    auto& grid = f.grid();
    auto* pins = f.engines->pins("matrixvc");
    REQUIRE(pins != nullptr);
    REQUIRE(pins->rows() == 16);
    REQUIRE(pins->columns() == 16);

    // Start from an empty patch.
    for (int r = 0; r < pins->rows(); ++r)
        for (int c = 0; c < pins->columns(); ++c)
            pins->setPin(r, c, 0.0f);

    auto& undo = f.view->matrix().undoManager();
    undo.clearUndoHistory();
    const auto edits = f.engines->pinEdits();

    SECTION("a click on an empty cell places a full pin; a click on a pin removes it")
    {
        const auto centre = grid.cellBounds(2, 5).getCentre();
        grid.mouseDown(test::mouseEventAt(grid, centre));
        grid.mouseUp(test::mouseEventAt(grid, centre));
        CHECK(pins->pin(2, 5) == 1.0f);

        grid.mouseDown(test::mouseEventAt(grid, centre));
        grid.mouseUp(test::mouseEventAt(grid, centre));
        CHECK(pins->pin(2, 5) == 0.0f);

        // Two edits, two undo steps.
        REQUIRE(undo.undo());
        CHECK(pins->pin(2, 5) == 1.0f);
        REQUIRE(undo.undo());
        CHECK(pins->pin(2, 5) == 0.0f);
        REQUIRE(undo.redo());
        CHECK(pins->pin(2, 5) == 1.0f);
    }

    SECTION("a drag sets the level, up for more, and is one undo step")
    {
        const auto centre = grid.cellBounds(3, 3).getCentre();
        grid.mouseDown(test::mouseEventAt(grid, centre));
        // 50 px down from a new full pin: 1 - 2 * 50 / 200 = 0.5.
        grid.mouseDrag(dragEvent(grid, centre, centre.translated(0.0f, 50.0f)));
        grid.mouseUp(test::mouseEventAt(grid, centre.translated(0.0f, 50.0f)));
        CHECK_THAT(pins->pin(3, 3), WithinAbs(0.5, 1.0e-4));

        REQUIRE(undo.undo());
        CHECK(pins->pin(3, 3) == 0.0f);
        CHECK_FALSE(undo.canUndo());
    }

    SECTION("the keyboard moves the cursor, places, inverts, steps and removes")
    {
        CHECK(grid.cursorRow() == 0);
        CHECK(grid.cursorColumn() == 0);
        CHECK(grid.keyPressed(juce::KeyPress{ juce::KeyPress::rightKey }));
        CHECK(grid.keyPressed(juce::KeyPress{ juce::KeyPress::downKey }));
        CHECK(grid.cursorRow() == 1);
        CHECK(grid.cursorColumn() == 1);

        CHECK(grid.keyPressed(juce::KeyPress{ juce::KeyPress::spaceKey }));
        CHECK(pins->pin(1, 1) == 1.0f);
        CHECK(grid.keyPressed(juce::KeyPress{ juce::KeyPress::pageDownKey }));
        CHECK_THAT(pins->pin(1, 1), WithinAbs(0.95, 1.0e-5));
        CHECK(grid.keyPressed(juce::KeyPress{ 'i', {}, 'i' }));
        CHECK_THAT(pins->pin(1, 1), WithinAbs(-0.95, 1.0e-5));
        CHECK(grid.keyPressed(juce::KeyPress{ juce::KeyPress::deleteKey }));
        CHECK(pins->pin(1, 1) == 0.0f);

        // The cursor stops at the edges.
        for (int i = 0; i < 20; ++i)
            static_cast<void>(grid.keyPressed(juce::KeyPress{ juce::KeyPress::leftKey }));
        CHECK(grid.cursorColumn() == 0);

        CHECK_FALSE(grid.keyPressed(juce::KeyPress{ 'q', {}, 'q' }));
    }

    SECTION("the menu offers levels that keep the pin's sign, invert and remove")
    {
        pins->setPin(4, 6, -1.0f);
        const auto menu = grid.menuFor(4, 6);
        std::set<int> ids;
        for (juce::PopupMenu::MenuItemIterator it{ menu }; it.next();)
            if (it.getItem().itemID != 0)
                ids.insert(it.getItem().itemID);
        CHECK(ids.count(100) == 1);
        CHECK(ids.count(1) == 1);
        CHECK(ids.size() == 9); // seven levels, invert, remove
    }

    SECTION("every edit tells the engine access, as the plugin tells the host")
    {
        grid.setPinUndoable(0, 0, 0.25f);
        CHECK(f.engines->pinEdits() > edits);
    }

    SECTION("a pin changed elsewhere shows on the next poll, and the readout names it")
    {
        f.engines->selectEngine("matrixvc");
        f.pollFrames();
        pins->setPin(7, 8, 0.5f);
        f.pollFrames(); // repaints; nothing to check but that it does not throw
        const auto text = grid.describe(7, 8);
        CHECK(text.contains(pins->rowName(7)));
        CHECK(text.contains(pins->columnName(8)));
        CHECK(text.endsWith("50 %"));
        CHECK(grid.describe(0, 1).endsWith("no pin"));
    }
}

TEST_CASE("The joystick pad moves both axes in one gesture each", "[gui][engineview]")
{
    EngineFixture f;
    f.view->chooseModel(indexOf(*f.engines, "matrixvc") + 1);

    auto* x = f.view->control("mvc.stick.x");
    auto* y = f.view->control("mvc.stick.y");
    REQUIRE(x != nullptr);
    REQUIRE(y != nullptr);
    REQUIRE(x->binding().isBound());
    REQUIRE(y->binding().isBound());

    juce::Component* pad = nullptr;
    for (auto* child : f.visibleAt(gui::layout::matrixvc::stick::kPanel)->getChildren())
        if (child->getTitle() == "Joystick")
            pad = child;
    REQUIRE(pad != nullptr);
    f.pollFrames();

    // Top-right corner: both axes at their maximum.
    const auto corner = pad->getLocalBounds().toFloat().getTopRight();
    pad->mouseDown(test::mouseEventAt(*pad, corner));
    pad->mouseUp(test::mouseEventAt(*pad, corner));
    CHECK_THAT(x->binding().value(), WithinAbs(1.0, 1.0e-4));
    CHECK_THAT(y->binding().value(), WithinAbs(1.0, 1.0e-4));

    // Centre: both at the middle (the stick at rest).
    const auto centre = pad->getLocalBounds().toFloat().getCentre();
    pad->mouseDown(test::mouseEventAt(*pad, centre));
    pad->mouseUp(test::mouseEventAt(*pad, centre));
    CHECK_THAT(x->binding().value(), WithinAbs(0.5, 1.0e-3));
    CHECK_THAT(y->binding().value(), WithinAbs(0.5, 1.0e-3));
}

// ------------------------------------------------------------------------------------ Sixteen Steps

namespace
{

gui::SixteenStepsView& sixteenSteps(const EngineFixture& f)
{
    auto* view = dynamic_cast<gui::SixteenStepsView*>(f.view->engineView("sixteensteps"));
    REQUIRE(view != nullptr);
    return *view;
}

/** The y at which a press in row A of @p editor draws @p semitones (row A shows +-24). */
float rowAY(const gui::StepPatternEditor& editor, float semitones)
{
    const auto cell = editor.cellBounds(0, 0);
    const auto shown = semitones / 24.0f; // -1..1 of the lane's height
    return cell.getCentreY() - shown * 0.5f * cell.getHeight();
}

} // namespace

TEST_CASE("Every Sixteen Steps parameter has exactly one control in its view", "[gui][binding][engineview]")
{
    test::EditorFixture f;

    std::map<std::string, int> bound;
    for (const auto* control : f.view->controls().controls)
        if (control->binding().isBound())
            ++bound[std::string{ control->binding().spec()->id }];

    int checked = 0;
    for (int i = 0; i < f.registry.size(); ++i)
    {
        const std::string id{ f.registry.spec(i).id };
        if (!id.starts_with("engine.sixteensteps."))
            continue;

        CAPTURE(id);
        CHECK(bound[id] == 1);
        ++checked;
    }

    CHECK(checked == 46);
}

TEST_CASE("MODEL switches to Sixteen Steps, and its page has PINS and STEPS tabs", "[gui][engineview]")
{
    EngineFixture f;
    namespace L = gui::layout;

    const auto ss = indexOf(*f.engines, "sixteensteps");
    REQUIRE(ss >= 0);
    f.view->chooseModel(ss + 1);

    CHECK(f.engines->currentEngine() == "sixteensteps");
    CHECK(f.view->action("header.model")->getButtonText() == "Sixteen Steps");
    CHECK(f.visibleAt(L::osc::kPanel) == nullptr);
    CHECK(f.visibleAt(L::sixteensteps::sources::kPanel) != nullptr); // the same box as Matrix VC's
    CHECK(f.visibleAt(L::sixteensteps::shaper::kPanel) != nullptr);
    CHECK(f.visibleAt(L::sixteensteps::sequencer::kPanel) != nullptr);
    CHECK(f.visibleAt(L::centre::kScopePanel) != nullptr); // the shell stays

    auto& view = sixteenSteps(f);
    REQUIRE(view.grid() != nullptr);
    REQUIRE(view.steps() != nullptr);

    auto* page = f.view->currentEnginePage();
    REQUIRE(page != nullptr);
    CHECK(page->isVisible());

    // It opens on the pins; the tabs swap the pins for the pattern and its switches.
    CHECK_FALSE(view.stepsShown());
    CHECK(view.grid()->isVisible());
    CHECK_FALSE(view.steps()->isVisible());
    CHECK(f.view->action("ss.page.pins")->getToggleState());
    CHECK_FALSE(f.view->control("ss.seq.direction")->isVisible());

    f.view->action("ss.page.steps")->onClick();
    CHECK(view.stepsShown());
    CHECK_FALSE(view.grid()->isVisible());
    CHECK(view.steps()->isVisible());
    CHECK(f.view->action("ss.page.steps")->getToggleState());
    CHECK_FALSE(f.view->action("ss.page.pins")->getToggleState());
    CHECK(f.view->control("ss.seq.direction")->isVisible());

    f.view->action("ss.page.pins")->onClick();
    CHECK_FALSE(view.stepsShown());
    CHECK(view.grid()->isVisible());

    // CLOSE closes the page, as Matrix VC's does.
    f.view->action("ss.page.close")->onClick();
    CHECK_FALSE(page->isVisible());
    CHECK_FALSE(f.view->action("header.engine.page")->getToggleState());
}

TEST_CASE("The step pattern draws, snaps and switches gates as undoable edits", "[gui][engineview][steps]")
{
    EngineFixture f;
    auto& view = sixteenSteps(f);
    REQUIRE(view.steps() != nullptr);
    auto& editor = *view.steps();
    auto* pattern = f.engines->steps("sixteensteps");
    REQUIRE(pattern != nullptr);
    REQUIRE(pattern->rows() == 4);
    REQUIRE(pattern->columns() == 16);

    constexpr int kA = 0;
    constexpr int kB = 1;
    constexpr int kGate = 3;
    constexpr float kSemitone = 1.0f / 48.0f;

    // Start from the default pattern: rows at 0, every gate open.
    for (int s = 0; s < 16; ++s)
    {
        for (int l = 0; l < 3; ++l)
            pattern->setPin(l, s, 0.0f);
        pattern->setPin(kGate, s, 1.0f);
    }

    auto& undo = f.view->matrix().undoManager();
    undo.clearUndoHistory();
    const auto edits = f.engines->pinEdits();

    SECTION("a stroke across row A draws semitones on every step it crosses, as one undo step")
    {
        const auto y = rowAY(editor, 7.0f);
        const auto from = juce::Point<float>{ editor.cellBounds(kA, 2).getCentreX(), y };
        const auto to = juce::Point<float>{ editor.cellBounds(kA, 6).getCentreX(), y };
        editor.mouseDown(test::mouseEventAt(editor, from));
        editor.mouseDrag(test::mouseEventAt(editor, to));
        editor.mouseUp(test::mouseEventAt(editor, to));

        for (int s = 2; s <= 6; ++s)
        {
            CAPTURE(s);
            CHECK_THAT(pattern->pin(kA, s), WithinAbs(7.0f * kSemitone, 1.0e-6));
        }
        CHECK(pattern->pin(kA, 1) == 0.0f);
        CHECK(pattern->pin(kA, 7) == 0.0f);
        CHECK(editor.describe(kA, 4).endsWith("+7 semitones"));
        CHECK(f.engines->pinEdits() > edits); // the host is told, as for pins

        REQUIRE(undo.undo());
        for (int s = 2; s <= 6; ++s)
            CHECK(pattern->pin(kA, s) == 0.0f);
        CHECK_FALSE(undo.canUndo());
    }

    SECTION("shift draws between the semitones")
    {
        const auto at = juce::Point<float>{ editor.cellBounds(kA, 0).getCentreX(), rowAY(editor, 7.4f) };
        editor.mouseDown(test::mouseEventAt(editor, at, juce::ModifierKeys::shiftModifier));
        editor.mouseUp(test::mouseEventAt(editor, at));
        const auto semitones = pattern->pin(kA, 0) / kSemitone;
        CHECK(semitones > 7.1f);
        CHECK(semitones < 7.7f);
    }

    SECTION("a press on a gate switches it, and a drag paints that state")
    {
        const auto y = editor.cellBounds(kGate, 0).getCentreY();
        editor.mouseDown(test::mouseEventAt(editor, { editor.cellBounds(kGate, 4).getCentreX(), y }));
        editor.mouseDrag(test::mouseEventAt(editor, { editor.cellBounds(kGate, 7).getCentreX(), y }));
        editor.mouseUp(test::mouseEventAt(editor, { editor.cellBounds(kGate, 7).getCentreX(), y }));

        for (int s = 4; s <= 7; ++s)
            CHECK(pattern->pin(kGate, s) == 0.0f);
        CHECK(pattern->pin(kGate, 3) == 1.0f);
        CHECK(pattern->pin(kGate, 8) == 1.0f);
        CHECK(editor.describe(kGate, 5).endsWith("rests"));

        REQUIRE(undo.undo());
        for (int s = 4; s <= 7; ++s)
            CHECK(pattern->pin(kGate, s) == 1.0f);
    }

    SECTION("a double-click resets a bar")
    {
        pattern->setPin(kB, 3, 0.5f);
        editor.mouseDoubleClick(test::mouseEventAt(editor, editor.cellBounds(kB, 3).getCentre()));
        CHECK(pattern->pin(kB, 3) == 0.0f);
    }

    SECTION("the keyboard steps row A by semitones, switches gates and resets")
    {
        CHECK(editor.keyPressed(juce::KeyPress{ juce::KeyPress::pageUpKey }));
        CHECK(editor.keyPressed(juce::KeyPress{ '+', {}, '+' }));
        CHECK_THAT(pattern->pin(kA, 0), WithinAbs(2.0f * kSemitone, 1.0e-6));
        CHECK(editor.keyPressed(juce::KeyPress{ juce::KeyPress::deleteKey }));
        CHECK(pattern->pin(kA, 0) == 0.0f);

        // The keys reach past what a drag in row A can (four octaves, not two).
        for (int i = 0; i < 40; ++i)
            static_cast<void>(editor.keyPressed(juce::KeyPress{ juce::KeyPress::pageUpKey }));
        CHECK_THAT(pattern->pin(kA, 0), WithinAbs(40.0f * kSemitone, 1.0e-5));

        CHECK(editor.keyPressed(juce::KeyPress{ juce::KeyPress::rightKey }));
        for (int i = 0; i < 5; ++i)
            static_cast<void>(editor.keyPressed(juce::KeyPress{ juce::KeyPress::downKey }));
        CHECK(editor.cursorLane() == kGate);
        CHECK(editor.cursorStep() == 1);
        CHECK(editor.keyPressed(juce::KeyPress{ juce::KeyPress::spaceKey }));
        CHECK(pattern->pin(kGate, 1) == 0.0f);
        CHECK(editor.keyPressed(juce::KeyPress{ juce::KeyPress::deleteKey }));
        CHECK(pattern->pin(kGate, 1) == 1.0f); // a gate's default is open

        CHECK_FALSE(editor.keyPressed(juce::KeyPress{ 'q', {}, 'q' }));
    }

    SECTION("steps past LENGTH are marked, following the knob")
    {
        f.engines->selectEngine("sixteensteps");
        auto* length = f.view->control("ss.seq.length");
        REQUIRE(length != nullptr);
        REQUIRE(length->binding().isBound());
        length->binding().setAsGesture(7.0f / 15.0f); // 8 steps of 1..16
        f.pollFrames();
        CHECK(editor.activeLength() == 8);
        CHECK(editor.describe(kA, 10).endsWith("(past the length)"));
        CHECK_FALSE(editor.describe(kA, 7).contains("past"));
    }
}
