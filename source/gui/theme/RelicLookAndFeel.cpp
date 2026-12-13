#include "RelicLookAndFeel.h"

#include "Assets.h"
#include "Paint.h"
#include "Tokens.h"

namespace relic::gui
{

namespace t = tokens;

namespace
{
juce::Typeface::Ptr loadTypeface(const char* fileName)
{
    const auto bytes = assets::file(fileName);
    jassert(!bytes.empty()); // the font is listed in source/gui/CMakeLists.txt but was not embedded

    if (bytes.empty())
        return nullptr;

    return juce::Typeface::createSystemTypefaceFor(bytes.data(), bytes.size());
}

struct StyleSpec
{
    float height;
    float tracking;
    int face; ///< 0 regular, 1 semibold, 2 bold, 3 mono
};

StyleSpec specFor(TextStyle style) noexcept
{
    switch (style)
    {
    case TextStyle::PanelTitle: return { t::type::kPanelTitle, t::type::kTitleTracking, 2 };
    case TextStyle::DisplayTitle: return { t::type::kDisplayTitle, t::type::kCaptionTracking, 2 };
    case TextStyle::HeaderLabel: return { t::type::kHeaderLabel, t::type::kCaptionTracking, 1 };
    case TextStyle::HeaderValue: return { t::type::kHeaderValue, 0.0f, 1 };
    case TextStyle::Caption: return { t::type::kCaption, t::type::kCaptionTracking, 2 };
    case TextStyle::Scale: return { t::type::kScale, 0.0f, 1 };
    case TextStyle::Control: return { t::type::kControl, 0.0f, 1 };
    case TextStyle::Small: return { t::type::kSmall, t::type::kCaptionTracking, 2 };
    case TextStyle::Readout: return { t::type::kReadout, 0.0f, 3 };
    case TextStyle::LogoCaption: return { t::type::kLogoCaption, t::type::kLogoCaptionTracking, 2 };
    case TextStyle::Popup: return { t::type::kPopup, 0.0f, 3 };
    }

    return { t::type::kControl, 0.0f, 0 };
}
} // namespace

RelicLookAndFeel::RelicLookAndFeel()
    : regular(loadTypeface("Inter-Regular.otf"))
    , semiBold(loadTypeface("Inter-SemiBold.otf"))
    , bold(loadTypeface("Inter-Bold.otf"))
    , mono(loadTypeface("JetBrainsMono-Medium.ttf"))
{
    setColour(juce::ResizableWindow::backgroundColourId, t::c(t::colour::kBgOuter));
    setColour(juce::ComboBox::textColourId, t::c(t::colour::kText));
    setColour(juce::ComboBox::arrowColourId, t::c(t::colour::kText));
    setColour(juce::PopupMenu::backgroundColourId, t::c(t::colour::kPanelDeep));
    setColour(juce::PopupMenu::textColourId, t::c(t::colour::kText));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, t::c(t::colour::kAccentDeep));
    setColour(juce::PopupMenu::highlightedTextColourId, t::c(t::colour::kAccent));
    setColour(juce::TextEditor::textColourId, t::c(t::colour::kText));
    setColour(juce::TextEditor::highlightColourId, t::c(t::colour::kAccentDeep));
    setColour(juce::TextEditor::highlightedTextColourId, t::c(t::colour::kAccent));
    setColour(juce::CaretComponent::caretColourId, t::c(t::colour::kAccent));
    setColour(juce::Label::textColourId, t::c(t::colour::kText));

    if (regular != nullptr)
        setDefaultSansSerifTypeface(regular);
}

juce::FontOptions RelicLookAndFeel::font(TextStyle style) const
{
    const auto spec = specFor(style);
    const juce::Typeface::Ptr faces[] = { regular, semiBold, bold, mono };
    const auto& face = faces[spec.face];

    // Built from the typeface, not given it afterwards: a default FontOptions already carries the
    // "Regular" style, and withTypeface() asserts that name and style are empty because a typeface
    // overrides both.
    const auto base = face != nullptr ? juce::FontOptions{ face } : juce::FontOptions{};
    return base.withHeight(spec.height).withKerningFactor(spec.tracking);
}

juce::FontOptions RelicLookAndFeel::fontFor(const juce::Component& component, TextStyle style)
{
    if (const auto* laf = dynamic_cast<const RelicLookAndFeel*>(&component.getLookAndFeel()))
        return laf->font(style);

    const auto spec = specFor(style);
    return juce::FontOptions{}.withHeight(spec.height);
}

// ---------------------------------------------------------------------------------------- ComboBox

void RelicLookAndFeel::drawComboBox(
    juce::Graphics& g, int width, int height, bool isButtonDown, int, int, int, int, juce::ComboBox& box)
{
    const auto bounds =
        juce::Rectangle<float>{ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) };
    paint::controlPlate(g, bounds, false, isButtonDown);

    // The arrow sits in its own square well on the right, as in the reference's header dropdowns.
    paint::menuArrow(g, bounds, box.isEnabled());

    if (box.hasKeyboardFocus(false))
        paint::focusRing(g, bounds.reduced(1.0f), t::radius::kControl);
}

juce::Font RelicLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    const auto style =
        box.getProperties().getWithDefault("relicTextStyle", static_cast<int>(TextStyle::Control));
    return juce::Font{ font(static_cast<TextStyle>(static_cast<int>(style))) };
}

void RelicLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    const auto padding = box.getHeight() / 3;
    label.setBounds(padding, 0, box.getWidth() - box.getHeight() - padding, box.getHeight());
    label.setFont(getComboBoxFont(box));
}

juce::PopupMenu::Options RelicLookAndFeel::getOptionsForComboBoxPopupMenu(juce::ComboBox& box,
                                                                          juce::Label& label)
{
    return LookAndFeel_V4::getOptionsForComboBoxPopupMenu(box, label).withStandardItemHeight(box.getHeight());
}

// --------------------------------------------------------------------------------------- PopupMenu

void RelicLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    const auto bounds =
        juce::Rectangle<float>{ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) };
    g.fillAll(t::c(t::colour::kPanelDeep));
    g.setColour(t::c(t::colour::kAccentMid));
    g.drawRect(bounds, t::stroke::kHairline);
}

void RelicLookAndFeel::drawPopupMenuItem(juce::Graphics& g,
                                         const juce::Rectangle<int>& area,
                                         bool isSeparator,
                                         bool isActive,
                                         bool isHighlighted,
                                         bool isTicked,
                                         bool,
                                         const juce::String& text,
                                         const juce::String&,
                                         const juce::Drawable*,
                                         const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour(t::c(t::colour::kPlateBorder));
        g.fillRect(area.withSizeKeepingCentre(area.getWidth() - 8, 1));
        return;
    }

    if (isHighlighted && isActive)
    {
        g.setColour(t::c(t::colour::kAccentDeep));
        g.fillRect(area);
    }

    const auto textArea = area.reduced(area.getHeight() / 2, 0);
    g.setColour(isTicked ? t::c(t::colour::kAccent)
                         : t::c(t::colour::kText).withAlpha(isActive ? 1.0f : t::alpha::kDisabledText));
    g.setFont(getPopupMenuFont());
    g.drawFittedText(text, textArea, juce::Justification::centredLeft, 1);
}

juce::Font RelicLookAndFeel::getPopupMenuFont()
{
    return juce::Font{ font(TextStyle::Control) };
}

// -------------------------------------------------------------------------------------- TextEditor

void RelicLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour(t::c(t::colour::kPanelDeep));
    g.fillRoundedRectangle(
        0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), t::radius::kControl);
}

void RelicLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour(t::c(t::colour::kAccent));
    g.drawRoundedRectangle(0.5f,
                           0.5f,
                           static_cast<float>(width) - 1.0f,
                           static_cast<float>(height) - 1.0f,
                           t::radius::kControl,
                           t::stroke::kHairline);
}

} // namespace relic::gui
