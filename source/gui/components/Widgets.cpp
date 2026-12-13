#include "Widgets.h"

#include "theme/Assets.h"
#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;

namespace
{
constexpr float kIconStroke = 1.7f;
constexpr float kIconFraction = 0.72f; ///< icon size relative to its button
constexpr int kPopupPadding = 6;
constexpr int kPopupGap = 4;     ///< between the popup and the control it describes
constexpr int kHalvingLimit = 2; ///< halve the logo while it is more than 2x the target
} // namespace

void markUnavailable(juce::Component& component, bool dim)
{
    component.setEnabled(false);
    component.setAlpha(dim ? t::alpha::kUnbound : 1.0f);
    component.setDescription("Not available yet.");
}

// --------------------------------------------------------------------------------------- ChoiceBox

ChoiceBox::ChoiceBox(const ControlDef& definition, juce::String placeholderText, TextStyle style)
    : BindableControl(definition)
    , placeholder(std::move(placeholderText))
{
    box.getProperties().set("relicTextStyle", static_cast<int>(style));
    box.setTitle(binding().name());
    box.onChange = [this]
    {
        const auto index = box.getSelectedItemIndex();
        if (binding().isBound() && index >= 0 && index != binding().stepIndex())
            binding().setAsGesture(binding().valueForStep(index));
    };
    addAndMakeVisible(box);
    setWantsKeyboardFocus(false); // the ComboBox takes focus itself
}

void ChoiceBox::resized()
{
    box.setBounds(getLocalBounds());
}

void ChoiceBox::rebuildChoices()
{
    const auto names = binding().choiceNames();

    if (builtFor == names.size() && builtFor > 0)
        return;

    box.clear(juce::dontSendNotification);

    if (names.isEmpty())
    {
        box.addItem(placeholder, 1);
        builtFor = 0;
    }
    else
    {
        box.addItemList(names, 1);
        builtFor = names.size();
    }
}

void ChoiceBox::valueChanged()
{
    rebuildChoices();
    box.setSelectedItemIndex(binding().isBound() ? binding().stepIndex() : 0, juce::dontSendNotification);
    box.setTitle(binding().name());
}

// -------------------------------------------------------------------------------------- IconButton

IconButton::IconButton(const juce::String& name, Icon buttonIcon, bool isAccent)
    : juce::Button(name)
    , icon(buttonIcon)
    , accent(isAccent)
{
    setTitle(name);
}

void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto bounds = getLocalBounds().toFloat();
    auto colour = accent ? t::c(t::colour::kAccent) : t::c(t::colour::kText);

    if (highlighted || down)
        colour = colour.brighter(0.2f);

    if (accent)
    {
        // The power button glows like the reference: a soft halo under the icon.
        juce::Path const glyph = iconPath(icon,
                                          bounds.withSizeKeepingCentre(bounds.getWidth() * kIconFraction,
                                                                       bounds.getHeight() * kIconFraction));
        paint::glowStroke(g, glyph, colour, kIconStroke * 1.3f);
    }
    else
    {
        drawIcon(g,
                 icon,
                 bounds.withSizeKeepingCentre(bounds.getWidth() * kIconFraction,
                                              bounds.getHeight() * kIconFraction),
                 colour,
                 kIconStroke);
    }

    if (hasKeyboardFocus(false))
        paint::focusRing(g, bounds.reduced(1.0f), t::radius::kControl);
}

// ------------------------------------------------------------------------------------- PlateButton

PlateButton::PlateButton(const juce::String& label, TextStyle textStyle, Look buttonLook)
    : juce::Button(label)
    , style(textStyle)
    , look(buttonLook)
{
    setTitle(label);
}

void PlateButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    const auto lit = getToggleState();
    paint::controlPlate(g, bounds, lit, down);

    auto colour = lit ? t::c(t::colour::kTextOnAccent) : t::c(t::colour::kText);
    if (highlighted && !lit)
        colour = t::c(t::colour::kAccent);

    g.setColour(colour);

    if (look == Look::Menu)
    {
        // Same text inset and arrow well as a combo box (RelicLookAndFeel::positionComboBoxText).
        const auto inset = bounds.getHeight() / 3.0f;
        const auto textArea = bounds.withTrimmedLeft(inset).withTrimmedRight(bounds.getHeight());
        paint::trackedText(g,
                           getButtonText(),
                           textArea,
                           RelicLookAndFeel::fontFor(*this, style),
                           0.0f,
                           juce::Justification::centredLeft);
        paint::menuArrow(g, bounds, isEnabled());
    }
    else
    {
        paint::trackedText(g,
                           getButtonText(),
                           bounds,
                           RelicLookAndFeel::fontFor(*this, style),
                           t::type::kCaptionTracking,
                           juce::Justification::centred);
    }

    if (hasKeyboardFocus(false))
        paint::focusRing(g, bounds, t::radius::kControl);
}

// -------------------------------------------------------------------------------------- FlatChoice

FlatChoice::FlatChoice(juce::String labelText,
                       juce::StringArray choiceTexts,
                       int initial,
                       std::function<void(int)> onChange)
    : label(std::move(labelText))
    , choices(std::move(choiceTexts))
    , index(initial)
    , changed(std::move(onChange))
{
    setTitle(label);
    setWantsKeyboardFocus(true);
}

void FlatChoice::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Small);
    g.setFont(juce::Font{ font });

    const auto labelWidth = juce::GlyphArrangement::getStringWidth(juce::Font{ font }, label) + 5.0f;
    g.setColour(t::c(t::colour::kText));
    g.drawText(label, bounds.withWidth(labelWidth), juce::Justification::centredLeft, false);

    auto rest = bounds.withTrimmedLeft(labelWidth);
    const auto value = choices[index];
    const auto valueWidth = juce::GlyphArrangement::getStringWidth(juce::Font{ font }, value) + 4.0f;
    g.drawText(value, rest.withWidth(valueWidth), juce::Justification::centredLeft, false);

    const auto arrow = rest.withTrimmedLeft(valueWidth)
                           .withWidth(bounds.getHeight() * 0.45f)
                           .withSizeKeepingCentre(bounds.getHeight() * 0.45f, bounds.getHeight() * 0.28f);
    juce::Path tri;
    tri.addTriangle(arrow.getTopLeft(), arrow.getTopRight(), { arrow.getCentreX(), arrow.getBottom() });
    g.setColour(t::c(t::colour::kAccent));
    g.fillPath(tri);

    if (hasKeyboardFocus(false))
        paint::focusRing(g, bounds.reduced(0.5f), t::radius::kControl);
}

void FlatChoice::select(int newIndex)
{
    index = std::clamp(newIndex, 0, choices.size() - 1);
    if (changed)
        changed(index);
    repaint();
}

void FlatChoice::mouseUp(const juce::MouseEvent& e)
{
    if (!e.mouseWasClicked())
        return;

    juce::PopupMenu menu;
    for (int i = 0; i < choices.size(); ++i)
        menu.addItem(i + 1, choices[i], true, i == index);

    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this),
                       [safe = juce::Component::SafePointer<FlatChoice>(this)](int result)
                       {
                           if (safe != nullptr && result > 0)
                               safe->select(result - 1);
                       });
}

bool FlatChoice::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::rightKey)
    {
        select(index + 1);
        return true;
    }

    if (key == juce::KeyPress::downKey || key == juce::KeyPress::leftKey)
    {
        select(index - 1);
        return true;
    }

    return false;
}

// -------------------------------------------------------------------------------------- ValuePopup

ValuePopup::ValuePopup()
{
    setInterceptsMouseClicks(false, false);
    setVisible(false);
}

void ValuePopup::show(juce::Rectangle<int> anchor, const juce::String& newText)
{
    text = newText;
    const auto font = juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Popup) };
    const auto width =
        juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, text)) + kPopupPadding * 2;
    const auto height = juce::roundToInt(font.getHeight()) + kPopupPadding;

    auto area = juce::Rectangle<int>{ width, height }.withCentre(
        { anchor.getCentreX(), anchor.getY() - kPopupGap - height / 2 });

    if (auto* parent = getParentComponent())
        area = area.constrainedWithin(parent->getLocalBounds());

    setBounds(area);
    setVisible(true);
    toFront(false);
    repaint();
}

void ValuePopup::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(t::c(t::colour::kPanelDeep));
    g.fillRoundedRectangle(bounds, t::radius::kControl);
    g.setColour(t::c(t::colour::kAccent));
    g.drawRoundedRectangle(bounds, t::radius::kControl, t::stroke::kHairline);
    g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Popup) });
    g.drawText(text, bounds, juce::Justification::centred, false);
}

// ---------------------------------------------------------------------------------------- LogoView

LogoView::LogoView()
    : source(assets::logo())
{
    jassert(source.isValid());
    setInterceptsMouseClicks(false, false);
    setTitle("CBCB");
}

juce::Image LogoView::imageFor(int pixelWidth, int pixelHeight)
{
    if (!source.isValid() || pixelWidth <= 0 || pixelHeight <= 0)
        return {};

    if (cached.isValid() && cached.getWidth() == pixelWidth && cached.getHeight() == pixelHeight)
        return cached;

    // A single large reduction aliases even at high quality, so halve first while the image is
    // more than twice the target, then make the final step. Done once per size, not per paint.
    auto image = source;
    while (image.getWidth() > pixelWidth * kHalvingLimit && image.getHeight() > pixelHeight * kHalvingLimit)
        image = image.rescaled(
            image.getWidth() / 2, image.getHeight() / 2, juce::Graphics::highResamplingQuality);

    cached = image.rescaled(pixelWidth, pixelHeight, juce::Graphics::highResamplingQuality);
    return cached;
}

void LogoView::paint(juce::Graphics& g)
{
    if (!source.isValid())
        return;

    // Fit, keeping the bitmap's own aspect ratio: the logo is never stretched.
    const auto area = getLocalBounds().toFloat();
    const auto aspect = static_cast<float>(source.getWidth()) / static_cast<float>(source.getHeight());
    auto target = area;
    if (area.getWidth() / area.getHeight() > aspect)
        target = area.withSizeKeepingCentre(area.getHeight() * aspect, area.getHeight());
    else
        target = area.withSizeKeepingCentre(area.getWidth(), area.getWidth() / aspect);

    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto image =
        imageFor(juce::roundToInt(target.getWidth() * scale), juce::roundToInt(target.getHeight() * scale));

    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(image, target);
}

} // namespace relic::gui
