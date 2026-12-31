#pragma once

#include "EngineView.h"
#include "binding/EffectSlotAccess.h"
#include "binding/EngineAccess.h"
#include "binding/ModulationAccess.h"
#include "binding/ParameterAccess.h"
#include "binding/PresetAccess.h"
#include "components/BindableControl.h"
#include "components/Widgets.h"
#include "display/AudioTap.h"
#include "display/ModMatrixModel.h"
#include "panels/Panel.h"
#include "theme/RelicLookAndFeel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace relic::gui
{

class ScopePanel;
class FilterDisplayPanel;
class EffectPanel;
class HeaderBar;
class PresetBrowser;
class EnginePage;

/** The whole editor at its 1200 x 760 base size (ADR-015). The plugin's editor scales it with a
    transform; nothing in here knows about the processor.

    What it touches of the plugin is exactly six interfaces: ParameterAccess, to bind controls to
    parameters, AudioTap, to feed the displays from the audio thread's lock-free FIFO (handoff,
    "Architecture notes"), ModulationAccess, the mod matrix's routing (ADR-026), PresetAccess,
    the preset library (ADR-028), EffectSlotAccess, which effect each FX slot holds, and
    EngineAccess, which engine plays and its pins (ADR-034). Any may be null, which is how the
    tests and the snapshot tool build it.

    Every registered engine view (EngineViewRegistry) is built once, its controls bound with the
    rest, and shown while its engine is selected, in place of the built-in panels for the regions
    it takes (ADR-034). The built-in panels are Dream80's, and show for an engine with no view.
*/
class MainView final : public juce::Component,
                       public ValuePopupHost,
                       public ModulationHost,
                       private juce::Timer,
                       private juce::ChangeListener
{
public:
    struct Options
    {
        /** Fade controls that have no parameter (always true in the plugin; the snapshot tool
            turns it off to compare geometry with the reference image). */
        bool dimUnbound = true;

        /** Start the display/poll timer. Tests drive tick() by hand instead. */
        bool startTimer = true;

        /** The active engine's display name, for the MODEL field when there is no EngineAccess.
            Empty when there is none. The plugin passes it in, so the GUI never depends on engine
            code (ADR-018). */
        juce::String engineName;
    };

    MainView(ParameterAccess* parameters,
             AudioTap* tap,
             const Options& options,
             ModulationAccess* modulation = nullptr,
             PresetAccess* presets = nullptr,
             EffectSlotAccess* effectSlots = nullptr,
             EngineAccess* engines = nullptr);
    ~MainView() override;

    void paint(juce::Graphics& g) override;

    // ValuePopupHost
    void showValue(juce::Component& source, const juce::String& text) override;
    void hideValue(juce::Component& source) override;

    // ModulationHost
    [[nodiscard]] float modulationDepth(std::string_view parameterId) const override;
    void showModulationMenu(juce::Component& source, std::string_view parameterId) override;

    /** The "Modulate with" menu for @p parameterId, built here so tests can read and trigger it. */
    [[nodiscard]] juce::PopupMenu modulationMenu(std::string_view parameterId);

    /** Cmd/Ctrl+Z and Shift+Cmd/Ctrl+Z (or Ctrl+Y) undo and redo matrix edits. */
    bool keyPressed(const juce::KeyPress& key) override;

    /** One display frame: pull audio, and on every tokens::motion::kPollDivider-th frame poll the
        parameters. Public so tests can run frames without a message loop. */
    void tick();

    [[nodiscard]] const ControlSet& controls() const noexcept { return controlSet; }

    [[nodiscard]] ModMatrixModel& matrix() noexcept { return matrixModel; }

    /** The control with this key, or null. */
    [[nodiscard]] BindableControl* control(std::string_view key) const noexcept;

    /** The header button with this action key (header.preset.save...), or null. */
    [[nodiscard]] juce::Button* action(std::string_view key) const noexcept;

    /** Opens or closes the selected engine's page (the header's ENGINE button): its view's page,
        or the built-in engine page for an engine with no view. */
    void showEnginePage(bool open);

    /** The built-in (Dream80) engine page. */
    [[nodiscard]] EnginePage* enginePage() const noexcept { return page; }

    /** The page the ENGINE button opens for the engine shown now; null when there is none. */
    [[nodiscard]] juce::Component* currentEnginePage() const noexcept;

    /** The engine whose panels are shown (empty without an EngineAccess). */
    [[nodiscard]] const juce::String& shownEngine() const noexcept { return engineShown; }

    /** The view built for @p engineId, or null when the engine has none. */
    [[nodiscard]] EngineView* engineView(const juce::String& engineId) const noexcept;

    /** The MODEL menu, built here so tests can read and trigger it. Item ids are 1 + the index
        into EngineAccess::engines(). */
    [[nodiscard]] juce::PopupMenu modelMenu() const;

    /** What choosing MODEL menu item @p itemId does: select that engine, show its panels and,
        when its view has a page, open it. */
    void chooseModel(int itemId);

    /** The preset browser, or null without a PresetAccess. */
    [[nodiscard]] PresetBrowser* presetBrowser() const noexcept { return browser.get(); }

    /** The header's preset field text. */
    [[nodiscard]] juce::String presetFieldText() const;

    /** Preset actions, as the header's buttons run them; public for the tests. */
    void stepPreset(int direction);
    void toggleFavourite();
    void deleteCurrentPreset();

    /** Saves under @p name and @p category, asking first in a dialog when it would replace an
        existing user preset unless @p overwrite. Returns false when nothing was saved. */
    bool savePresetAs(const juce::String& name, const juce::String& category, bool overwrite);

private:
    void timerCallback() override { tick(); }

    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    void syncPreset();
    void showEngine(const juce::String& engineId);

    /** One engine's view, its panels and its page. */
    struct ViewEntry
    {
        juce::String engineId;
        std::unique_ptr<EngineView> view;
        std::vector<std::unique_ptr<juce::Component>> panels;
        std::unique_ptr<juce::Component> page;
    };

    [[nodiscard]] const ViewEntry* entryFor(const juce::String& engineId) const noexcept;
    void openSaveDialog(bool asCopy);
    void showMessage(const juce::String& title, const juce::String& text);

    RelicLookAndFeel lookAndFeel;
    ControlSet controlSet;
    ModMatrixModel matrixModel;
    std::vector<std::unique_ptr<juce::Component>> sections;
    ScopePanel* scopePanel = nullptr;
    FilterDisplayPanel* filterDisplay = nullptr;
    std::vector<EffectPanel*> effectPanels;
    ValuePopup popup;
    juce::Component* popupOwner = nullptr;
    int frame = 0;

    PresetAccess* presetAccess = nullptr;
    HeaderBar* header = nullptr;
    EnginePage* page = nullptr;

    EngineAccess* engineAccess = nullptr;
    std::vector<ViewEntry> views;
    // The built-in panels each engine view region replaces (EngineView::Region).
    std::vector<juce::Component*> leftColumn;
    std::vector<juce::Component*> rightColumn;
    juce::Component* filterDisplayRegion = nullptr;
    juce::String engineShown;
    std::uint64_t engineVersionShown = ~std::uint64_t{ 0 };
    std::unique_ptr<PresetBrowser> browser;
    std::unique_ptr<juce::AlertWindow> dialog;
    std::uint64_t presetVersionShown = ~std::uint64_t{ 0 };
};

} // namespace relic::gui
