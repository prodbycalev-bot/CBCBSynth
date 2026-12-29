#pragma once

#include "BindableControl.h"

namespace relic::gui
{

/** How a knob is drawn; what it controls is in its ControlDef. */
struct KnobLook
{
    int radius = 16;
    juce::String minLabel; ///< scale label at the bottom-left of the sweep
    juce::String maxLabel; ///< scale label at the bottom-right
    bool bipolar = false;  ///< value arc grows from the centre (Fine, Detune)
    bool showCaption = true;
    bool showValue = false; ///< value text under the knob (the filter display's small knobs)
};

/** The gunmetal rotary knob (handoff, "Controls").

    Vertical drag; shift-drag for fine adjustment; double-click resets to the default; alt-click
    types a value; mouse wheel and arrow keys step it; the value shows in a tooltip while dragging.
    Every edit is one host gesture.
*/
class RotaryKnob final : public BindableControl
{
public:
    RotaryKnob(const ControlDef& definition, KnobLook look);

    /** Positions the knob so its centre sits at @p centre and its caption's centre line at
        @p captionY, both in the parent's coordinates. */
    void place(juce::Point<int> centre, int captionY);

    [[nodiscard]] juce::Point<float> knobCentre() const noexcept;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void focusGained(FocusChangeType) override { repaint(); }

    void focusLost(FocusChangeType) override { repaint(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    /** The scale labels drawn at the ends of the sweep: the design's until the knob is bound,
        then the parameter's own minimum and maximum. */
    [[nodiscard]] const juce::String& minLabel() const noexcept { return look.minLabel; }

    [[nodiscard]] const juce::String& maxLabel() const noexcept { return look.maxLabel; }

    /** Steps the value as the keyboard and wheel do: one detent of a stepped parameter, or
        tokens::knob::kWheelStep of a continuous one. One complete gesture. */
    void nudge(int direction);

protected:
    void parameterBound() override;

private:
    [[nodiscard]] juce::String scaleLabel(float normalised) const;
    void showTypeIn();

    /** The modulation ring (brief §6.3): a dotted arc from the value to where the routes into
        this parameter reach. */
    void paintModulationRing(juce::Graphics& g, juce::Point<float> centre, float radius) const;

    /** Sum of the routed amounts into this knob's parameter, or 0. */
    [[nodiscard]] float modulationDepth() const;
    void commitTypeIn();

    KnobLook look;
    int captionSpace = 0;
    float dragValue = 0.0f;
    float lastDragY = 0.0f;
    bool dragging = false;
    std::unique_ptr<juce::TextEditor> typeIn;
};

} // namespace relic::gui
