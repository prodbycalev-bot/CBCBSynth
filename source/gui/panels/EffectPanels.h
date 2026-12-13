#pragma once

#include "Panel.h"
#include "display/EffectScreens.h"

namespace relic::gui
{

/** EFFECTS: the chain order indicator CH -> DLY -> REV. */
class ChainPanel final : public Panel
{
public:
    ChainPanel(ControlSet& set, bool dim);

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    const juce::Component* firstChip = nullptr; ///< the CHAIN caption and arrows follow the chips
};

/** One effect: on/off LED and title, type dropdown, knobs and a small screen. */
class EffectPanel final : public Panel
{
public:
    enum class Kind
    {
        Chorus,
        Delay,
        Reverb
    };

    EffectPanel(ControlSet& set, Kind kind);

    /** Redraws the screen from the controls, faded as far as they are: a screen describing an
        effect that has no parameters behind it must not look live. */
    void refresh()
    {
        screen->setAlpha(knobs.front()->getAlpha());
        screen->refresh();
    }

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    Kind kind;
    juce::String title;
    int titleRuleFrom = 0;
    int typeLeft = 0;
    const juce::Component* syncLed = nullptr;
    std::vector<RotaryKnob*> knobs;
    EffectScreen* screen = nullptr;
};

} // namespace relic::gui
