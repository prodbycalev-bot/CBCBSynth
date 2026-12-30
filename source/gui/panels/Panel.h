#pragma once

#include "components/BindableControl.h"
#include "components/RotaryKnob.h"
#include "components/Switches.h"
#include "components/Widgets.h"
#include "theme/Layout.h"

#include <functional>
#include <memory>
#include <vector>

namespace relic::gui
{

/** Every control and action in the editor, collected as panels build them, so the root view can
    bind, poll and test them without knowing which panel owns what. */
struct ControlSet
{
    std::vector<BindableControl*> controls;

    /** Buttons for actions whose features do not exist yet (presets, A/B), by key. They are
        disabled; docs/GUI_PARAMETER_REVIEW.md lists each. */
    std::vector<std::pair<juce::String, juce::Component*>> actions;

    /** Buttons that act on something other than a parameter (the matrix's +, CLEAR...), by key.
        Enabled when what they act on exists; docs/GUI_PARAMETER_REVIEW.md lists each. */
    std::vector<std::pair<juce::String, juce::Button*>> liveActions;

    /** Menus that choose state other than a parameter (an FX slot's effect), by key. Enabled when
        what they choose exists; docs/GUI_PARAMETER_REVIEW.md lists each. */
    std::vector<std::pair<juce::String, juce::ComboBox*>> stateMenus;
};

/** A section of the editor at a fixed place on the canvas. Owns its controls and positions them
    from Layout.h, converting the absolute reference coordinates into its own space. */
class Panel : public juce::Component
{
public:
    /** @param title   drawn centred at @p titleY (absolute) on a standard plate; empty for none
        @param plate   false for sections that draw their own background (the centre displays) */
    Panel(layout::Box box, juce::String title = {}, int titleY = 0, bool plate = true);

    void paint(juce::Graphics& g) override;

    [[nodiscard]] const layout::Box& box() const noexcept { return area; }

protected:
    /** Paints anything static the panel adds over its plate (labels, rules, label plates). */
    virtual void paintDecorations(juce::Graphics&) {}

    RotaryKnob& knob(ControlSet& set, const ControlDef& def, KnobLook look, layout::Pt centre, int captionY);
    LedToggle& led(ControlSet& set, const ControlDef& def, layout::Pt centre, bool captionAbove);
    LeverSwitch& lever(ControlSet& set,
                       const ControlDef& def,
                       std::vector<LeverSwitch::Position> positions,
                       LeverSwitch::Orientation orientation,
                       layout::Box slot);
    ChoiceBox& choice(ControlSet& set,
                      const ControlDef& def,
                      const juce::String& placeholder,
                      layout::Box where,
                      TextStyle style = TextStyle::Control);
    SegmentedControl&
    segmented(ControlSet& set, std::unique_ptr<SegmentedControl> control, layout::Box where);

    /** A disabled action button (see ControlSet::actions). */
    template<typename ButtonType, typename... Args>
    ButtonType& action(ControlSet& set, const juce::String& key, layout::Box where, Args&&... args)
    {
        auto button = std::make_unique<ButtonType>(std::forward<Args>(args)...);
        button->setComponentID(key);
        button->setBounds(where.in(area));
        markUnavailable(*button);
        addAndMakeVisible(*button);
        set.actions.emplace_back(key, button.get());
        auto& ref = *button;
        owned.push_back(std::move(button));
        return ref;
    }

    /** A working action button (see ControlSet::liveActions). Disabled, as an unavailable action
        is, when @p available is false. */
    template<typename ButtonType, typename... Args>
    ButtonType& liveAction(ControlSet& set,
                           const juce::String& key,
                           layout::Box where,
                           bool available,
                           std::function<void()> onClick,
                           Args&&... args)
    {
        auto button = std::make_unique<ButtonType>(std::forward<Args>(args)...);
        button->setComponentID(key);
        button->setBounds(where.in(area));

        if (available)
            button->onClick = std::move(onClick);
        else
            markUnavailable(*button);

        addAndMakeVisible(*button);
        set.liveActions.emplace_back(key, button.get());
        auto& ref = *button;
        owned.push_back(std::move(button));
        return ref;
    }

    /** Text centred on a point (absolute coordinates). */
    void label(juce::Graphics& g,
               const juce::String& text,
               layout::Pt centre,
               TextStyle style,
               juce::Colour colour,
               juce::Justification justification = juce::Justification::centred,
               int width = 120) const;

    /** @p colour faded as far as @p control is. A caption the panel draws for a control (WAVE over
        a lever, UNISON under one) must fade with it when it has no parameter, or the panel tells
        the user the label is live while the control it names is not. Section headings (OSC 1,
        CHORUS) name a section, not a control, and are not drawn with this. */
    [[nodiscard]] static juce::Colour following(const juce::Component& control, juce::Colour colour)
    {
        return colour.withMultipliedAlpha(control.getAlpha());
    }

    /** A raised plate carrying static text, e.g. OSC 1 or ENV 1 (AMP). */
    void labelPlate(juce::Graphics& g, layout::Box where, const juce::String& text) const;

    [[nodiscard]] juce::Point<int> local(layout::Pt p) const noexcept { return p.in(area); }

    template<typename T>
    T& own(std::unique_ptr<T> component)
    {
        auto& ref = *component;
        owned.push_back(std::move(component));
        return ref;
    }

private:
    layout::Box area;
    juce::String title;
    int titleY;
    bool plate;
    std::vector<std::unique_ptr<juce::Component>> owned;
};

} // namespace relic::gui
