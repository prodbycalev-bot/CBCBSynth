#include "EffectPanels.h"

#include "ControlCatalogue.h"
#include "theme/Paint.h"
#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

#include "core/fx/EffectFactory.h"

#include <algorithm>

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

/** The note value SYNC switches on to the first time: a quarter note, the usual starting point. */
constexpr std::string_view kDefaultSyncNote = "1/4";

/** One change of a slot's effect, on the editor's undo history. */
class SlotTypeAction final : public juce::UndoableAction
{
public:
    SlotTypeAction(EffectSlotAccess& slotAccess, int slotIndex, std::string before, std::string after)
        : slots(slotAccess)
        , slot(slotIndex)
        , previous(std::move(before))
        , next(std::move(after))
    {
    }

    bool perform() override
    {
        slots.setSlotType(slot, next);
        return true;
    }

    bool undo() override
    {
        slots.setSlotType(slot, previous);
        return true;
    }

private:
    EffectSlotAccess& slots;
    int slot;
    std::string previous;
    std::string next;
};

const EffectDescriptor* describe(std::string_view effectId) noexcept
{
    registerAllEffects();
    return effectId.empty() ? nullptr : EffectFactory::find(effectId);
}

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
        slotIndex = 0;
        typeBox = F::kChorusType;
        screenArea = F::kChorusScreen;
        led(set, cat::kChorusOn, { box().x + kLedX, F::kTitleY }, false);
        auto* type = &choice(set, cat::kChorusType, "BBD (Vintage)", typeBox);
        slotControls.push_back(type);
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
        slotIndex = 1;
        category = "Delay";
        typeBox = F::kDelayType;
        screenArea = F::kDelayScreen;
        led(set, cat::kDelayOn, { box().x + kLedX, F::kTitleY }, false);
        knobAt(cat::kDelay[0], F::kDelayKnobX[0], "1/32", "1/1");
        knobAt(cat::kDelay[1], F::kDelayKnobX[1], "0", "10");
        knobAt(cat::kDelay[2], F::kDelayKnobX[2], "0", "10");
        knobAt(cat::kDelay[3], F::kDelayKnobX[3], "20", "1k");
        knobAt(cat::kDelay[4], F::kDelayKnobX[4], "1k", "20k");
        syncToggle = &led(set, cat::kDelaySync, F::kDelaySync, false);
        syncLed = syncToggle;
        timeKnob = knobs[0];
        slotControls.push_back(syncToggle);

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
        slotIndex = 2;
        category = "Reverb";
        typeBox = F::kReverbType;
        screenArea = F::kReverbScreen;
        led(set, cat::kReverbOn, { box().x + kLedX, F::kTitleY }, false);
        knobAt(cat::kReverb[0], F::kReverbKnobX[0], "0", "10");
        knobAt(cat::kReverb[1], F::kReverbKnobX[1], "0.5s", "30s");
        knobAt(cat::kReverb[2], F::kReverbKnobX[2], "0", "10");
        knobAt(cat::kReverb[3], F::kReverbKnobX[3], "0", "10");

        auto* decay = knobs[1];
        screen = &own(std::make_unique<EffectScreen>(
            EffectScreen::Kind::Reverb,
            EffectScreen::Source{ [this, decay] {
                                     return juce::StringArray{ shownName.toUpperCase(),
                                                               "DECAY: " + decay->binding().text() };
                                 },
                                  value(knobs[1]),
                                  value(knobs[2]) }));
        break;
    }
    }

    for (auto* k : knobs)
        slotControls.push_back(k);

    // The type menu: which effect the slot holds. Not a parameter (ADR-007), so not a bound
    // control: it is enabled once attach() gives it the plugin's slots.
    if (!category.empty())
    {
        auto& menu = own(std::make_unique<juce::ComboBox>());
        const auto key =
            kind == Kind::Delay ? juce::String{ "fx.delay.type" } : juce::String{ "fx.reverb.type" };
        menu.setComponentID(key);
        menu.setTitle(kind == Kind::Delay ? "Delay type" : "Reverb type");
        menu.getProperties().set("relicTextStyle", static_cast<int>(TextStyle::Control));
        menu.setBounds(typeBox.in(box()));
        menu.onChange = [this] { chooseFromMenu(); };
        addAndMakeVisible(menu);
        set.stateMenus.emplace_back(key, &menu);
        typeMenu = &menu;
    }

    titleRuleFrom = typeBox.x + typeBox.w - box().x + 8;
    typeLeft = typeBox.x - box().x;
    screen->setBounds(screenArea.in(box()));
    addAndMakeVisible(*screen);
    attach(nullptr, nullptr);
}

void EffectPanel::attach(EffectSlotAccess* slotAccess, juce::UndoManager* undo)
{
    slots = slotAccess;
    history = undo;
    followed = false;

    if (typeMenu != nullptr)
    {
        typeMenu->setEnabled(slots != nullptr);
        typeMenu->setAlpha(slots != nullptr ? 1.0f : t::alpha::kUnbound);
    }

    refresh();
}

void EffectPanel::refresh()
{
    followSlot();
    followSync();
    screen->setAlpha(knobs.front()->getAlpha());
    screen->refresh();
}

void EffectPanel::followSlot()
{
    std::string type;

    if (slots != nullptr)
    {
        const auto version = slots->version();

        if (followed && version == shownVersion)
            return;

        shownVersion = version;
        type = slots->slotType(slotIndex);
    }
    else
    {
        if (followed)
            return;

        // Without the plugin's slots the panel shows its slot's default effect, the one the
        // catalogue's names describe.
        type = std::string{ knobs.front()->binding().definition().effectId };
    }

    followed = true;

    if (type != shownType || slots != nullptr)
        for (auto* control : slotControls)
            if (ParamBinding::slotParamIndex(control->binding().definition().paramId) >= 0)
                control->presentEffect(type);

    shownType = type;
    const auto* effect = describe(type);
    shownName =
        effect != nullptr ? juce::String{ std::string{ effect->displayName } } : juce::String{ "Empty" };

    if (syncToggle != nullptr)
    {
        const auto notes = syncToggle->binding().choiceNames();
        const auto quarter = notes.indexOf(juce::String{ std::string{ kDefaultSyncNote } });
        syncToggle->setOnStep(quarter > 0 ? quarter : std::max(1, notes.size() / 2));
    }

    fillMenu();
}

void EffectPanel::fillMenu()
{
    if (typeMenu == nullptr)
        return;

    registerAllEffects();
    menuIds.clear();

    for (const auto& entry : EffectFactory::entries())
        if (const auto& d = entry.describe(); d.category == category)
            menuIds.push_back(d.id);

    const auto* current = describe(shownType);

    if (current != nullptr && std::find(menuIds.begin(), menuIds.end(), current->id) == menuIds.end())
        menuIds.push_back(current->id);

    typeMenu->clear(juce::dontSendNotification);

    for (std::size_t i = 0; i < menuIds.size(); ++i)
        typeMenu->addItem(juce::String{ std::string{ describe(menuIds[i])->displayName } },
                          static_cast<int>(i) + 1);

    const auto at =
        std::find(menuIds.begin(), menuIds.end(), current != nullptr ? current->id : std::string_view{});

    if (at != menuIds.end())
        typeMenu->setSelectedItemIndex(static_cast<int>(at - menuIds.begin()), juce::dontSendNotification);
    else
        typeMenu->setText("Empty", juce::dontSendNotification);
}

void EffectPanel::chooseFromMenu()
{
    const auto index = typeMenu->getSelectedItemIndex();

    if (slots == nullptr || index < 0 || static_cast<std::size_t>(index) >= menuIds.size())
        return;

    const auto chosen = std::string{ menuIds[static_cast<std::size_t>(index)] };

    if (chosen == shownType)
        return;

    if (history != nullptr)
    {
        history->beginNewTransaction(title.toLowerCase() + " effect");
        history->perform(new SlotTypeAction(*slots, slotIndex, shownType, chosen));
    }
    else
    {
        slots->setSlotType(slotIndex, chosen);
    }

    refresh();
}

void EffectPanel::followSync()
{
    if (syncToggle == nullptr || timeKnob == nullptr || !timeKnob->binding().isBound())
        return;

    // TIME shows the free time, or the note value while the slot's effect is synced. Never mid-drag:
    // moving a knob's binding would strand the host's gesture.
    const auto synced = syncToggle->binding().definition().effectParam == "Sync" && syncToggle->isOn();
    const auto wanted = synced ? cat::kDelaySyncParam : cat::kDelayTimeParam;

    if (timeKnob->binding().definition().paramId != wanted && !timeKnob->binding().inGesture())
        timeKnob->retarget(wanted);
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
