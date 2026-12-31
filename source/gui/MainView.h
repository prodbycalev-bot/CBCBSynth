#pragma once

#include "binding/EffectSlotAccess.h"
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

    What it touches of the plugin is exactly five interfaces: ParameterAccess, to bind controls to
    parameters, AudioTap, to feed the displays from the audio thread's lock-free FIFO (handoff,
    "Architecture notes"), ModulationAccess, the mod matrix's routing (ADR-026), PresetAccess,
    the preset library (ADR-028), and EffectSlotAccess, which effect each FX slot holds. Any may
    be null, which is how the tests and the snapshot tool build it.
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

        /** The active engine's display name, for the MODEL field. Empty when there is none. The
            plugin passes it in, so the GUI never depends on engine code (ADR-018).
            TODO(phase-8): MODEL becomes a selector once a second engine exists. RELIC-028. */
        juce::String engineName;
    };

    MainView(ParameterAccess* parameters,
             AudioTap* tap,
             const Options& options,
             ModulationAccess* modulation = nullptr,
             PresetAccess* presets = nullptr,
             EffectSlotAccess* effectSlots = nullptr);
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

    /** Opens or closes the engine page (the header's ENGINE button). */
    void showEnginePage(bool open);

    /** The engine page; null when there is no engine. */
    [[nodiscard]] EnginePage* enginePage() const noexcept { return page; }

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
    std::unique_ptr<PresetBrowser> browser;
    std::unique_ptr<juce::AlertWindow> dialog;
    std::uint64_t presetVersionShown = ~std::uint64_t{ 0 };
};

} // namespace relic::gui
