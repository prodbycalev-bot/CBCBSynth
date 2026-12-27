#pragma once

#include "Panel.h"

namespace relic::gui
{

/** The header: logo plate, MODEL and PRESET selectors, preset actions, A/B compare and power.

    None of these is a parameter. MODEL lists registered engines (none until Phase 4), PRESET and
    its actions need the preset system (Phase 7), A/B needs the undo/compare snapshots (Phase 5)
    and power needs a bypass the project has not defined. Each is built and placed, disabled, and
    listed in docs/GUI_PARAMETER_REVIEW.md.
*/
class HeaderBar final : public Panel
{
public:
    HeaderBar(ControlSet& set, bool dim, const juce::String& engineName);

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    LogoView logo;
};

} // namespace relic::gui
