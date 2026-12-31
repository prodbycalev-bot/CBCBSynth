#include "HeaderBar.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace H = layout::header;

namespace
{
/** The preset field's left segment holds the previous arrow; the rest is the name. */
constexpr int kPresetArrowWidth = 24;
} // namespace

HeaderBar::HeaderBar(ControlSet& set,
                     bool dim,
                     const juce::String& engineName,
                     const PresetActions& actions,
                     std::function<void()> toggleEnginePage,
                     std::function<void()> chooseModel)
    : Panel(H::kBar, {}, 0, false)
{
    logo.setBounds(H::kLogo.in(box()));
    addAndMakeVisible(logo);

    // MODEL: the selected engine, and the menu that switches engines (ADR-034). Switching is
    // structural state, not a parameter (ADR-033). With nothing to choose from it names the
    // engine, or says there is none, and is disabled.
    const auto modelText = engineName.isEmpty() ? juce::String{ "No engine loaded" } : engineName;
    const auto modelAvailable = static_cast<bool>(chooseModel);
    auto& modelMenu = liveAction<PlateButton>(set,
                                              "header.model",
                                              H::kModel,
                                              modelAvailable,
                                              std::move(chooseModel),
                                              modelText,
                                              TextStyle::HeaderValue,
                                              PlateButton::Look::Menu);
    modelMenu.setTitle("Engine");
    model = &modelMenu;

    // ENGINE: the engine page, for the engine's controls the shared panels have no place for.
    const auto pageAvailable = static_cast<bool>(toggleEnginePage) && engineName.isNotEmpty();
    auto& page = liveAction<PlateButton>(set,
                                         "header.engine.page",
                                         H::kEnginePage,
                                         pageAvailable,
                                         std::move(toggleEnginePage),
                                         juce::String("ENGINE"),
                                         TextStyle::Small);
    page.setTitle("Engine page");
    enginePage = &page;
    showEngine(engineName);

    // PRESET: previous arrow, the name (which opens the browser) and the next arrow. The
    // reference shows only the previous arrow; the brief asks for both, so next takes the
    // field's right end (docs/GUI_PARAMETER_REVIEW.md).
    presetsLive = static_cast<bool>(actions.browse);
    const auto live = [&](const std::function<void()>& f) { return presetsLive && static_cast<bool>(f); };

    const layout::Box previousBox{ H::kPreset.x, H::kPreset.y, kPresetArrowWidth, H::kPreset.h };
    const layout::Box nextBox{
        H::kPreset.x + H::kPreset.w - kPresetArrowWidth, H::kPreset.y, kPresetArrowWidth, H::kPreset.h
    };
    const layout::Box nameBox{
        H::kPreset.x + kPresetArrowWidth, H::kPreset.y, H::kPreset.w - 2 * kPresetArrowWidth, H::kPreset.h
    };

    auto& previous = liveAction<IconButton>(set,
                                            "header.preset.previous",
                                            previousBox,
                                            live(actions.previous),
                                            actions.previous,
                                            juce::String("Previous preset"),
                                            Icon::ChevronLeft);
    auto& next = liveAction<IconButton>(set,
                                        "header.preset.next",
                                        nextBox,
                                        live(actions.next),
                                        actions.next,
                                        juce::String("Next preset"),
                                        Icon::ChevronRight);
    auto& name = liveAction<PlateButton>(set,
                                         "header.preset.browser",
                                         nameBox,
                                         live(actions.browse),
                                         actions.browse,
                                         juce::String("Init"),
                                         TextStyle::HeaderValue,
                                         PlateButton::Look::Menu);
    browser = &name;
    browser->setTitle("Preset browser");

    auto& fav = liveAction<IconButton>(set,
                                       "header.preset.favourite",
                                       H::kFavourite,
                                       live(actions.favourite),
                                       actions.favourite,
                                       juce::String("Favourite"),
                                       Icon::Star);
    favourite = &fav;
    auto& save = liveAction<IconButton>(set,
                                        "header.preset.save",
                                        H::kSave,
                                        live(actions.save),
                                        actions.save,
                                        juce::String("Save preset"),
                                        Icon::Save);
    auto& copy = liveAction<IconButton>(set,
                                        "header.preset.copy",
                                        H::kCopy,
                                        live(actions.copy),
                                        actions.copy,
                                        juce::String("Save a copy"),
                                        Icon::Copy);
    auto& del = liveAction<IconButton>(set,
                                       "header.preset.delete",
                                       H::kRemove,
                                       live(actions.remove),
                                       actions.remove,
                                       juce::String("Delete preset"),
                                       Icon::Trash);
    remove = &del;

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
        for (juce::Component* c : std::initializer_list<juce::Component*>{ &previous,
                                                                           &next,
                                                                           &name,
                                                                           &fav,
                                                                           &save,
                                                                           &copy,
                                                                           &del,
                                                                           &a,
                                                                           &b,
                                                                           &swap,
                                                                           &power,
                                                                           &page,
                                                                           &modelMenu })
            c->setAlpha(1.0f);
}

void HeaderBar::showEngine(const juce::String& name)
{
    const auto shown = name.isEmpty() ? juce::String{ "No engine loaded" } : name;
    model->setButtonText(shown);
    model->setTooltip(model->isEnabled() ? "Engine: " + shown + ". Click to choose another."
                                         : "Engine: " + shown);
    model->setDescription(model->isEnabled() ? "Selected engine: " + shown : "Engine: " + shown);
    enginePage->setTooltip("Open " + (name.isEmpty() ? juce::String{ "the engine" } : name) +
                           "'s engine page");
}

void HeaderBar::showEnginePage(bool open)
{
    enginePage->setToggleState(open, juce::dontSendNotification);
}

void HeaderBar::showPreset(const juce::String& name, bool isFavourite, bool inLibrary, bool userPreset)
{
    browser->setButtonText(name);
    browser->setTooltip("Preset: " + name + ". Click to browse.");
    favourite->setToggleState(isFavourite, juce::dontSendNotification);

    if (presetsLive)
    {
        favourite->setEnabled(inLibrary);
        remove->setEnabled(userPreset);
    }
}

juce::String HeaderBar::presetText() const
{
    return browser->getButtonText();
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
