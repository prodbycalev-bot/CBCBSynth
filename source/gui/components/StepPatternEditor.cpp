#include "StepPatternEditor.h"

#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <cmath>

namespace relic::gui
{

namespace t = tokens;
namespace ST = tokens::steps;

namespace
{

juce::String percent(float value)
{
    return juce::String(juce::roundToInt(100.0f * value)) + " %";
}

bool same(float a, float b) noexcept
{
    return !(a < b) && !(a > b);
}

} // namespace

/** One step's change, done and undone through PinAccess. Successive changes to the same step in
    one stroke merge into one action. */
class StepPatternEditor::SetStep final : public juce::UndoableAction
{
public:
    SetStep(PinAccess& patternToUse, int l, int s, float before, float after)
        : pattern(patternToUse)
        , lane(l)
        , step(s)
        , from(before)
        , to(after)
    {
    }

    bool perform() override
    {
        pattern.setPin(lane, step, to);
        return true;
    }

    bool undo() override
    {
        pattern.setPin(lane, step, from);
        return true;
    }

    int getSizeInUnits() override { return 1; }

    juce::UndoableAction* createCoalescedAction(juce::UndoableAction* next) override
    {
        if (auto* other = dynamic_cast<SetStep*>(next);
            other != nullptr && other->lane == lane && other->step == step)
            return new SetStep(pattern, lane, step, from, other->to); // the manager owns it
        return nullptr;
    }

private:
    PinAccess& pattern;
    int lane;
    int step;
    float from;
    float to;
};

StepPatternEditor::StepPatternEditor(PinAccess& pattern, juce::UndoManager* undo)
    : access(pattern)
    , undoManager(undo)
    , lanes(static_cast<std::size_t>(std::max(0, pattern.rows())))
{
    setWantsKeyboardFocus(true);
    setTitle("Step pattern");
    setDescription("One lane per row, one column per step. Arrow keys move, Page Up and Page Down "
                   "change a step, Space switches a gate.");
    versionShown = access.version();
}

StepPatternEditor::~StepPatternEditor() = default;

void StepPatternEditor::setLaneKind(int lane, LaneKind kind)
{
    if (lane >= 0 && lane < static_cast<int>(lanes.size()))
        lanes[static_cast<std::size_t>(lane)].kind = kind;
    repaint();
}

void StepPatternEditor::setLaneSnap(int lane, float snap)
{
    if (lane >= 0 && lane < static_cast<int>(lanes.size()))
        lanes[static_cast<std::size_t>(lane)].snap = std::max(0.0f, snap);
}

void StepPatternEditor::setLaneRange(int lane, float range)
{
    if (lane >= 0 && lane < static_cast<int>(lanes.size()) && range > 0.0f)
        lanes[static_cast<std::size_t>(lane)].range = std::min(1.0f, range);
    repaint();
}

void StepPatternEditor::setLaneWeight(int lane, float weight)
{
    if (lane >= 0 && lane < static_cast<int>(lanes.size()) && weight > 0.0f)
        lanes[static_cast<std::size_t>(lane)].weight = weight;
    repaint();
}

void StepPatternEditor::setLaneGuides(int lane, float spacing)
{
    if (lane >= 0 && lane < static_cast<int>(lanes.size()))
        lanes[static_cast<std::size_t>(lane)].guides = std::max(0.0f, spacing);
    repaint();
}

void StepPatternEditor::setLaneFormatter(int lane, std::function<juce::String(float)> format)
{
    if (lane >= 0 && lane < static_cast<int>(lanes.size()))
        lanes[static_cast<std::size_t>(lane)].format = std::move(format);
}

void StepPatternEditor::setActiveLength(int steps)
{
    const auto clamped = std::clamp(steps, 0, access.columns());
    if (clamped != length)
    {
        length = clamped;
        repaint();
    }
}

void StepPatternEditor::setLabelWidth(int width)
{
    labelWidth = std::max(0, width);
    repaint();
}

void StepPatternEditor::poll()
{
    if (const auto v = access.version(); v != versionShown)
    {
        versionShown = v;
        repaint();
    }
}

const StepPatternEditor::Lane& StepPatternEditor::laneInfo(int lane) const
{
    static const Lane none{};
    return lane >= 0 && lane < static_cast<int>(lanes.size()) ? lanes[static_cast<std::size_t>(lane)] : none;
}

float StepPatternEditor::stepWidth() const
{
    const auto steps = std::max(1, access.columns());
    return std::max(1.0f, static_cast<float>(getWidth() - labelWidth) / static_cast<float>(steps));
}

juce::Rectangle<float> StepPatternEditor::laneArea(int lane) const
{
    // Gate lanes are a fixed height; bipolar lanes share the rest.
    const auto count = access.rows();
    int gates = 0;
    float weights = 0.0f;
    for (int l = 0; l < count; ++l)
    {
        const auto gate = laneInfo(l).kind == LaneKind::Gate;
        gates += gate ? 1 : 0;
        weights += gate ? 0.0f : laneInfo(l).weight;
    }

    const auto free = static_cast<float>(getHeight() - ST::kNumberHeight -
                                         ST::kLaneGap * std::max(0, count - 1) - ST::kGateLaneHeight * gates);
    const auto perWeight = weights > 0.0f ? std::max(0.0f, free) / weights : 0.0f;

    auto y = static_cast<float>(ST::kNumberHeight);
    for (int l = 0; l < count; ++l)
    {
        const auto h = laneInfo(l).kind == LaneKind::Gate ? static_cast<float>(ST::kGateLaneHeight)
                                                          : std::max(1.0f, perWeight * laneInfo(l).weight);
        if (l == lane)
            return {
                static_cast<float>(labelWidth), y, stepWidth() * static_cast<float>(access.columns()), h
            };
        y += h + static_cast<float>(ST::kLaneGap);
    }
    return {};
}

juce::Rectangle<float> StepPatternEditor::cellBounds(int lane, int step) const
{
    const auto area = laneArea(lane);
    const auto w = stepWidth();
    return { area.getX() + w * static_cast<float>(step), area.getY(), w, area.getHeight() };
}

bool StepPatternEditor::cellAt(juce::Point<int> localPoint, int& lane, int& step) const
{
    const auto p = localPoint.toFloat();
    for (int l = 0; l < access.rows(); ++l)
    {
        const auto area = laneArea(l);
        if (area.contains(p))
        {
            lane = l;
            step = std::clamp(static_cast<int>((p.x - area.getX()) / stepWidth()), 0, access.columns() - 1);
            return true;
        }
    }
    return false;
}

float StepPatternEditor::valueAt(int lane, float y) const
{
    const auto area = laneArea(lane);
    if (area.getHeight() <= 0.0f)
        return 0.0f;
    const auto range = laneInfo(lane).range;
    return std::clamp(range * (1.0f - 2.0f * (y - area.getY()) / area.getHeight()), -range, range);
}

float StepPatternEditor::defaultValue(int lane) const
{
    return laneInfo(lane).kind == LaneKind::Gate ? 1.0f : 0.0f; // every gate open, every bar at 0
}

float StepPatternEditor::snapped(int lane, float value, bool fine) const
{
    const auto snap = laneInfo(lane).snap;
    if (fine || !(snap > 0.0f))
        return value;
    return std::clamp(std::round(value / snap) * snap, -1.0f, 1.0f);
}

juce::String StepPatternEditor::describe(int lane, int step) const
{
    if (lane < 0 || step < 0 || lane >= access.rows() || step >= access.columns())
        return {};

    const auto value = access.pin(lane, step);
    const auto& info = laneInfo(lane);
    juce::String what;
    if (info.kind == LaneKind::Gate)
        what = value > 0.5f ? "plays" : "rests";
    else
        what = info.format ? info.format(value) : percent(value);

    auto text = access.rowName(lane) + ", step " + access.columnName(step) + ": " + what;
    if (length > 0 && step >= length)
        text << " (past the length)";
    return text;
}

void StepPatternEditor::write(int lane, int step, float value)
{
    const auto before = access.pin(lane, step);
    const auto after = std::clamp(value, -1.0f, 1.0f);
    if (same(before, after))
        return;

    if (undoManager != nullptr)
        undoManager->perform(new SetStep(access, lane, step, before, after)); // the manager owns it
    else
        access.setPin(lane, step, after);

    versionShown = access.version();
}

void StepPatternEditor::setValueUndoable(int lane, int step, float value)
{
    if (lane < 0 || step < 0 || lane >= access.rows() || step >= access.columns())
        return;

    if (undoManager != nullptr)
        undoManager->beginNewTransaction("Step");
    write(lane, step, value);
    announce({ lane, step });
    repaint();
}

void StepPatternEditor::announce(Cell cell)
{
    const auto text = cell.valid() ? describe(cell.lane, cell.step) : juce::String{};

    if (onDescribe)
        onDescribe(text);

    if (cell == cursor && hasKeyboardFocus(false))
    {
        setDescription(text);
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    }
}

void StepPatternEditor::setHover(Cell cell)
{
    if (cell == hover)
        return;

    hover = cell;
    if (cell.valid())
        announce(cell);
    else
        announce(hasKeyboardFocus(false) ? cursor : Cell{});
    repaint();
}

void StepPatternEditor::paint(juce::Graphics& g)
{
    const auto count = access.rows();
    const auto steps = access.columns();
    const auto w = stepWidth();
    const auto accent = t::c(t::colour::kAccent);
    const auto text = t::c(t::colour::kText);
    const auto dim = t::c(t::colour::kTextDim);
    g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Small) });

    // Step numbers, the fourth of each group brighter.
    for (int s = 0; s < steps; ++s)
    {
        const auto x = static_cast<float>(labelWidth) + w * static_cast<float>(s);
        g.setColour(s == hover.step || s % ST::kMajorEvery == 0 ? text : dim);
        g.drawText(access.columnName(s),
                   juce::Rectangle<float>{ x, 0.0f, w, static_cast<float>(ST::kNumberHeight) },
                   juce::Justification::centred,
                   false);
    }

    for (int l = 0; l < count; ++l)
    {
        const auto area = laneArea(l);
        const auto& info = laneInfo(l);

        g.setColour(l == hover.lane ? text : dim);
        g.drawText(access.rowName(l).toUpperCase(),
                   juce::Rectangle<float>{
                       0.0f, area.getY(), static_cast<float>(labelWidth) - ST::kLabelGap, area.getHeight() },
                   juce::Justification::centredRight,
                   true);

        g.setColour(t::c(t::colour::kPanelDeep));
        g.fillRect(area);

        if (hover.valid() && hover.lane == l)
        {
            g.setColour(accent.withAlpha(ST::kHoverAlpha));
            g.fillRect(cellBounds(l, hover.step));
        }

        // Rules between steps, a stronger one every beat.
        for (int s = 0; s <= steps; ++s)
        {
            const auto x = area.getX() + w * static_cast<float>(s);
            g.setColour(t::c(s % ST::kMajorEvery == 0 ? t::colour::kAccentMid : t::colour::kPlateBorder));
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
        }

        if (info.kind == LaneKind::Bipolar)
        {
            // Guides (octaves, in row A) faint, the zero line stronger.
            if (info.guides > 0.0f)
            {
                g.setColour(t::c(t::colour::kPlateBorder).withAlpha(ST::kGuideAlpha));
                // Counted, not stepped in floats: a float step could add or lose a line.
                const auto guideLines = static_cast<int>(std::ceil(info.range / info.guides)) - 1;
                for (int i = 1; i <= guideLines; ++i)
                {
                    const auto v = info.guides * static_cast<float>(i);
                    for (const auto sign : { 1.0f, -1.0f })
                        g.drawHorizontalLine(
                            juce::roundToInt(area.getCentreY() -
                                             sign * v / info.range * 0.5f * area.getHeight()),
                            area.getX(),
                            area.getRight());
                }
            }
            g.setColour(t::c(t::colour::kPlateBorder));
            g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());
        }

        for (int s = 0; s < steps; ++s)
        {
            const auto value = access.pin(l, s);
            const auto cell = cellBounds(l, s);
            const auto faint = length > 0 && s >= length;
            const auto colour = accent.withAlpha(faint ? ST::kBeyondAlpha : ST::kBarAlpha);

            if (info.kind == LaneKind::Gate)
            {
                const auto sw = cell.reduced(ST::kGateInset);
                if (value > 0.5f)
                {
                    g.setColour(colour);
                    g.fillRoundedRectangle(sw, t::radius::kLed);
                }
                else
                {
                    g.setColour(t::c(t::colour::kPlateBorder).withAlpha(faint ? ST::kBeyondAlpha : 1.0f));
                    g.drawRoundedRectangle(sw, t::radius::kLed, t::stroke::kHairline);
                }
                continue;
            }

            if (same(value, 0.0f))
                continue;

            const auto centre = cell.getCentreY();
            const auto shown = std::clamp(value / info.range, -1.0f, 1.0f); // beyond the range: at the edge
            const auto tip = centre - shown * 0.5f * cell.getHeight();
            const auto bar = juce::Rectangle<float>::leftTopRightBottom(cell.getX() + ST::kBarGap,
                                                                        std::min(centre, tip),
                                                                        cell.getRight() - ST::kBarGap,
                                                                        std::max(centre, tip));
            g.setColour(colour);
            g.fillRect(bar);
        }
    }

    if (hasKeyboardFocus(false) && cursor.valid() && cursor.lane < count)
    {
        g.setColour(t::c(t::colour::kPointer));
        g.drawRect(cellBounds(cursor.lane, cursor.step).reduced(0.5f), t::stroke::kFocusRing);
    }
}

void StepPatternEditor::mouseMove(const juce::MouseEvent& e)
{
    int l = 0;
    int s = 0;
    setHover(cellAt(e.getPosition(), l, s) ? Cell{ l, s } : Cell{});
}

void StepPatternEditor::mouseExit(const juce::MouseEvent&)
{
    setHover({});
}

void StepPatternEditor::mouseDown(const juce::MouseEvent& e)
{
    int l = 0;
    int s = 0;
    strokeLane = -1;
    strokeStep = -1;

    if (!cellAt(e.getPosition(), l, s))
        return;

    cursor = { l, s };
    strokeLane = l;

    if (undoManager != nullptr)
        undoManager->beginNewTransaction("Steps");

    if (laneInfo(l).kind == LaneKind::Gate)
        gateState = access.pin(l, s) > 0.5f ? 0.0f : 1.0f; // the press toggles; a drag paints that

    drawTo(e.getPosition(), e.mods.isShiftDown());
}

void StepPatternEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (strokeLane >= 0)
        drawTo(e.getPosition(), e.mods.isShiftDown());
}

void StepPatternEditor::mouseUp(const juce::MouseEvent&)
{
    strokeLane = -1;
    strokeStep = -1;
}

void StepPatternEditor::drawTo(juce::Point<int> p, bool fine)
{
    const auto area = laneArea(strokeLane);
    const auto w = stepWidth();
    const auto step = std::clamp(
        static_cast<int>(std::floor((static_cast<float>(p.x) - area.getX()) / w)), 0, access.columns() - 1);
    const auto gate = laneInfo(strokeLane).kind == LaneKind::Gate;
    const auto value =
        gate ? gateState : snapped(strokeLane, valueAt(strokeLane, static_cast<float>(p.y)), fine);

    // Every step the pointer crossed since the last event, so a fast stroke leaves no gaps.
    const auto first = strokeStep < 0 ? step : std::min(step, strokeStep);
    const auto last = strokeStep < 0 ? step : std::max(step, strokeStep);
    for (int s = first; s <= last; ++s)
        if (s == step || s != strokeStep)
            write(strokeLane, s, value);

    strokeStep = step;
    hover = { strokeLane, step };
    announce(hover);
    repaint();
}

void StepPatternEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    int l = 0;
    int s = 0;
    if (cellAt(e.getPosition(), l, s) && laneInfo(l).kind == LaneKind::Bipolar)
        setValueUndoable(l, s, 0.0f);
}

void StepPatternEditor::nudge(Cell cell, int direction)
{
    if (!cell.valid() || direction == 0)
        return;

    if (laneInfo(cell.lane).kind == LaneKind::Gate)
    {
        setValueUndoable(cell.lane, cell.step, direction > 0 ? 1.0f : 0.0f);
        return;
    }

    const auto snap = laneInfo(cell.lane).snap;
    const auto amount = snap > 0.0f ? snap : ST::kStep;
    const auto current = access.pin(cell.lane, cell.step);
    setValueUndoable(
        cell.lane, cell.step, snapped(cell.lane, current + static_cast<float>(direction) * amount, false));
}

void StepPatternEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    int l = 0;
    int s = 0;
    if (!cellAt(e.getPosition(), l, s) || same(wheel.deltaY, 0.0f))
        return;

    nudge({ l, s }, wheel.deltaY > 0.0f ? 1 : -1);
}

void StepPatternEditor::moveCursor(int dLane, int dStep)
{
    cursor.lane = std::clamp(cursor.lane + dLane, 0, std::max(0, access.rows() - 1));
    cursor.step = std::clamp(cursor.step + dStep, 0, std::max(0, access.columns() - 1));
    announce(cursor);
    repaint();
}

bool StepPatternEditor::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();

    if (code == juce::KeyPress::leftKey)
        moveCursor(0, -1);
    else if (code == juce::KeyPress::rightKey)
        moveCursor(0, 1);
    else if (code == juce::KeyPress::upKey)
        moveCursor(-1, 0);
    else if (code == juce::KeyPress::downKey)
        moveCursor(1, 0);
    else if (code == juce::KeyPress::pageUpKey || key.getTextCharacter() == '+' ||
             key.getTextCharacter() == '=')
        nudge(cursor, 1);
    else if (code == juce::KeyPress::pageDownKey || key.getTextCharacter() == '-')
        nudge(cursor, -1);
    else if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey)
    {
        if (laneInfo(cursor.lane).kind != LaneKind::Gate)
            return false;
        setValueUndoable(cursor.lane, cursor.step, access.pin(cursor.lane, cursor.step) > 0.5f ? 0.0f : 1.0f);
    }
    else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        setValueUndoable(cursor.lane, cursor.step, defaultValue(cursor.lane));
    else
        return false;

    return true;
}

void StepPatternEditor::focusGained(FocusChangeType)
{
    announce(cursor);
    repaint();
}

void StepPatternEditor::focusLost(FocusChangeType)
{
    announce(hover);
    repaint();
}

} // namespace relic::gui
