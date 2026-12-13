#include "EffectPanels.h"

#include "ControlCatalogue.h"
#include "theme/Paint.h"
#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace cat = catalogue;
namespace F = layout::fx;

namespace
{
constexpr int kLedX = 23;         ///< LED centre, from the panel's left edge
constexpr int kTitleX = 36;       ///< title text start, from the panel's left edge
constexpr int kRuleInset = 14;    ///< the title rule stops this far short of the right edge
constexpr int kRuleGap = 12;      ///< clear space between a title rule and the text or box it meets
constexpr int kSyncCaptionX = 14; ///< the delay's SYNC caption starts this far right of its LED

} // namespace

// -------------------------------------------------------------------------------------- ChainPanel

ChainPanel::ChainPanel(ControlSet& set, bool dim)
    : Panel(F::kChainPanel)
{
    const char* const keys[] = { "fx.chain.chorus", "fx.chain.delay", "fx.chain.reverb" };
    const char* const names[] = { "CH", "DLY", "REV" };

    for (std::size_t i = 0; i < std::size(keys); ++i)
    {
        auto& chip =
            action<PlateButton>(set, keys[i], F::kChips[i], juce::String(names[i]), TextStyle::Small);
        chip.setToggleState(true, juce::dontSendNotification);
        if (!dim)
            chip.setAlpha(1.0f);
        if (i == 0)
            firstChip = &chip;
    }
}

void ChainPanel::paintDecorations(juce::Graphics& g)
{
    label(g,
          "EFFECTS",
          F::kTitle,
          TextStyle::PanelTitle,
          t::c(t::colour::kText),
          juce::Justification::centredLeft);
    const auto chainText = following(*firstChip, t::c(t::colour::kText));
    label(g, "CHAIN", F::kChainLabel, TextStyle::Caption, chainText);

    // Arrows between the chips.
    g.setColour(chainText);
    for (std::size_t i = 0; i + 1 < std::size(F::kChips); ++i)
    {
        const auto from = static_cast<float>(F::kChips[i].x + F::kChips[i].w - box().x) + 3.0f;
        const auto to = static_cast<float>(F::kChips[i + 1].x - box().x) - 3.0f;
        const auto y =
            static_cast<float>(F::kChips[i].y - box().y) + 0.5f * static_cast<float>(F::kChips[i].h);
        g.drawArrow({ from, y, to, y }, 1.4f, 5.0f, 5.0f);
    }
}

// ------------------------------------------------------------------------------------- EffectPanel

namespace
{
layout::Box boxFor(EffectPanel::Kind kind) noexcept
{
    switch (kind)
    {
    case EffectPanel::Kind::Chorus: return F::kChorus;
    case EffectPanel::Kind::Delay: return F::kDelay;
    case EffectPanel::Kind::Reverb: return F::kReverb;
    }
    return F::kReverb;
}
} // namespace

EffectPanel::EffectPanel(ControlSet& set, Kind effectKind)
    : Panel(boxFor(effectKind))
    , kind(effectKind)
{
    const auto knobAt =
        [&](const ControlDef& def, int x, const juce::String& lo, const juce::String& hi) -> RotaryKnob&
    {
        auto& k = knob(set, def, { F::kKnobRadius, lo, hi }, { x, F::kKnobY }, F::kCaptionY);
        knobs.push_back(&k);
        return k;
    };

    const auto value = [](RotaryKnob* k) { return [k] { return k->binding().value(); }; };
    layout::Box typeBox;
    layout::Box screenArea;

    switch (kind)
    {
    case Kind::Chorus:
    {
        title = "CHORUS";
        typeBox = F::kChorusType;
        screenArea = F::kChorusScreen;
        led(set, cat::kChorusOn, { box().x + kLedX, F::kTitleY }, false);
        auto* type = &choice(set, cat::kChorusType, "BBD (Vintage)", typeBox);
        knobAt(cat::kChorus[0], F::kChorusKnobX[0], "0.05", "2");
        knobAt(cat::kChorus[1], F::kChorusKnobX[1], "0", "10");
        knobAt(cat::kChorus[2], F::kChorusKnobX[2], "0", "10");
        screen = &own(std::make_unique<EffectScreen>(
            EffectScreen::Kind::Chorus,
            EffectScreen::Source{
                [type] { return juce::StringArray{ "CHORUS", type->comboBox().getText().toUpperCase() }; },
                value(knobs[0]),
                value(knobs[1]) }));
        break;
    }
    case Kind::Delay:
    {
        title = "DELAY";
        typeBox = F::kDelayType;
        screenArea = F::kDelayScreen;
        led(set, cat::kDelayOn, { box().x + kLedX, F::kTitleY }, false);
        choice(set, cat::kDelayType, "Analog (BBD)", typeBox);
        knobAt(cat::kDelay[0], F::kDelayKnobX[0], "1/32", "1/1");
        knobAt(cat::kDelay[1], F::kDelayKnobX[1], "0", "10");
        knobAt(cat::kDelay[2], F::kDelayKnobX[2], "0", "10");
        knobAt(cat::kDelay[3], F::kDelayKnobX[3], "20", "1k");
        knobAt(cat::kDelay[4], F::kDelayKnobX[4], "1k", "20k");
        syncLed = &led(set, cat::kDelaySync, F::kDelaySync, false);

        auto* time = knobs[0];
        auto* feedback = knobs[1];
        screen = &own(std::make_unique<EffectScreen>(
            EffectScreen::Kind::Delay,
            EffectScreen::Source{ [time, feedback]
                                  {
                                      // Both channels share the one Time
                                      // control in this design.
                                      const auto t = time->binding().text();
                                      return juce::StringArray{
                                          "DELAY", "L:  " + t, "R:  " + t, "FB: " + feedback->binding().text()
                                      };
                                  },
                                  {},
                                  {} }));
        break;
    }
    case Kind::Reverb:
    {
        title = "REVERB";
        typeBox = F::kReverbType;
        screenArea = F::kReverbScreen;
        led(set, cat::kReverbOn, { box().x + kLedX, F::kTitleY }, false);
        choice(set, cat::kReverbType, "Plate (Vintage)", typeBox);
        knobAt(cat::kReverb[0], F::kReverbKnobX[0], "0", "10");
        knobAt(cat::kReverb[1], F::kReverbKnobX[1], "0.5s", "30s");
        knobAt(cat::kReverb[2], F::kReverbKnobX[2], "0", "10");
        knobAt(cat::kReverb[3], F::kReverbKnobX[3], "0", "10");

        auto* decay = knobs[1];
        screen = &own(std::make_unique<EffectScreen>(
            EffectScreen::Kind::Reverb,
            EffectScreen::Source{
                [decay] { return juce::StringArray{ "PLATE", "DECAY: " + decay->binding().text() }; },
                value(knobs[1]),
                value(knobs[2]) }));
        break;
    }
    }

    titleRuleFrom = typeBox.x + typeBox.w - box().x + 8;
    typeLeft = typeBox.x - box().x;
    screen->setBounds(screenArea.in(box()));
    addAndMakeVisible(*screen);
}

void EffectPanel::paintDecorations(juce::Graphics& g)
{
    label(g,
          title,
          { box().x + kTitleX, F::kTitleY },
          TextStyle::PanelTitle,
          t::c(t::colour::kText),
          juce::Justification::centredLeft);

    // Rules either side of the type dropdown, as in the reference: from the title to the box, and
    // from the box to the panel's edge.
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::PanelTitle);
    const auto titleEnd =
        static_cast<float>(kTitleX) +
        juce::GlyphArrangement::getStringWidth(juce::Font{ font }, title) * (1.0f + font.getKerningFactor());
    const auto ruleY = F::kTitleY - box().y;

    g.setColour(t::c(t::colour::kPlateBorder).brighter(0.25f));
    g.drawHorizontalLine(
        ruleY, titleEnd + static_cast<float>(kRuleGap), static_cast<float>(typeLeft - kRuleGap));
    g.drawHorizontalLine(
        ruleY, static_cast<float>(titleRuleFrom), static_cast<float>(getWidth() - kRuleInset));

    if (syncLed != nullptr)
        label(g,
              "SYNC",
              { F::kDelaySync.x + kSyncCaptionX, F::kDelaySync.y },
              TextStyle::Caption,
              following(*syncLed, t::c(t::colour::kText)),
              juce::Justification::centredLeft);
}

} // namespace relic::gui
