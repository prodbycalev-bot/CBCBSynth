#include "MainView.h"

#include "display/ModViews.h"
#include "panels/CentrePanels.h"
#include "panels/EffectPanels.h"
#include "panels/EnginePage.h"
#include "panels/HeaderBar.h"
#include "panels/PresetBrowser.h"
#include "panels/SynthPanels.h"
#include "theme/Layout.h"
#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace L = layout;

namespace
{

/** A route made from a knob's "Modulate with" menu starts at a quarter of the range: enough to
    hear at once, small enough not to throw the sound across its range. */
constexpr float kNewRouteAmount = 0.25f;

} // namespace

MainView::MainView(ParameterAccess* parameters,
                   AudioTap* tap,
                   const Options& options,
                   ModulationAccess* modulation,
                   PresetAccess* presets,
                   EffectSlotAccess* effectSlots,
                   EngineAccess* engines)
    : matrixModel(modulation, parameters)
    , presetAccess(presets)
    , engineAccess(engines)
{
    setLookAndFeel(&lookAndFeel);
    setSize(L::kWidth, L::kHeight);
    setTitle("Relic");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);

    const auto add = [this](auto section) -> auto&
    {
        auto& ref = *section;
        addAndMakeVisible(ref);
        sections.push_back(std::move(section));
        return ref;
    };

    // Back to front: the centre frame first, so the displays sit on it.
    add(std::make_unique<CentreFrame>());
    PresetActions actions;
    if (presetAccess != nullptr)
    {
        actions.previous = [this] { stepPreset(-1); };
        actions.next = [this] { stepPreset(1); };
        actions.browse = [this]
        {
            if (browser->isVisible())
                browser->close(true);
            else
                browser->open();
        };
        actions.favourite = [this] { toggleFavourite(); };
        actions.save = [this] { openSaveDialog(false); };
        actions.copy = [this] { openSaveDialog(true); };
        actions.remove = [this] { deleteCurrentPreset(); };
    }
    // MODEL is a menu only when there are engines to choose between.
    std::function<void()> chooseEngine;
    if (engineAccess != nullptr && engineAccess->engines().size() > 1)
        chooseEngine = [this]
        {
            if (header == nullptr)
                return;

            const juce::Component::SafePointer<MainView> self(this);
            modelMenu().showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&header->modelButton()),
                                      [self](int result)
                                      {
                                          if (self != nullptr && result > 0)
                                              self->chooseModel(result);
                                      });
        };
    const auto startName = [&]
    {
        if (engineAccess == nullptr)
            return options.engineName;
        const auto current = engineAccess->currentEngine();
        for (const auto& e : engineAccess->engines())
            if (e.id == current)
                return e.name;
        return options.engineName;
    }();
    header = &add(std::make_unique<HeaderBar>(
        controlSet,
        options.dimUnbound,
        startName,
        actions,
        [this]
        {
            const auto* current = currentEnginePage();
            showEnginePage(current != nullptr && !current->isVisible());
        },
        std::move(chooseEngine)));
    leftColumn.push_back(&add(std::make_unique<OscillatorPanel>(controlSet)));
    leftColumn.push_back(&add(std::make_unique<LfoPanel>(controlSet)));
    add(std::make_unique<VoicePanel>(controlSet));
    scopePanel = &add(std::make_unique<ScopePanel>(controlSet));
    filterDisplay = &add(std::make_unique<FilterDisplayPanel>(controlSet));
    filterDisplayRegion = filterDisplay;
    add(std::make_unique<ModGraphPanel>(controlSet, matrixModel, options.dimUnbound));
    rightColumn.push_back(&add(std::make_unique<FilterPanel>(controlSet)));
    rightColumn.push_back(&add(std::make_unique<EnvelopePanel>(controlSet)));
    add(std::make_unique<ModListPanel>(controlSet, matrixModel, options.dimUnbound));
    add(std::make_unique<ChainPanel>(controlSet, options.dimUnbound));
    effectPanels.push_back(&add(std::make_unique<EffectPanel>(controlSet, EffectPanel::Kind::Chorus)));
    effectPanels.push_back(&add(std::make_unique<EffectPanel>(controlSet, EffectPanel::Kind::Delay)));
    effectPanels.push_back(&add(std::make_unique<EffectPanel>(controlSet, EffectPanel::Kind::Reverb)));

    // The engine page last, so it covers the centre displays while open. It is built with or
    // without an engine so every control exists for the tests and the review document; without
    // one its button is disabled and it never opens.
    {
        auto engine = std::make_unique<EnginePage>(
            controlSet, [this] { showEnginePage(false); }, options.engineName.isNotEmpty());
        page = engine.get();
        addChildComponent(*engine);
        sections.push_back(std::move(engine));
    }

    // Every engine view the build has, built whether or not its engine is selected so that each
    // control exists for binding, the tests and the review document. Hidden until shown.
    for (const auto id : EngineViewRegistry::ids())
    {
        ViewEntry entry;
        entry.engineId = juce::String{ std::string{ id } };
        entry.view = EngineViewRegistry::create(id);
        if (entry.view == nullptr)
            continue;

        EngineViewContext context{
            .controls = controlSet,
            .engineId = entry.engineId,
            .pins = engineAccess != nullptr ? engineAccess->pins(entry.engineId) : nullptr,
            .steps = engineAccess != nullptr ? engineAccess->steps(entry.engineId) : nullptr,
            .undo = &matrixModel.undoManager(),
            // A view's page opens only for a selected engine, so
            // without engines its CLOSE is as unavailable as the page.
            .closePage = engineAccess != nullptr ? std::function<void()>{ [this] { showEnginePage(false); } }
                                                 : std::function<void()>{},
            .dimUnbound = options.dimUnbound
        };
        entry.panels = entry.view->build(context);
        entry.page = entry.view->takePage();

        for (auto& panel : entry.panels)
            addChildComponent(*panel);
        if (entry.page != nullptr)
            addChildComponent(*entry.page);

        views.push_back(std::move(entry));
    }

    for (auto* c : controlSet.controls)
        c->connect(parameters, options.dimUnbound);

    // After connecting: following a slot's effect re-presents controls that are bound.
    for (auto* fx : effectPanels)
        fx->attach(effectSlots, effectSlots != nullptr ? &matrixModel.undoManager() : nullptr);

    scopePanel->scope().setTap(tap);
    filterDisplay->refresh();
    for (auto* fx : effectPanels)
        fx->refresh();

    addChildComponent(popup);
    matrixModel.addChangeListener(this);

    if (presetAccess != nullptr)
    {
        browser = std::make_unique<PresetBrowser>(*presetAccess);
        browser->setBounds(L::browser::kBox.rect());
        browser->onClosed = [this] { syncPreset(); };
        addChildComponent(*browser);
    }
    syncPreset();

    if (engineAccess != nullptr)
    {
        engineVersionShown = engineAccess->version();
        showEngine(engineAccess->currentEngine());
    }

    if (options.startTimer)
        startTimerHz(t::motion::kDisplayHz);
}

MainView::~MainView()
{
    dialog.reset();
    browser.reset();
    matrixModel.removeChangeListener(this);
    stopTimer();
    setLookAndFeel(nullptr);
}

const MainView::ViewEntry* MainView::entryFor(const juce::String& engineId) const noexcept
{
    for (const auto& entry : views)
        if (entry.engineId == engineId)
            return &entry;

    return nullptr;
}

EngineView* MainView::engineView(const juce::String& engineId) const noexcept
{
    const auto* entry = entryFor(engineId);
    return entry != nullptr ? entry->view.get() : nullptr;
}

juce::Component* MainView::currentEnginePage() const noexcept
{
    if (const auto* entry = entryFor(engineShown))
        return entry->page.get();

    return page;
}

void MainView::showEnginePage(bool open)
{
    auto* current = currentEnginePage();

    // Only one page is ever open: the shown engine's.
    if (page != nullptr && page != current)
        page->setVisible(false);
    for (const auto& entry : views)
        if (entry.page != nullptr && entry.page.get() != current)
            entry.page->setVisible(false);

    if (current != nullptr)
        current->setVisible(open);
    header->showEnginePage(current != nullptr && open);
}

void MainView::showEngine(const juce::String& engineId)
{
    engineShown = engineId;
    const auto* shown = entryFor(engineId);
    const auto regions = shown != nullptr ? shown->view->regions() : 0u;

    for (auto* c : leftColumn)
        c->setVisible((regions & EngineView::kLeftColumn) == 0u);
    for (auto* c : rightColumn)
        c->setVisible((regions & EngineView::kRightColumn) == 0u);
    filterDisplayRegion->setVisible((regions & EngineView::kFilterDisplay) == 0u);

    for (const auto& entry : views)
        for (const auto& panel : entry.panels)
            panel->setVisible(&entry == shown);

    showEnginePage(false);

    juce::String name;
    if (engineAccess != nullptr)
        for (const auto& e : engineAccess->engines())
            if (e.id == engineId)
                name = e.name;
    header->showEngine(name);
}

juce::PopupMenu MainView::modelMenu() const
{
    juce::PopupMenu menu;
    if (engineAccess == nullptr)
        return menu;

    const auto current = engineAccess->currentEngine();
    const auto all = engineAccess->engines();
    for (std::size_t i = 0; i < all.size(); ++i)
        menu.addItem(static_cast<int>(i) + 1, all[i].name, true, all[i].id == current);

    return menu;
}

void MainView::chooseModel(int itemId)
{
    if (engineAccess == nullptr)
        return;

    const auto all = engineAccess->engines();
    if (itemId < 1 || itemId > static_cast<int>(all.size()))
        return;

    const auto& chosen = all[static_cast<std::size_t>(itemId - 1)];
    if (chosen.id == engineAccess->currentEngine())
        return;

    engineAccess->selectEngine(chosen.id);
    engineVersionShown = engineAccess->version();
    showEngine(chosen.id);

    // An engine with its own page (a modular engine's pins) opens on it: that is where its sound
    // is made, and nothing else on the canvas shows it.
    if (const auto* entry = entryFor(chosen.id); entry != nullptr && entry->page != nullptr)
        showEnginePage(true);
}

BindableControl* MainView::control(std::string_view key) const noexcept
{
    for (auto* c : controlSet.controls)
        if (c->binding().definition().key == key)
            return c;

    return nullptr;
}

void MainView::tick()
{
    scopePanel->scope().update();

    if (++frame % t::motion::kPollDivider != 0)
        return;

    for (auto* c : controlSet.controls)
        c->pollParameter();

    matrixModel.poll();
    syncPreset();

    // A preset or a state load can change the engine behind the editor's back.
    if (engineAccess != nullptr && engineAccess->version() != engineVersionShown)
    {
        engineVersionShown = engineAccess->version();
        if (const auto current = engineAccess->currentEngine(); current != engineShown)
            showEngine(current);
    }
    if (const auto* entry = entryFor(engineShown))
        entry->view->poll();
    filterDisplay->refresh();
    for (auto* fx : effectPanels)
        fx->refresh();
}

juce::Button* MainView::action(std::string_view key) const noexcept
{
    for (const auto& [k, button] : controlSet.liveActions)
        if (k == juce::String{ std::string{ key } })
            return button;

    return nullptr;
}

juce::String MainView::presetFieldText() const
{
    return header->presetText();
}

void MainView::syncPreset()
{
    if (presetAccess == nullptr)
    {
        header->showPreset("Init", false, false, false);
        return;
    }

    const auto version = presetAccess->version();
    if (version == presetVersionShown)
        return;
    presetVersionShown = version;

    const auto key = presetAccess->currentKey();
    bool favourite = false;
    bool user = false;

    for (const auto& p : presetAccess->presets())
        if (p.key == key)
        {
            favourite = p.favourite;
            user = !p.factory;
            break;
        }

    header->showPreset(presetAccess->currentName(), favourite, key.isNotEmpty(), user);

    if (browser != nullptr && browser->isVisible())
        browser->refresh();
}

void MainView::stepPreset(int direction)
{
    if (presetAccess == nullptr)
        return;

    const auto list = presetAccess->presets();
    if (list.empty())
        return;

    // From the current preset, or from either end when the sound is not one in the library.
    const auto count = static_cast<int>(list.size());
    const auto key = presetAccess->currentKey();
    int index = -1;
    for (int i = 0; i < count; ++i)
        if (list[static_cast<std::size_t>(i)].key == key)
            index = i;

    // From Init, forward starts at the first preset and back at the last.
    const auto fromNone = direction > 0 ? 0 : count - 1;
    const auto next = index < 0 ? fromNone : (index + direction + count) % count;
    juce::String error;
    if (!presetAccess->load(list[static_cast<std::size_t>(next)].key, error))
        showMessage("Could not load the preset", error);

    syncPreset();
}

void MainView::toggleFavourite()
{
    if (presetAccess == nullptr || presetAccess->currentKey().isEmpty())
        return;

    const auto key = presetAccess->currentKey();
    bool favourite = false;
    for (const auto& p : presetAccess->presets())
        if (p.key == key)
            favourite = p.favourite;

    presetAccess->setFavourite(key, !favourite);
    syncPreset();
}

void MainView::deleteCurrentPreset()
{
    if (presetAccess == nullptr)
        return;

    const auto key = presetAccess->currentKey();
    const auto name = presetAccess->currentName();

    auto options =
        juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::WarningIcon,
                                                     "Delete preset",
                                                     "Delete \"" + name + "\"? The file is removed.",
                                                     "Delete",
                                                     "Cancel",
                                                     this);
    juce::AlertWindow::showAsync(options,
                                 [this, key](int result)
                                 {
                                     if (result != 1)
                                         return;
                                     juce::String error;
                                     if (!presetAccess->remove(key, error))
                                         showMessage("Could not delete the preset", error);
                                     syncPreset();
                                 });
}

bool MainView::savePresetAs(const juce::String& name, const juce::String& category, bool overwrite)
{
    if (presetAccess == nullptr || name.trim().isEmpty())
        return false;

    juce::String error;
    if (!presetAccess->save(name.trim(), category.trim(), overwrite, error))
    {
        showMessage("Could not save the preset", error);
        return false;
    }

    syncPreset();
    return true;
}

void MainView::openSaveDialog(bool asCopy)
{
    if (presetAccess == nullptr)
        return;

    const auto current = presetAccess->currentName();
    const auto saveName = current == "Init" ? juce::String{ "New Preset" } : current;
    const auto suggested = asCopy ? current + " copy" : saveName;

    dialog = std::make_unique<juce::AlertWindow>(asCopy ? "Save a copy" : "Save preset",
                                                 "Saved to your user presets.",
                                                 juce::MessageBoxIconType::NoIcon,
                                                 this);
    dialog->addTextEditor("name", suggested, "Name");
    dialog->addTextEditor("category", presetAccess->currentCategory(), "Category");
    dialog->addButton("Save", 1, juce::KeyPress{ juce::KeyPress::returnKey });
    dialog->addButton("Cancel", 0, juce::KeyPress{ juce::KeyPress::escapeKey });

    dialog->enterModalState(true,
                            juce::ModalCallbackFunction::create(
                                [this](int result)
                                {
                                    if (result != 1 || dialog == nullptr)
                                        return;

                                    const auto name = dialog->getTextEditorContents("name").trim();
                                    const auto category = dialog->getTextEditorContents("category").trim();

                                    if (name.isEmpty())
                                        return;

                                    if (!presetAccess->userPresetExists(name))
                                    {
                                        (void)savePresetAs(name, category, false);
                                        return;
                                    }

                                    auto confirm = juce::MessageBoxOptions::makeOptionsOkCancel(
                                        juce::MessageBoxIconType::QuestionIcon,
                                        "Replace preset",
                                        "A user preset called \"" + name + "\" exists. Replace it?",
                                        "Replace",
                                        "Cancel",
                                        this);
                                    juce::AlertWindow::showAsync(confirm,
                                                                 [this, name, category](int answer)
                                                                 {
                                                                     if (answer == 1)
                                                                         (void)savePresetAs(
                                                                             name, category, true);
                                                                 });
                                }),
                            false);
}

void MainView::showMessage(const juce::String& title, const juce::String& text)
{
    juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                     juce::MessageBoxIconType::WarningIcon, title, text, "OK", this),
                                 nullptr);
}

void MainView::showValue(juce::Component& source, const juce::String& text)
{
    popupOwner = &source;
    popup.show(getLocalArea(&source, source.getLocalBounds()), text);
}

void MainView::hideValue(juce::Component& source)
{
    if (popupOwner == &source)
    {
        popup.setVisible(false);
        popupOwner = nullptr;
    }
}

void MainView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    // The knobs draw their modulation rings from the matrix.
    for (auto* c : controlSet.controls)
    {
        if (dynamic_cast<RotaryKnob*>(c) != nullptr)
            c->repaint();
    }
}

float MainView::modulationDepth(std::string_view parameterId) const
{
    return matrixModel.depthInto(parameterId);
}

juce::PopupMenu MainView::modulationMenu(std::string_view parameterId)
{
    juce::PopupMenu menu;
    auto& model = matrixModel;
    const auto id = std::string{ parameterId };

    menu.addSectionHeader("Modulate " + model.destinationName(parameterId) + " with");

    const auto full = model.rows().size() >= static_cast<std::size_t>(kNumModSlots);
    juce::PopupMenu sources;
    addModSourceChoices(sources,
                        ModSource::None,
                        [&model, id](ModSource s) { (void)model.addRoute(s, id, kNewRouteAmount); });

    if (full)
        menu.addItem("All 32 slots are in use", false, false, nullptr);
    else
        menu.addSubMenu("Modulate with", sources);

    // The routes already into this parameter, each removable.
    bool first = true;

    for (const auto s : model.rows())
    {
        const auto& r = model.slot(s);

        if (r.destination != parameterId)
            continue;

        if (first)
        {
            menu.addSeparator();
            first = false;
        }

        const auto amount = model.amount(s);
        menu.addItem("Remove slot " + juce::String(s + 1) + ": " + ModMatrixModel::sourceName(r.source) +
                         " (" + (amount >= 0.0f ? "+" : "") +
                         juce::String(juce::roundToInt(amount * 100.0f)) + " %)",
                     true,
                     false,
                     [&model, s] { model.clearSlot(s); });
    }

    return menu;
}

void MainView::showModulationMenu(juce::Component& source, std::string_view parameterId)
{
    if (!matrixModel.isLive())
        return;

    modulationMenu(parameterId).showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&source));
}

bool MainView::keyPressed(const juce::KeyPress& key)
{
    const auto command = key.getModifiers().isCommandDown();
    const auto code = key.getKeyCode();

    if (command && (code == 'Z' || code == 'z'))
        return key.getModifiers().isShiftDown() ? matrixModel.redo() : matrixModel.undo();

    if (command && (code == 'Y' || code == 'y'))
        return matrixModel.redo();

    return false;
}

void MainView::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll(t::c(t::colour::kBgOuter));

    // Chrome rails down both edges, lit from the front: the reference's pink-tinted metal frame.
    const auto rail = [&](float x)
    {
        const juce::Rectangle<float> r{
            x, 0.0f, static_cast<float>(L::kRailWidth), static_cast<float>(L::kRailBottom)
        };
        juce::ColourGradient metal{
            t::c(t::colour::kAccentDeep), r.getTopLeft(), t::c(t::colour::kAccentDeep), r.getTopRight(), false
        };
        metal.addColour(0.5, t::c(t::colour::kRailHighlight));
        g.setGradientFill(metal);
        g.fillRoundedRectangle(r, static_cast<float>(L::kRailWidth) * 0.5f);
    };
    rail(0.0f);
    rail(bounds.getWidth() - static_cast<float>(L::kRailWidth));
}

} // namespace relic::gui
