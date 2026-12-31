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
    and next, the name that opens the browser, favourite, save, save a copy and delete. MODEL names
    the one engine; A/B needs the compare snapshots (Phase 5) and power a bypass the project has
    not defined, so those are built and placed, disabled, and listed in
    docs/GUI_PARAMETER_REVIEW.md.
*/
class HeaderBar final : public Panel
{
public:
    /** @param toggleEnginePage  run by the ENGINE button, which opens and closes the engine page;
                                 empty when there is no engine, and the button is then disabled. */
    HeaderBar(ControlSet& set,
              bool dim,
              const juce::String& engineName,
              const PresetActions& actions,
              std::function<void()> toggleEnginePage = {});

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
    bool presetsLive = false;
};

} // namespace relic::gui
