#pragma once

#include "binding/EngineAccess.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace relic::gui
{

/** A step sequencer's pattern (ADR-035): one lane per row of the PinAccess it is given, one step
    per column. Reusable by any engine with a step pattern; it knows nothing of what the lanes do
    beyond what the view tells it (each lane's kind, snap and readout).

    A bipolar lane is a row of bars from -100 % to +100 %: press and drag to draw, across steps
    as well as up and down; shift draws between the lane's snap points; double-click resets a step
    to 0. A gate lane is a row of switches: click to toggle, drag to paint the same state across
    steps. The wheel nudges the step under the pointer. Keyboard: arrows move the cursor, Page Up /
    Page Down or + / - change a bar, Space toggles a gate, Delete resets the step. Each press-and-
    drag, key or wheel notch is one undoable action on the editor's UndoManager.

    Steps past the sequence's length (setActiveLength) are drawn faint: they keep their values
    but do not play.
*/
class StepPatternEditor final : public juce::Component
{
public:
    enum class LaneKind
    {
        Bipolar,
        Gate,
    };

    /** @param undo  where edits are recorded; may be null (no undo). */
    StepPatternEditor(PinAccess& pattern, juce::UndoManager* undo);
    ~StepPatternEditor() override;

    void setLaneKind(int lane, LaneKind kind);

    /** Values a lane's bars snap to while drawing, or 0 for none. Shift draws between them. */
    void setLaneSnap(int lane, float snap);

    /** What a bipolar lane's height shows: values from -range to +range (default 1). Drawing stays
        within it; keys and the wheel reach the full -1..1, and a bar beyond it stops at the edge. */
    void setLaneRange(int lane, float range);

    /** A bipolar lane's share of the height the bipolar lanes divide (default 1). */
    void setLaneWeight(int lane, float weight);

    /** Faint guide lines across a bipolar lane at every multiple of @p spacing (an octave), or 0. */
    void setLaneGuides(int lane, float spacing);

    /** The readout text for one of a lane's values ("+7 semitones"); percent when not set. */
    void setLaneFormatter(int lane, std::function<juce::String(float)> format);

    /** Steps from the first that play; the rest are drawn faint. */
    void setActiveLength(int steps);

    /** Width of the lane names on the left, in pixels. */
    void setLabelWidth(int width);

    /** Repaints if the pattern changed elsewhere (a preset, undo). Call from the editor's poll. */
    void poll();

    /** Sets one step as an undoable action. */
    void setValueUndoable(int lane, int step, float value);

    /** The lane and step under @p localPoint, or false outside the lanes. */
    bool cellAt(juce::Point<int> localPoint, int& lane, int& step) const;

    /** A cell's bounds, in this component's coordinates. */
    [[nodiscard]] juce::Rectangle<float> cellBounds(int lane, int step) const;

    /** The value a press at @p y in a bipolar lane draws, before snapping. */
    [[nodiscard]] float valueAt(int lane, float y) const;

    /** "Row A, step 3: +7 semitones". */
    [[nodiscard]] juce::String describe(int lane, int step) const;

    [[nodiscard]] int cursorLane() const noexcept { return cursor.lane; }

    [[nodiscard]] int cursorStep() const noexcept { return cursor.step; }

    [[nodiscard]] int activeLength() const noexcept { return length; }

    /** Run when the hovered or focused step changes, with its description (empty when none). */
    std::function<void(const juce::String&)> onDescribe;

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;

private:
    struct Cell
    {
        int lane = -1;
        int step = -1;

        [[nodiscard]] bool valid() const noexcept { return lane >= 0 && step >= 0; }

        bool operator==(const Cell&) const = default;
    };

    struct Lane
    {
        LaneKind kind = LaneKind::Bipolar;
        float snap = 0.0f;
        float range = 1.0f;
        float weight = 1.0f;
        float guides = 0.0f;
        std::function<juce::String(float)> format;
    };

    class SetStep;

    [[nodiscard]] const Lane& laneInfo(int lane) const;
    [[nodiscard]] juce::Rectangle<float> laneArea(int lane) const;
    [[nodiscard]] float stepWidth() const;
    [[nodiscard]] float defaultValue(int lane) const;
    [[nodiscard]] float snapped(int lane, float value, bool fine) const;
    void write(int lane, int step, float value);
    void drawTo(juce::Point<int> p, bool fine);
    void nudge(Cell cell, int direction);
    void setHover(Cell cell);
    void moveCursor(int dLane, int dStep);
    void announce(Cell cell);

    PinAccess& access;
    juce::UndoManager* undoManager;
    std::vector<Lane> lanes;
    int labelWidth = 72;
    int length = 0; ///< 0: every step plays

    Cell hover;
    Cell cursor{ 0, 0 };

    // A stroke in progress: the lane it is in, the last step it wrote, and for a gate lane the
    // state it paints.
    int strokeLane = -1;
    int strokeStep = -1;
    float gateState = 1.0f;

    std::uint64_t versionShown = 0;
};

} // namespace relic::gui
