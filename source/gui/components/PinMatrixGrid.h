#pragma once

#include "binding/EngineAccess.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace relic::gui
{

/** A modular engine's patch panel: sources down the left, destinations along the top, a pin where
    one feeds the other (ADDING_AN_ENGINE.md §8). Reusable by any engine whose PinAccess it is
    given; it knows nothing of what the rows and columns are.

    Mouse: click an empty cell to place a full pin, click a pin to remove it; drag up or down on a
    cell to set its level from -100 % to +100 % (shift for fine); the wheel nudges it; right-click
    for a menu of levels. Keyboard: arrows move the cursor cell, Space or Return places or removes a
    pin, Page Up / Page Down or + / - change its level, I inverts it, Delete removes it. Every edit
    is one undoable action on the editor's UndoManager.

    A positive pin is a disc, a negative one a ring: the sign reads by shape as well as colour
    (brief §8.3). Its size and brightness follow its level.
*/
class PinMatrixGrid final : public juce::Component
{
public:
    /** @param undo  where edits are recorded; may be null (no undo). */
    PinMatrixGrid(PinAccess& pins, juce::UndoManager* undo);
    ~PinMatrixGrid() override;

    /** Width of the row names on the left and height of the column names on top, in pixels. */
    void setLabelSizes(int rowLabels, int columnLabels);

    /** Repaints if the pins changed elsewhere (a preset, undo). Call from the editor's poll. */
    void poll();

    /** Sets one pin as an undoable action, as every edit here does. */
    void setPinUndoable(int row, int column, float level);

    /** The cell under @p localPoint, or false outside the grid. */
    bool cellAt(juce::Point<int> localPoint, int& row, int& column) const;

    /** The cell's bounds, in this component's coordinates. */
    [[nodiscard]] juce::Rectangle<float> cellBounds(int row, int column) const;

    /** "Osc 1 ramp to Filter in: 50 %", or "... : no pin". */
    [[nodiscard]] juce::String describe(int row, int column) const;

    /** The keyboard cursor. */
    [[nodiscard]] int cursorRow() const noexcept { return cursor.row; }

    [[nodiscard]] int cursorColumn() const noexcept { return cursor.column; }

    /** The right-click menu for a cell, built here so tests can read and trigger it. */
    [[nodiscard]] juce::PopupMenu menuFor(int row, int column);

    /** Run when the hovered or focused cell changes, with its description (empty when none). */
    std::function<void(const juce::String&)> onDescribe;

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;

private:
    struct Cell
    {
        int row = -1;
        int column = -1;

        [[nodiscard]] bool valid() const noexcept { return row >= 0 && column >= 0; }

        bool operator==(const Cell&) const = default;
    };

    class SetPin;

    [[nodiscard]] juce::Rectangle<float> gridArea() const;
    [[nodiscard]] float cellSize() const;
    void setHover(Cell cell);
    void moveCursor(int dRow, int dColumn);
    void announce(Cell cell);
    void showMenu(Cell cell);

    PinAccess& access;
    juce::UndoManager* undoManager;
    int rowLabelWidth = 96;
    int columnLabelHeight = 84;

    Cell hover;
    Cell cursor{ 0, 0 };

    // A drag in progress: the cell, the level it started from, and whether it has moved yet (a
    // press that never moves is a click: place or remove).
    Cell pressed;
    float pressLevel = 0.0f;
    bool dragged = false;
    float dragLevel = 0.0f;

    std::uint64_t versionShown = 0;
};

} // namespace relic::gui
