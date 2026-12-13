#include "Panel.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;

Panel::Panel(layout::Box box, juce::String panelTitle, int panelTitleY, bool drawPlate)
    : area(box)
    , title(std::move(panelTitle))
    , titleY(panelTitleY)
    , plate(drawPlate)
{
    setBounds(box.rect());
    setTitle(title.isNotEmpty() ? title : juce::String{});
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
}

void Panel::paint(juce::Graphics& g)
{
    if (plate)
        paint::panel(g, *this, getLocalBounds().toFloat(), title, static_cast<float>(titleY - area.y));

    paintDecorations(g);
}

RotaryKnob&
Panel::knob(ControlSet& set, const ControlDef& def, KnobLook look, layout::Pt centre, int captionY)
{
    auto& k = own(std::make_unique<RotaryKnob>(def, std::move(look)));
    k.place(local(centre), captionY - area.y);
    addAndMakeVisible(k);
    set.controls.push_back(&k);
    return k;
}

LedToggle& Panel::led(ControlSet& set, const ControlDef& def, layout::Pt centre, bool captionAbove)
{
    auto& l = own(std::make_unique<LedToggle>(def, captionAbove));
    l.place(local(centre));
    addAndMakeVisible(l);
    set.controls.push_back(&l);
    return l;
}

LeverSwitch& Panel::lever(ControlSet& set,
                          const ControlDef& def,
                          std::vector<LeverSwitch::Position> positions,
                          LeverSwitch::Orientation orientation,
                          layout::Box slot)
{
    auto& s = own(std::make_unique<LeverSwitch>(def, std::move(positions), orientation));
    s.place(slot.in(area));
    addAndMakeVisible(s);
    set.controls.push_back(&s);
    return s;
}

ChoiceBox& Panel::choice(ControlSet& set,
                         const ControlDef& def,
                         const juce::String& placeholder,
                         layout::Box where,
                         TextStyle style)
{
    auto& c = own(std::make_unique<ChoiceBox>(def, placeholder, style));
    c.setBounds(where.in(area));
    addAndMakeVisible(c);
    set.controls.push_back(&c);
    return c;
}

SegmentedControl&
Panel::segmented(ControlSet& set, std::unique_ptr<SegmentedControl> control, layout::Box where)
{
    auto& s = own(std::move(control));
    s.setBounds(where.in(area));
    addAndMakeVisible(s);
    set.controls.push_back(&s);
    return s;
}

void Panel::label(juce::Graphics& g,
                  const juce::String& text,
                  layout::Pt centre,
                  TextStyle style,
                  juce::Colour colour,
                  juce::Justification justification,
                  int width) const
{
    const auto font = RelicLookAndFeel::fontFor(*this, style);
    const auto p = local(centre).toFloat();
    const auto w = static_cast<float>(width);
    auto box = juce::Rectangle<float>{ w, font.getHeight() * 1.3f }.withCentre(p);

    if (justification.testFlags(juce::Justification::left))
        box = box.withX(p.x);

    g.setColour(colour);
    paint::trackedText(g, text, box, font, font.getKerningFactor(), justification);
}

void Panel::labelPlate(juce::Graphics& g, layout::Box where, const juce::String& text) const
{
    const auto bounds = where.in(area).toFloat();
    paint::controlPlate(g, bounds, false);
    g.setColour(t::c(t::colour::kText));
    g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Caption) });
    g.drawFittedText(text, bounds.toNearestInt(), juce::Justification::centred, 2, 1.0f);
}

} // namespace relic::gui
