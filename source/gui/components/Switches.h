#pragma once

#include "BindableControl.h"
#include "theme/Icons.h"

#include <functional>
#include <optional>
#include <vector>

namespace relic::gui
{

/** The small rounded-square LED button (handoff, "LED toggles"): on/off for a Bool parameter.

    Over a parameter with more steps (the delay's ten-step Sync) it is lit whenever the parameter
    is off its first step, and switching it on goes to its on step: the last one it was switched
    off from, else the one set with setOnStep(). */
class LedToggle final : public BindableControl
{
public:
    /** @param captionAbove  draw the caption above the LED (SYNC, RETRIG, LEGATO) */
    LedToggle(const ControlDef& definition, bool captionIsAbove);

    /** Centres the LED on @p centre (parent coordinates). */
    void place(juce::Point<int> centre);

    void paint(juce::Graphics& g) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    [[nodiscard]] bool isOn() const noexcept
    {
        return binding().numSteps() > 2 ? binding().stepIndex() != 0 : binding().value() >= 0.5f;
    }

    void toggle();

    /** The step switching on goes to, over a parameter of more than two steps. */
    void setOnStep(int step) noexcept { onStep = step; }

private:
    [[nodiscard]] juce::Rectangle<float> ledBounds() const;

    bool captionAbove;
    int onStep = 1;
};

/** A multi-position switch: a lever in a slot (Wave: vertical; Unison: horizontal). Each position
    is labelled with an icon or a word beside or below it. */
class LeverSwitch final : public BindableControl
{
public:
    struct Position
    {
        juce::String label; ///< used when there is no icon
        std::optional<Icon> icon;
    };

    enum class Orientation
    {
        Vertical,
        Horizontal
    };

    LeverSwitch(const ControlDef& definition, std::vector<Position> positions, Orientation orientation);

    /** @p slot is the lever slot in parent coordinates; labels are placed beside / below it. */
    void place(juce::Rectangle<int> slot);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    [[nodiscard]] int position() const noexcept { return binding().stepIndex(); }

    void select(int index);

private:
    [[nodiscard]] juce::Rectangle<float> slotBounds() const;
    [[nodiscard]] juce::Point<float> positionCentre(int index) const;
    [[nodiscard]] int positionAt(juce::Point<float> p) const;

    std::vector<Position> positions;
    Orientation orientation;
    juce::Rectangle<int> slotInSelf;
};

/** A group of buttons of which one is lit: the filter TYPE column (a parameter) and, without a
    parameter, view state such as the scope's SCOPE / FFT / PHASE tabs. */
class SegmentedControl final : public BindableControl
{
public:
    enum class Orientation
    {
        Vertical,
        Horizontal
    };

    /** Parameter-bound: the selected segment is the parameter's step. */
    SegmentedControl(const ControlDef& definition, juce::StringArray labels, Orientation orientation);

    /** View state: not a parameter (the definition has no paramId), always enabled.
        @p onChange runs on every selection. */
    SegmentedControl(const ControlDef& definition,
                     juce::StringArray labels,
                     Orientation orientation,
                     std::function<void(int)> onChange,
                     int initial = 0);

    /** Gaps between segments, in pixels (the TYPE column is spaced; tabs touch). */
    void setGap(int pixels);

    void paint(juce::Graphics& g) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    [[nodiscard]] int selected() const noexcept;
    void select(int index);

private:
    [[nodiscard]] juce::Rectangle<float> segment(int index) const;

    juce::StringArray labels;
    Orientation orientation;
    int localIndex = 0;
    int gap = 0;
    std::function<void(int)> changed;
};

} // namespace relic::gui
