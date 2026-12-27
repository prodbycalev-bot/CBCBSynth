#include "HeaderBar.h"

#include "ControlCatalogue.h"
#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace cat = catalogue;
namespace H = layout::header;

namespace
{
/** The preset field's left segment holds the previous arrow; the rest is the name. */
constexpr int kPresetArrowWidth = 24;
} // namespace

HeaderBar::HeaderBar(ControlSet& set, bool dim, const juce::String& engineName)
    : Panel(H::kBar, {}, 0, false)
{
    logo.setBounds(H::kLogo.in(box()));
    addAndMakeVisible(logo);

    // MODEL: the active engine. With one engine there is nothing to choose between, so it names
    // the engine and stays unbound; with none it says so rather than naming one that does not
    // exist. TODO(phase-8): an engine selector once a second engine exists (RELIC-028).
    const auto modelText = engineName.isEmpty() ? juce::String{ "No engine loaded" } : engineName;
    auto& model = choice(set, cat::kModel, modelText, H::kModel, TextStyle::HeaderValue);
    model.setDescription(engineName.isEmpty()
                             ? juce::String{ "Engine selector. No engines are registered yet." }
                             : "Active engine: " + engineName +
                                   ". It is the only engine so far, so there is nothing to choose.");

    // PRESET: previous arrow, the name, and the browser dropdown.
    auto& previous =
        action<IconButton>(set,
                           "header.preset.previous",
                           layout::Box{ H::kPreset.x, H::kPreset.y, kPresetArrowWidth, H::kPreset.h },
                           juce::String("Previous preset"),
                           Icon::ChevronLeft);
    auto& browser = action<PlateButton>(
        set,
        "header.preset.browser",
        layout::Box{
            H::kPreset.x + kPresetArrowWidth, H::kPreset.y, H::kPreset.w - kPresetArrowWidth, H::kPreset.h },
        juce::String("Default state"),
        TextStyle::HeaderValue,
        PlateButton::Look::Menu);

    auto& fav = action<IconButton>(
        set, "header.preset.favourite", H::kFavourite, juce::String("Favourite"), Icon::Star);
    auto& save =
        action<IconButton>(set, "header.preset.save", H::kSave, juce::String("Save preset"), Icon::Save);
    auto& copy =
        action<IconButton>(set, "header.preset.copy", H::kCopy, juce::String("Copy preset"), Icon::Copy);
    auto& remove = action<IconButton>(
        set, "header.preset.delete", H::kRemove, juce::String("Delete preset"), Icon::Trash);

    auto& a =
        action<PlateButton>(set, "header.compare.a", H::kCompareA, juce::String("A"), TextStyle::HeaderValue);
    a.setToggleState(true, juce::dontSendNotification);
    auto& b =
        action<PlateButton>(set, "header.compare.b", H::kCompareB, juce::String("B"), TextStyle::HeaderValue);
    auto& swap =
        action<IconButton>(set, "header.compare.swap", H::kSwap, juce::String("Swap A and B"), Icon::Swap);
    auto& power =
        action<IconButton>(set, "header.power", H::kPower, juce::String("Bypass"), Icon::Power, true);

    if (!dim)
        for (juce::Component* c : std::initializer_list<juce::Component*>{
                 &previous, &browser, &fav, &save, &copy, &remove, &a, &b, &swap, &power })
            c->setAlpha(1.0f);
}

void HeaderBar::paintDecorations(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill({ t::c(t::colour::kBgHeader).brighter(0.06f),
                        bounds.getTopLeft(),
                        t::c(t::colour::kBgHeader),
                        bounds.getBottomLeft(),
                        false });
    g.fillRect(bounds);
    g.setColour(t::c(t::colour::kPlateBorder));
    g.drawHorizontalLine(getHeight() - 1, 0.0f, bounds.getWidth());

    // Logo plate with its four screws and the caption.
    const auto plateArea = H::kLogoPlate.in(box()).toFloat();
    paint::panel(g, *this, plateArea);
    g.setColour(t::c(t::colour::kText).withAlpha(0.85f));
    paint::trackedText(g,
                       "VINTAGE SYNTHESIZER SUITE",
                       H::kLogoCaption.in(box()).toFloat(),
                       RelicLookAndFeel::fontFor(*this, TextStyle::LogoCaption),
                       t::type::kLogoCaptionTracking,
                       juce::Justification::centred);

    label(g,
          "MODEL",
          { H::kModelLabel.x, H::kModelLabel.y + H::kModelLabel.h / 2 },
          TextStyle::HeaderLabel,
          t::c(t::colour::kText),
          juce::Justification::centredLeft);
    label(g,
          "PRESET",
          { H::kPresetLabel.x, H::kPresetLabel.y + H::kPresetLabel.h / 2 },
          TextStyle::HeaderLabel,
          t::c(t::colour::kText),
          juce::Justification::centredLeft);

    g.setColour(t::c(t::colour::kPlateBorder).brighter(0.2f));
    for (const auto x : H::kDividers)
        g.drawVerticalLine(x, static_cast<float>(H::kDividerTop), static_cast<float>(H::kDividerBottom));

    // Well behind the preset field, so the arrow and name read as one control.
    paint::controlPlate(g, H::kPreset.in(box()).toFloat(), false);
}

} // namespace relic::gui
