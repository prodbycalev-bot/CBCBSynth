#pragma once

#include "Panel.h"

#include <functional>
#include <vector>

namespace relic::gui
{

/** The engine page: Dream80's controls that the shared panels have no place for (RELIC-045).

    The second layer, the ring modulator, the high-pass, pulse width, the filter envelope's amount
    and levels, velocity, pressure, the mod wheel's vibrato, the ribbon and glissando. It opens over
    the centre frame from the header's ENGINE button and closes from there or from its own CLOSE
    button; its controls are bound and polled whether it is open or not, like every other control.
    TODO(phase-8): one page per engine, chosen with MODEL (RELIC-028).
*/
class EnginePage final : public Panel
{
public:
    /** @param onClose    run by the page's CLOSE button; MainView hides the page and unlights the
                          header button.
        @param available  false without an engine: the page cannot open, and CLOSE is disabled
                          with the header's ENGINE button. */
    EnginePage(ControlSet& set, std::function<void()> onClose, bool available);

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    struct Group
    {
        juce::String name;
        int row = 0;
        int firstX = 0;                           ///< centre of the group's first control
        int lastX = 0;                            ///< centre of its last
        const juce::Component* control = nullptr; ///< a control of the group, to fade with
    };

    std::vector<Group> groups;
    const juce::Component* waveSwitch = nullptr;
};

} // namespace relic::gui
