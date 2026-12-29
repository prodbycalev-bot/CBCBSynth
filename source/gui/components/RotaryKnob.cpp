#include "RotaryKnob.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

#include <algorithm>
#include <cmath>

namespace relic::gui
{

namespace t = tokens;

namespace
{
/** Room for the scale labels beside the sweep, and for the value line under the knob. */
constexpr int kLabelMargin = 13;
constexpr int kScaleBelow = 10;
constexpr int kValueBelow = 13;
constexpr float kLabelOrbit = 9.0f; ///< scale label centres sit this far beyond the ticks

/** The type-in field: a little wider than the knob, one line high. */
constexpr int kTypeInHeight = 16;

juce::String captionText(const ControlDef& def)
{
    return juce::String::fromUTF8(def.caption.data(), static_cast<int>(def.caption.size()));
}
} // namespace

RotaryKnob::RotaryKnob(const ControlDef& definition, KnobLook knobLook)
    : BindableControl(definition)
    , look(std::move(knobLook))
{
}

juce::String RotaryKnob::scaleLabel(float normalised) const
{
    // A scale label is the value as the readout shows it, shortened to fit under the sweep: the
    // number without its unit, except where the unit changes the meaning (k for kHz, s and ms).
    auto full = binding().text(normalised).trim();
    const auto* spec = binding().spec();

    if (spec == nullptr || !binding().choiceNames().isEmpty())
        return full;

    int numberEnd = 0;

    while (numberEnd < full.length() &&
           (juce::CharacterFunctions::isDigit(full[numberEnd]) || full[numberEnd] == '.' ||
            full[numberEnd] == '-' || full[numberEnd] == '+'))
        ++numberEnd;

    auto number = full.substring(0, numberEnd);
    const auto unit = full.substring(numberEnd).trim();

    if (number.containsChar('.'))
        number = number.trimCharactersAtEnd("0").trimCharactersAtEnd(".");

    // A sign only where the range has both: "+0" on a 0-to-100 knob reads as an offset.
    if (number.startsWith("+") && spec->range.minValue >= 0.0f)
        number = number.substring(1);

    // Zero needs no unit, and the space under a knob is tight.
    if (number == "0" || number == "-0")
        return "0";

    if (unit == "kHz")
        return number + "k";

    if (unit == "s" || unit == "ms")
        return number + unit;

    return number;
}

void RotaryKnob::parameterBound()
{
    // Only where the design draws a scale: the filter display's small knobs show their value
    // instead, and labels there would overlap it.
    if (look.minLabel.isNotEmpty())
        look.minLabel = scaleLabel(0.0f);

    if (look.maxLabel.isNotEmpty())
        look.maxLabel = scaleLabel(1.0f);
}

void RotaryKnob::place(juce::Point<int> centre, int captionY)
{
    const auto captionHeight = juce::roundToInt(t::type::kCaption * 1.3f);
    const auto extent = look.radius + juce::roundToInt(t::knob::kTickGap) + kLabelMargin;

    const auto top = look.showCaption ? captionY - captionHeight / 2 : centre.y - extent;
    captionSpace = centre.y - top;

    const auto bottom = centre.y + look.radius + kScaleBelow + (look.showValue ? kValueBelow : 0);
    setBounds(centre.x - extent, top, extent * 2, bottom - top);
}

juce::Point<float> RotaryKnob::knobCentre() const noexcept
{
    return { static_cast<float>(getWidth()) * 0.5f, static_cast<float>(captionSpace) };
}

void RotaryKnob::paint(juce::Graphics& g)
{
    const auto& b = binding();
    const auto centre = knobCentre();
    const auto radius = static_cast<float>(look.radius);
    const auto width = static_cast<float>(getWidth());

    if (look.showCaption)
    {
        const auto captionHeight = t::type::kCaption * 1.3f;
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(g,
                           captionText(b.definition()),
                           { 0.0f, 0.0f, width, captionHeight },
                           RelicLookAndFeel::fontFor(*this, TextStyle::Caption),
                           t::type::kCaptionTracking,
                           juce::Justification::centred);
    }

    paint::knob(g, centre, radius, b.value(), look.bipolar, b.numSteps());
    paintModulationRing(g, centre, radius);

    // Scale labels at the ends of the sweep.
    const auto scaleFont = RelicLookAndFeel::fontFor(*this, TextStyle::Scale);
    g.setFont(juce::Font{ scaleFont });
    g.setColour(t::c(t::colour::kTextDim));
    const auto orbit = radius + t::knob::kTickGap + kLabelOrbit;
    const auto labelBox = [&](float angle)
    {
        return juce::Rectangle<float>{ static_cast<float>(kLabelMargin) * 2.0f, scaleFont.getHeight() }
            .withCentre(centre.getPointOnCircumference(orbit, angle));
    };
    g.drawText(look.minLabel, labelBox(t::knob::kStartAngle), juce::Justification::centred, false);
    g.drawText(look.maxLabel, labelBox(t::knob::kEndAngle), juce::Justification::centred, false);

    if (look.showValue)
    {
        g.setColour(t::c(t::colour::kText));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Readout) });
        g.drawText(b.text(),
                   juce::Rectangle<float>{ 0.0f,
                                           centre.y + radius + static_cast<float>(kScaleBelow) - 2.0f,
                                           width,
                                           static_cast<float>(kValueBelow) },
                   juce::Justification::centred,
                   false);
    }

    if (hasKeyboardFocus(false))
        paint::focusRing(
            g,
            juce::Rectangle<float>{ radius * 2.0f + 4.0f, radius * 2.0f + 4.0f }.withCentre(centre),
            radius + 2.0f);
}

float RotaryKnob::modulationDepth() const
{
    const auto* spec = binding().spec();

    if (spec == nullptr || !spec->isModDestination)
        return 0.0f;

    const auto* host = findParentComponentOfClass<ModulationHost>();
    return host != nullptr ? host->modulationDepth(spec->id) : 0.0f;
}

void RotaryKnob::paintModulationRing(juce::Graphics& g, juce::Point<float> centre, float radius) const
{
    // From the knob's value to where the routed amounts would take it at full source: the
    // depth of modulation, not its live value (which needs audio-thread telemetry, RELIC-034).
    const auto depth = modulationDepth();

    if (std::abs(depth) < 1.0e-4f)
        return;

    const auto value = binding().value();
    const auto target = std::clamp(value + depth, 0.0f, 1.0f);
    const auto angle = [](float v)
    { return t::knob::kStartAngle + v * (t::knob::kEndAngle - t::knob::kStartAngle); };
    const auto ring = radius + t::knob::kModRingGap;

    juce::Path arc;
    arc.addCentredArc(centre.x, centre.y, ring, ring, 0.0f, angle(value), angle(target), true);

    juce::Path dotted;
    const float dashes[] = { t::knob::kModRingDash, t::knob::kModRingDash };
    juce::PathStrokeType{ t::stroke::kModRing, juce::PathStrokeType::curved, juce::PathStrokeType::butt }
        .createDashedStroke(dotted, arc, dashes, 2);
    g.setColour(t::c(t::colour::kLogoPink));
    g.fillPath(dotted);
}

void RotaryKnob::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isAltDown())
    {
        showTypeIn();
        return;
    }

    if (e.mods.isPopupMenu())
    {
        // "Modulate with" (brief §6.3), for a control the matrix can move.
        if (const auto* spec = binding().spec(); spec != nullptr && spec->isModDestination)
        {
            if (auto* host = findParentComponentOfClass<ModulationHost>())
                host->showModulationMenu(*this, spec->id);
        }

        return;
    }

    auto& b = binding();
    dragValue = b.value();
    lastDragY = e.position.y;
    dragging = true;
    b.begin();
    showValuePopup();
}

void RotaryKnob::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging)
        return;

    // Incremental, so pressing or releasing shift mid-drag changes the rate without a jump.
    const auto pixels = e.mods.isShiftDown() ? t::knob::kFineDragPixels : t::knob::kDragPixels;
    dragValue = std::clamp(dragValue + (lastDragY - e.position.y) / pixels, 0.0f, 1.0f);
    lastDragY = e.position.y;

    binding().set(dragValue);
    repaint();
    showValuePopup();
}

void RotaryKnob::mouseUp(const juce::MouseEvent&)
{
    if (!dragging)
        return;

    dragging = false;
    binding().end();
    hideValuePopup();
}

void RotaryKnob::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isAltDown())
        return;

    // The first click of the double-click already opened and closed an empty gesture; the reset
    // is its own gesture so the host records it as one change.
    auto& b = binding();
    b.setAsGesture(b.defaultValue());
    repaint();
}

void RotaryKnob::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const auto delta = std::fabs(wheel.deltaY) > std::fabs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX;

    if (std::fabs(delta) > 0.0f)
        nudge((delta > 0.0f) != wheel.isReversed ? 1 : -1);
}

bool RotaryKnob::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::rightKey)
    {
        nudge(1);
        return true;
    }

    if (key == juce::KeyPress::downKey || key == juce::KeyPress::leftKey)
    {
        nudge(-1);
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        showTypeIn();
        return true;
    }

    return false;
}

void RotaryKnob::nudge(int direction)
{
    auto& b = binding();

    if (!b.isBound())
        return;

    const auto steps = b.numSteps();
    const auto next = steps >= 2 ? b.valueForStep(b.stepIndex() + direction)
                                 : b.value() + static_cast<float>(direction) * t::knob::kWheelStep;
    b.setAsGesture(next);
    repaint();
}

void RotaryKnob::showTypeIn()
{
    if (!binding().isBound())
        return;

    typeIn = std::make_unique<juce::TextEditor>();
    typeIn->setJustification(juce::Justification::centred);
    typeIn->setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Readout) });
    typeIn->setText(binding().text(), false);
    typeIn->selectAll();
    typeIn->onReturnKey = [this] { commitTypeIn(); };
    typeIn->onEscapeKey = [this] { typeIn.reset(); };
    typeIn->onFocusLost = [this] { commitTypeIn(); };

    const auto centre = knobCentre().toInt();
    typeIn->setBounds(juce::Rectangle<int>{ getWidth(), kTypeInHeight }.withCentre(centre));
    addAndMakeVisible(*typeIn);

    // Only an on-screen component can take focus (JUCE asserts otherwise). A user typing is always
    // looking at the knob; an off-screen render, as in the tests, has no one to type.
    if (typeIn->isShowing())
        typeIn->grabKeyboardFocus();
}

void RotaryKnob::commitTypeIn()
{
    if (typeIn == nullptr)
        return;

    // Return and the focus loss that follows it would otherwise both commit.
    typeIn->onFocusLost = nullptr;
    typeIn->onReturnKey = nullptr;

    if (const auto parsed = binding().parse(typeIn->getText()))
        binding().setAsGesture(*parsed);

    // Destroying the editor from inside its own callback is unsafe; defer it to the message loop.
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<RotaryKnob>(this)]
        {
            if (safe != nullptr)
            {
                safe->typeIn.reset();
                safe->repaint();
            }
        });
}

// ----------------------------------------------------------------------------------- accessibility

namespace
{
class KnobValue final : public juce::AccessibilityRangedNumericValueInterface
{
public:
    explicit KnobValue(RotaryKnob& owner)
        : knob(owner)
    {
    }

    [[nodiscard]] bool isReadOnly() const override { return !knob.binding().isBound(); }

    [[nodiscard]] double getCurrentValue() const override { return knob.binding().value(); }

    void setValue(double newValue) override { knob.binding().setAsGesture(static_cast<float>(newValue)); }

    [[nodiscard]] AccessibleValueRange getRange() const override
    {
        const auto steps = knob.binding().numSteps();
        const auto interval =
            steps >= 2 ? 1.0 / static_cast<double>(steps - 1) : static_cast<double>(t::knob::kWheelStep);
        return { { 0.0, 1.0 }, interval };
    }

private:
    RotaryKnob& knob;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> RotaryKnob::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(
        *this,
        juce::AccessibilityRole::slider,
        juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{ std::make_unique<KnobValue>(*this) });
}

} // namespace relic::gui
