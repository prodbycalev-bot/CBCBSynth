#include "PinMatrixGrid.h"

#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <cmath>

namespace relic::gui
{

namespace t = tokens;
namespace P = tokens::pins;

namespace
{

/** Levels offered by the right-click menu, in percent. Small ones are there because a pin into a
    pitch column is far stronger than one into the outputs: 1 % is a vibrato, 100 % four octaves. */
constexpr int kMenuLevels[] = { 100, 50, 25, 10, 5, 2, 1 };
constexpr int kMenuInvert = 1000;
constexpr int kMenuRemove = 1001;

juce::String percent(float level)
{
    const auto value = 100.0f * level;
    const auto magnitude = std::abs(value);
    // Whole percent at and above 10 %, a tenth below it: the small pins are the precise ones.
    return juce::String(value, magnitude >= 10.0f || magnitude < 0.05f ? 0 : 1) + " %";
}

} // namespace

/** One pin's change, done and undone through PinAccess. */
class PinMatrixGrid::SetPin final : public juce::UndoableAction
{
public:
    SetPin(PinAccess& pinsToUse, int r, int c, float before, float after)
        : pins(pinsToUse)
        , row(r)
        , column(c)
        , from(before)
        , to(after)
    {
    }

    bool perform() override
    {
        pins.setPin(row, column, to);
        return true;
    }

    bool undo() override
    {
        pins.setPin(row, column, from);
        return true;
    }

    int getSizeInUnits() override { return 1; }

private:
    PinAccess& pins;
    int row;
    int column;
    float from;
    float to;
};

PinMatrixGrid::PinMatrixGrid(PinAccess& pins, juce::UndoManager* undo)
    : access(pins)
    , undoManager(undo)
{
    setWantsKeyboardFocus(true);
    setTitle("Pin matrix");
    setDescription("Sources down the side, destinations along the top. Arrow keys move, Space "
                   "places or removes a pin, Page Up and Page Down change its level.");
    versionShown = access.version();
}

PinMatrixGrid::~PinMatrixGrid() = default;

void PinMatrixGrid::setLabelSizes(int rowLabels, int columnLabels)
{
    rowLabelWidth = rowLabels;
    columnLabelHeight = columnLabels;
    repaint();
}

void PinMatrixGrid::poll()
{
    if (const auto v = access.version(); v != versionShown)
    {
        versionShown = v;
        repaint();
    }
}

float PinMatrixGrid::cellSize() const
{
    const auto rows = std::max(1, access.rows());
    const auto columns = std::max(1, access.columns());
    const auto w = static_cast<float>(getWidth() - rowLabelWidth) / static_cast<float>(columns);
    const auto h = static_cast<float>(getHeight() - columnLabelHeight) / static_cast<float>(rows);
    return std::max(1.0f, std::floor(std::min(w, h)));
}

juce::Rectangle<float> PinMatrixGrid::gridArea() const
{
    const auto size = cellSize();
    return { static_cast<float>(rowLabelWidth),
             static_cast<float>(columnLabelHeight),
             size * static_cast<float>(access.columns()),
             size * static_cast<float>(access.rows()) };
}

juce::Rectangle<float> PinMatrixGrid::cellBounds(int row, int column) const
{
    const auto size = cellSize();
    const auto grid = gridArea();
    return { grid.getX() + size * static_cast<float>(column),
             grid.getY() + size * static_cast<float>(row),
             size,
             size };
}

bool PinMatrixGrid::cellAt(juce::Point<int> localPoint, int& row, int& column) const
{
    const auto grid = gridArea();
    const auto p = localPoint.toFloat();

    if (!grid.contains(p))
        return false;

    const auto size = cellSize();
    column = std::clamp(static_cast<int>((p.x - grid.getX()) / size), 0, access.columns() - 1);
    row = std::clamp(static_cast<int>((p.y - grid.getY()) / size), 0, access.rows() - 1);
    return true;
}

juce::String PinMatrixGrid::describe(int row, int column) const
{
    if (row < 0 || column < 0 || row >= access.rows() || column >= access.columns())
        return {};

    const auto level = access.pin(row, column);
    const auto what = level > 0.0f || level < 0.0f ? percent(level) : juce::String{ "no pin" };
    return access.rowName(row) + " to " + access.columnName(column) + ": " + what;
}

void PinMatrixGrid::setPinUndoable(int row, int column, float level)
{
    const auto before = access.pin(row, column);
    const auto after = std::clamp(level, -1.0f, 1.0f);

    if (!(before < after) && !(before > after))
        return;

    if (undoManager != nullptr)
    {
        undoManager->beginNewTransaction("Pin");
        undoManager->perform(new SetPin(access, row, column, before, after)); // the manager owns it
    }
    else
    {
        access.setPin(row, column, after);
    }

    versionShown = access.version();
    announce({ row, column });
    repaint();
}

void PinMatrixGrid::announce(Cell cell)
{
    const auto text = cell.valid() ? describe(cell.row, cell.column) : juce::String{};

    if (onDescribe)
        onDescribe(text);

    if (cell == cursor && hasKeyboardFocus(false))
    {
        setDescription(text);
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    }
}

void PinMatrixGrid::setHover(Cell cell)
{
    if (cell == hover)
        return;

    hover = cell;

    // Leaving the grid hands the readout back to the keyboard cursor, if the grid has focus.
    if (cell.valid())
        announce(cell);
    else
        announce(hasKeyboardFocus(false) ? cursor : Cell{});
    repaint();
}

void PinMatrixGrid::paint(juce::Graphics& g)
{
    const auto rows = access.rows();
    const auto columns = access.columns();
    const auto grid = gridArea();
    const auto size = cellSize();
    const auto accent = t::c(t::colour::kAccent);
    const auto text = t::c(t::colour::kText);
    const auto dim = t::c(t::colour::kTextDim);
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Small);

    g.setColour(t::c(t::colour::kPanelDeep));
    g.fillRect(grid);

    // The hovered cell's row and column, so it is clear what a pin there connects.
    if (hover.valid())
    {
        g.setColour(accent.withAlpha(P::kCrossAlpha));
        g.fillRect(grid.withY(grid.getY() + size * static_cast<float>(hover.row)).withHeight(size));
        g.fillRect(grid.withX(grid.getX() + size * static_cast<float>(hover.column)).withWidth(size));
    }

    // Rules: hairlines every cell, a stronger one every few, as on a patch panel's printed grid.
    for (int i = 0; i <= columns; ++i)
    {
        const auto x = grid.getX() + size * static_cast<float>(i);
        const bool major = std::fmod(static_cast<float>(i), P::kMajorEvery) < 0.5f;
        g.setColour(t::c(major ? t::colour::kAccentMid : t::colour::kPlateBorder));
        g.drawVerticalLine(juce::roundToInt(x), grid.getY(), grid.getBottom());
    }
    for (int i = 0; i <= rows; ++i)
    {
        const auto y = grid.getY() + size * static_cast<float>(i);
        const bool major = std::fmod(static_cast<float>(i), P::kMajorEvery) < 0.5f;
        g.setColour(t::c(major ? t::colour::kAccentMid : t::colour::kPlateBorder));
        g.drawHorizontalLine(juce::roundToInt(y), grid.getX(), grid.getRight());
    }

    // Names: rows right-aligned against the grid, columns turned to read bottom to top.
    g.setFont(juce::Font{ font });
    for (int r = 0; r < rows; ++r)
    {
        g.setColour(r == hover.row ? text : dim);
        g.drawText(access.rowName(r).toUpperCase(),
                   juce::Rectangle<float>{ 0.0f,
                                           grid.getY() + size * static_cast<float>(r),
                                           static_cast<float>(rowLabelWidth) - size * P::kLabelGap,
                                           size },
                   juce::Justification::centredRight,
                   true);
    }
    for (int c = 0; c < columns; ++c)
    {
        const auto x = grid.getX() + size * static_cast<float>(c);
        const juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi)
                           .translated(x, grid.getY() - size * P::kLabelGap));
        g.setColour(c == hover.column ? text : dim);
        g.drawText(access.columnName(c).toUpperCase(),
                   juce::Rectangle<float>{
                       0.0f, 0.0f, static_cast<float>(columnLabelHeight) - size * P::kLabelGap, size },
                   juce::Justification::centredLeft,
                   true);
    }

    // The pins.
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c)
        {
            const auto level = access.pin(r, c);
            if (!(level > 0.0f) && !(level < 0.0f))
                continue;

            const auto magnitude = std::min(1.0f, std::abs(level));
            const auto cell = cellBounds(r, c);
            const auto radius = size * std::max(P::kMinPinFraction, P::kPinFraction * std::sqrt(magnitude));
            const auto colour =
                accent.withAlpha(P::kAlphaFloor + (1.0f - P::kAlphaFloor) * std::sqrt(magnitude));
            const auto pinBounds =
                juce::Rectangle<float>{ 2.0f * radius, 2.0f * radius }.withCentre(cell.getCentre());

            g.setColour(t::c(t::colour::kAccentDeep));
            g.fillEllipse(pinBounds.expanded(P::kHalo));

            g.setColour(colour);
            if (level > 0.0f)
                g.fillEllipse(pinBounds);
            else
                g.drawEllipse(pinBounds.reduced(P::kNegativeRing * 0.5f), P::kNegativeRing);
        }

    if (hasKeyboardFocus(false) && cursor.valid())
    {
        g.setColour(t::c(t::colour::kPointer));
        g.drawRect(cellBounds(cursor.row, cursor.column).reduced(0.5f), t::stroke::kFocusRing);
    }
}

void PinMatrixGrid::mouseMove(const juce::MouseEvent& e)
{
    int r = 0;
    int c = 0;
    setHover(cellAt(e.getPosition(), r, c) ? Cell{ r, c } : Cell{});
}

void PinMatrixGrid::mouseExit(const juce::MouseEvent&)
{
    setHover({});
}

void PinMatrixGrid::mouseDown(const juce::MouseEvent& e)
{
    int r = 0;
    int c = 0;
    pressed = {};

    if (!cellAt(e.getPosition(), r, c))
        return;

    cursor = { r, c };

    if (e.mods.isPopupMenu())
    {
        showMenu(cursor);
        return;
    }

    pressed = cursor;
    pressLevel = access.pin(r, c);
    dragLevel = pressLevel > 0.0f || pressLevel < 0.0f ? pressLevel : P::kNewPinLevel;
    dragged = false;
}

void PinMatrixGrid::mouseDrag(const juce::MouseEvent& e)
{
    if (!pressed.valid())
        return;

    const auto pixels = e.mods.isShiftDown() ? P::kFineDragPixels : P::kDragPixels;
    const auto distance = static_cast<float>(e.getDistanceFromDragStartY());

    if (!dragged && std::abs(distance) < P::kDragThreshold)
        return;

    dragged = true;
    // Up is more. Two full units of travel, -1 to +1, over kDragPixels.
    const auto from = pressLevel > 0.0f || pressLevel < 0.0f ? pressLevel : P::kNewPinLevel;
    dragLevel = std::clamp(from - 2.0f * distance / pixels, -1.0f, 1.0f);
    access.setPin(pressed.row, pressed.column, dragLevel);
    versionShown = access.version();
    announce(pressed);
    repaint();
}

void PinMatrixGrid::mouseUp(const juce::MouseEvent&)
{
    if (!pressed.valid())
        return;

    const auto cell = pressed;
    pressed = {};

    if (dragged)
    {
        // The drag set the pin directly; record it as one edit from where it started.
        access.setPin(cell.row, cell.column, pressLevel);
        setPinUndoable(cell.row, cell.column, dragLevel);
        return;
    }

    const bool hasPin = pressLevel > 0.0f || pressLevel < 0.0f;
    setPinUndoable(cell.row, cell.column, hasPin ? 0.0f : P::kNewPinLevel);
}

void PinMatrixGrid::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    int r = 0;
    int c = 0;
    if (!cellAt(e.getPosition(), r, c) || std::abs(wheel.deltaY) < 1.0e-4f)
        return;

    const auto step = wheel.deltaY > 0.0f ? P::kStep : -P::kStep;
    setPinUndoable(r, c, access.pin(r, c) + step);
}

void PinMatrixGrid::moveCursor(int dRow, int dColumn)
{
    cursor.row = std::clamp(cursor.row + dRow, 0, access.rows() - 1);
    cursor.column = std::clamp(cursor.column + dColumn, 0, access.columns() - 1);
    announce(cursor);
    repaint();
}

bool PinMatrixGrid::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    const auto level = access.pin(cursor.row, cursor.column);
    const bool hasPin = level > 0.0f || level < 0.0f;

    if (code == juce::KeyPress::leftKey)
        moveCursor(0, -1);
    else if (code == juce::KeyPress::rightKey)
        moveCursor(0, 1);
    else if (code == juce::KeyPress::upKey)
        moveCursor(-1, 0);
    else if (code == juce::KeyPress::downKey)
        moveCursor(1, 0);
    else if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey)
        setPinUndoable(cursor.row, cursor.column, hasPin ? 0.0f : P::kNewPinLevel);
    else if (code == juce::KeyPress::pageUpKey || key.getTextCharacter() == '+' ||
             key.getTextCharacter() == '=')
        setPinUndoable(cursor.row, cursor.column, level + P::kStep);
    else if (code == juce::KeyPress::pageDownKey || key.getTextCharacter() == '-')
        setPinUndoable(cursor.row, cursor.column, level - P::kStep);
    else if (key.getTextCharacter() == 'i' || key.getTextCharacter() == 'I')
        setPinUndoable(cursor.row, cursor.column, -level);
    else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        setPinUndoable(cursor.row, cursor.column, 0.0f);
    else
        return false;

    return true;
}

void PinMatrixGrid::focusGained(FocusChangeType)
{
    announce(cursor);
    repaint();
}

void PinMatrixGrid::focusLost(FocusChangeType)
{
    repaint();
}

juce::PopupMenu PinMatrixGrid::menuFor(int row, int column)
{
    const auto level = access.pin(row, column);
    const bool hasPin = level > 0.0f || level < 0.0f;

    juce::PopupMenu menu;
    menu.addSectionHeader(access.rowName(row) + " to " + access.columnName(column));

    for (const auto each : kMenuLevels)
    {
        const auto value = static_cast<float>(each) / 100.0f;
        const bool ticked = std::abs(std::abs(level) - value) < 1.0e-4f;
        menu.addItem(each, juce::String(each) + " %", true, ticked);
    }

    menu.addSeparator();
    menu.addItem(kMenuInvert, "Invert", hasPin);
    menu.addItem(kMenuRemove, "Remove", hasPin);
    return menu;
}

void PinMatrixGrid::showMenu(Cell cell)
{
    const auto level = access.pin(cell.row, cell.column);
    auto menu = menuFor(cell.row, cell.column);
    const juce::Component::SafePointer<PinMatrixGrid> self(this);

    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this).withTargetScreenArea(
                           localAreaToGlobal(cellBounds(cell.row, cell.column).toNearestInt())),
                       [self, cell, level](int result)
                       {
                           if (self == nullptr || result == 0)
                               return;

                           if (result == kMenuInvert)
                               self->setPinUndoable(cell.row, cell.column, -level);
                           else if (result == kMenuRemove)
                               self->setPinUndoable(cell.row, cell.column, 0.0f);
                           else
                           {
                               // A level keeps the pin's sign: a negative pin set to 50 % is -50 %.
                               const auto value = static_cast<float>(result) / 100.0f;
                               self->setPinUndoable(cell.row, cell.column, level < 0.0f ? -value : value);
                           }
                       });
}

} // namespace relic::gui
