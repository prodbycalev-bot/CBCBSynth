#include "Switches.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;

namespace
{
constexpr int kLedSize = 11;
constexpr int kLedCaptionGap = 4;
constexpr int kLedCaptionWidth = 46;

/** Lever switch geometry: label column width beside a vertical slot, label row under a
    horizontal one, and the lever's size relative to the slot. */
constexpr int kLabelColumn = 16;
constexpr int kLabelRow = 12;
constexpr float kLeverInset = 2.5f;
constexpr float kLeverLength = 0.42f; ///< fraction of the slot's long side (2 positions)

juce::String captionOf(const ControlDef& def)
{
    return juce::String::fromUTF8(def.caption.data(), static_cast<int>(def.caption.size()));
}

std::unique_ptr<juce::AccessibilityHandler>
toggleHandler(juce::Component& c, std::function<void()> toggle, std::function<bool()> isOn)
{
    struct Handler final : juce::AccessibilityHandler
    {
        Handler(juce::Component& comp, std::function<void()> doToggle, std::function<bool()> on)
            : juce::AccessibilityHandler(comp,
                                         juce::AccessibilityRole::toggleButton,
                                         juce::AccessibilityActions{}.addAction(
                                             juce::AccessibilityActionType::toggle, std::move(doToggle)))
            , state(std::move(on))
        {
        }

        [[nodiscard]] juce::AccessibleState getCurrentState() const override
        {
            auto s = juce::AccessibilityHandler::getCurrentState().withCheckable();
            return state() ? s.withChecked() : s;
        }

        std::function<bool()> state;
    };

    return std::make_unique<Handler>(c, std::move(toggle), std::move(isOn));
}
} // namespace

// --------------------------------------------------------------------------------------- LedToggle

LedToggle::LedToggle(const ControlDef& definition, bool captionIsAbove)
    : BindableControl(definition)
    , captionAbove(captionIsAbove)
{
}

void LedToggle::place(juce::Point<int> centre)
{
    if (!captionAbove)
    {
        setBounds(juce::Rectangle<int>{ kLedSize + 6, kLedSize + 6 }.withCentre(centre));
        return;
    }

    const auto captionHeight = juce::roundToInt(t::type::kCaption * 1.3f);
    const auto top = centre.y - kLedSize / 2 - kLedCaptionGap - captionHeight;
    setBounds(centre.x - kLedCaptionWidth / 2, top, kLedCaptionWidth, centre.y + kLedSize / 2 + 3 - top);
}

juce::Rectangle<float> LedToggle::ledBounds() const
{
    const auto size = static_cast<float>(kLedSize);
    return { (static_cast<float>(getWidth()) - size) * 0.5f,
             static_cast<float>(getHeight()) - size - 3.0f,
             size,
             size };
}

void LedToggle::paint(juce::Graphics& g)
{
    if (captionAbove)
    {
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(g,
                           captionOf(binding().definition()),
                           { 0.0f, 0.0f, static_cast<float>(getWidth()), t::type::kCaption * 1.3f },
                           RelicLookAndFeel::fontFor(*this, TextStyle::Caption),
                           t::type::kCaptionTracking,
                           juce::Justification::centred);
    }

    paint::led(g, ledBounds(), isOn());

    if (hasKeyboardFocus(false))
        paint::focusRing(g, ledBounds().expanded(2.0f), t::radius::kLed + 2.0f);
}

void LedToggle::toggle()
{
    auto& b = binding();

    if (b.numSteps() > 2)
    {
        if (isOn())
            onStep = b.stepIndex();

        b.setAsGesture(isOn() ? 0.0f : b.valueForStep(onStep));
    }
    else
    {
        b.setAsGesture(isOn() ? 0.0f : 1.0f);
    }

    repaint();
}

void LedToggle::mouseUp(const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && ledBounds().expanded(4.0f).contains(e.position))
        toggle();
}

bool LedToggle::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
    {
        toggle();
        return true;
    }

    return false;
}

std::unique_ptr<juce::AccessibilityHandler> LedToggle::createAccessibilityHandler()
{
    return toggleHandler(*this, [this] { toggle(); }, [this] { return isOn(); });
}

// ------------------------------------------------------------------------------------- LeverSwitch

LeverSwitch::LeverSwitch(const ControlDef& definition,
                         std::vector<Position> switchPositions,
                         Orientation switchOrientation)
    : BindableControl(definition)
    , positions(std::move(switchPositions))
    , orientation(switchOrientation)
{
    jassert(positions.size() >= 2);
}

void LeverSwitch::place(juce::Rectangle<int> slot)
{
    if (orientation == Orientation::Vertical)
    {
        setBounds(slot.withWidth(slot.getWidth() + kLabelColumn + 4));
        slotInSelf = slot.withPosition(0, 0);
    }
    else
    {
        const auto labelled = slot.withHeight(slot.getHeight() + kLabelRow + 2).expanded(6, 0);
        setBounds(labelled);
        slotInSelf = slot.withPosition(6, 0);
    }
}

juce::Rectangle<float> LeverSwitch::slotBounds() const
{
    return slotInSelf.toFloat();
}

juce::Point<float> LeverSwitch::positionCentre(int index) const
{
    const auto slot = slotBounds();
    const auto n = static_cast<float>(positions.size());
    const auto f = (static_cast<float>(index) + 0.5f) / n;

    return orientation == Orientation::Vertical
               ? juce::Point<float>{ slot.getCentreX(), slot.getY() + f * slot.getHeight() }
               : juce::Point<float>{ slot.getX() + f * slot.getWidth(), slot.getCentreY() };
}

int LeverSwitch::positionAt(juce::Point<float> p) const
{
    const auto slot = slotBounds();
    const auto f = orientation == Orientation::Vertical ? (p.y - slot.getY()) / slot.getHeight()
                                                        : (p.x - slot.getX()) / slot.getWidth();
    const auto n = static_cast<int>(positions.size());
    return std::clamp(static_cast<int>(f * static_cast<float>(n)), 0, n - 1);
}

void LeverSwitch::paint(juce::Graphics& g)
{
    const auto slot = slotBounds();
    paint::well(g, slot, t::c(t::colour::kBgOuter), t::radius::kControl);

    // The lever: a short metal block at the selected position.
    const auto vertical = orientation == Orientation::Vertical;
    const auto longSide = vertical ? slot.getHeight() : slot.getWidth();
    const auto leverLong = longSide * kLeverLength * 2.0f / static_cast<float>(positions.size());
    const auto centre = positionCentre(position());
    const auto lever =
        vertical
            ? juce::Rectangle<float>{ slot.getWidth() - kLeverInset * 2.0f, leverLong }.withCentre(centre)
            : juce::Rectangle<float>{ leverLong, slot.getHeight() - kLeverInset * 2.0f }.withCentre(centre);

    g.setGradientFill({ t::c(t::colour::kKnobTop).brighter(0.5f),
                        lever.getTopLeft(),
                        t::c(t::colour::kKnobBottom),
                        lever.getBottomRight(),
                        false });
    g.fillRoundedRectangle(lever, t::radius::kLed);
    g.setColour(t::c(t::colour::kBevelDark));
    g.drawRoundedRectangle(lever, t::radius::kLed, t::stroke::kHairline * 0.7f);

    // Position labels: icons beside a vertical slot, words under a horizontal one.
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Small);
    g.setFont(juce::Font{ font });

    for (int i = 0; i < static_cast<int>(positions.size()); ++i)
    {
        const auto& pos = positions[static_cast<std::size_t>(i)];
        const auto c = positionCentre(i);
        const auto colour = i == position() ? t::c(t::colour::kAccent) : t::c(t::colour::kText);

        if (vertical)
        {
            const auto area =
                juce::Rectangle<float>{ static_cast<float>(kLabelColumn), static_cast<float>(kLabelColumn) }
                    .withCentre({ slot.getRight() + 3.0f + kLabelColumn * 0.5f, c.y });
            if (pos.icon)
                drawIcon(g, *pos.icon, area.reduced(2.0f), colour, t::stroke::kHairline * 1.2f);
            else
            {
                g.setColour(colour);
                g.drawText(pos.label, area, juce::Justification::centred, false);
            }
        }
        else
        {
            const auto area =
                juce::Rectangle<float>{ slot.getWidth() / static_cast<float>(positions.size()) + 8.0f,
                                        static_cast<float>(kLabelRow) }
                    .withCentre({ c.x, slot.getBottom() + 2.0f + kLabelRow * 0.5f });
            g.setColour(colour);
            g.drawText(pos.label, area, juce::Justification::centred, false);
        }
    }

    if (hasKeyboardFocus(false))
        paint::focusRing(g, slot.expanded(2.0f), t::radius::kControl + 2.0f);
}

void LeverSwitch::select(int index)
{
    auto& b = binding();
    const auto clamped = std::clamp(index, 0, static_cast<int>(positions.size()) - 1);

    if (clamped == position())
        return;

    b.setAsGesture(b.valueForStep(clamped));
    repaint();
}

void LeverSwitch::mouseDown(const juce::MouseEvent& e)
{
    select(positionAt(e.position));
}

void LeverSwitch::mouseDrag(const juce::MouseEvent& e)
{
    select(positionAt(e.position));
}

bool LeverSwitch::keyPressed(const juce::KeyPress& key)
{
    const auto forward =
        orientation == Orientation::Vertical ? juce::KeyPress::downKey : juce::KeyPress::rightKey;
    const auto back = orientation == Orientation::Vertical ? juce::KeyPress::upKey : juce::KeyPress::leftKey;

    if (key == forward)
    {
        select(position() + 1);
        return true;
    }

    if (key == back)
    {
        select(position() - 1);
        return true;
    }

    return false;
}

std::unique_ptr<juce::AccessibilityHandler> LeverSwitch::createAccessibilityHandler()
{
    struct Value final : juce::AccessibilityTextValueInterface
    {
        explicit Value(LeverSwitch& s)
            : owner(s)
        {
        }

        [[nodiscard]] bool isReadOnly() const override { return true; }

        [[nodiscard]] juce::String getCurrentValueAsString() const override { return owner.binding().text(); }

        void setValueAsString(const juce::String&) override {}

        LeverSwitch& owner;
    };

    return std::make_unique<juce::AccessibilityHandler>(
        *this,
        juce::AccessibilityRole::slider,
        juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{ std::make_unique<Value>(*this) });
}

// -------------------------------------------------------------------------------- SegmentedControl

SegmentedControl::SegmentedControl(const ControlDef& definition,
                                   juce::StringArray segmentLabels,
                                   Orientation segmentOrientation)
    : BindableControl(definition)
    , labels(std::move(segmentLabels))
    , orientation(segmentOrientation)
{
}

SegmentedControl::SegmentedControl(const ControlDef& definition,
                                   juce::StringArray segmentLabels,
                                   Orientation segmentOrientation,
                                   std::function<void(int)> onChange,
                                   int initial)
    : BindableControl(definition)
    , labels(std::move(segmentLabels))
    , orientation(segmentOrientation)
    , localIndex(initial)
    , changed(std::move(onChange))
{
    markAsViewState();
}

void SegmentedControl::setGap(int pixels)
{
    gap = pixels;
    repaint();
}

int SegmentedControl::selected() const noexcept
{
    return isViewState() ? localIndex : binding().stepIndex();
}

juce::Rectangle<float> SegmentedControl::segment(int index) const
{
    const auto n = static_cast<float>(labels.size());
    const auto g = static_cast<float>(gap);
    const auto b = getLocalBounds().toFloat();

    if (orientation == Orientation::Vertical)
    {
        const auto h = (b.getHeight() - g * (n - 1.0f)) / n;
        return { b.getX(), b.getY() + static_cast<float>(index) * (h + g), b.getWidth(), h };
    }

    const auto w = (b.getWidth() - g * (n - 1.0f)) / n;
    return { b.getX() + static_cast<float>(index) * (w + g), b.getY(), w, b.getHeight() };
}

void SegmentedControl::paint(juce::Graphics& g)
{
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Small);

    for (int i = 0; i < labels.size(); ++i)
    {
        const auto area = segment(i).reduced(0.5f);
        const auto lit = i == selected();
        paint::controlPlate(g, area, lit);
        g.setColour(lit ? t::c(t::colour::kTextOnAccent) : t::c(t::colour::kText));
        paint::fittedText(g, labels[i], area, font, t::type::kCaptionTracking, juce::Justification::centred);
    }

    if (hasKeyboardFocus(false))
        paint::focusRing(g, getLocalBounds().toFloat().reduced(0.5f), t::radius::kControl);
}

void SegmentedControl::select(int index)
{
    const auto clamped = std::clamp(index, 0, labels.size() - 1);

    if (isViewState())
    {
        localIndex = clamped;
        if (changed)
            changed(clamped);
    }
    else
    {
        auto& b = binding();
        b.setAsGesture(b.valueForStep(clamped));
    }

    repaint();
}

void SegmentedControl::mouseUp(const juce::MouseEvent& e)
{
    if (!e.mouseWasClicked())
        return;

    for (int i = 0; i < labels.size(); ++i)
        if (segment(i).contains(e.position))
            select(i);
}

bool SegmentedControl::keyPressed(const juce::KeyPress& key)
{
    const auto vertical = orientation == Orientation::Vertical;
    const auto forward = vertical ? juce::KeyPress::downKey : juce::KeyPress::rightKey;
    const auto back = vertical ? juce::KeyPress::upKey : juce::KeyPress::leftKey;

    if (key == forward)
    {
        select(selected() + 1);
        return true;
    }

    if (key == back)
    {
        select(selected() - 1);
        return true;
    }

    return false;
}

} // namespace relic::gui
