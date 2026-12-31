#pragma once

#include "Panel.h"

#include <functional>

namespace relic::gui
{

/** What the header's preset controls do; MainView supplies them. Any left empty is unavailable. */
struct PresetActions
{
    std::function<void()> previous;
    std::function<void()> next;
    std::function<void()> browse;
    std::function<void()> favourite;
    std::function<void()> save;
    std::function<void()> copy;
    std::function<void()> remove;
};

/** The header: logo plate, MODEL and PRESET selectors, preset actions, A/B compare and power.

    The preset field and its actions work once the editor has a preset library (Phase 7): previous
    and next, the name that opens the browser, favourite, save, save a copy and delete. MODEL
    opens the menu of engines (ADR-034). A/B needs the compare snapshots (Phase 5) and power a
    bypass the project has not defined, so those are built and placed, disabled, and listed in
    docs/GUI_PARAMETER_REVIEW.md.
*/
class HeaderBar final : public Panel
{
public:
    /** @param toggleEnginePage  run by the ENGINE button, which opens and closes the engine page;
                                 empty when there is no engine, and the button is then disabled.
        @param chooseModel       run by MODEL, which opens the menu of engines; empty when there is
                                 nothing to choose from, and MODEL then only names the engine. */
    HeaderBar(ControlSet& set,
              bool dim,
              const juce::String& engineName,
              const PresetActions& actions,
              std::function<void()> toggleEnginePage = {},
              std::function<void()> chooseModel = {});

    /** Names the selected engine in MODEL and in the ENGINE button's tooltip. */
    void showEngine(const juce::String& name);

    /** MODEL, to place the engine menu under it. */
    [[nodiscard]] juce::Component& modelButton() noexcept { return *model; }

    /** Lights the ENGINE button while the engine page is open. */
    void showEnginePage(bool open);

    /** Shows the current preset: its name in the field, the star lit for a favourite, delete only
        for a user preset, favourite only for one in the library. */
    void showPreset(const juce::String& name, bool favourite, bool inLibrary, bool userPreset);

    [[nodiscard]] juce::String presetText() const;

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    LogoView logo;
    juce::Button* browser = nullptr;
    juce::Button* favourite = nullptr;
    juce::Button* remove = nullptr;
    juce::Button* enginePage = nullptr;
    juce::Button* model = nullptr;
    bool presetsLive = false;
};

} // namespace relic::gui
