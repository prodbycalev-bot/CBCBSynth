#pragma once

#include "Panel.h"
#include "binding/EffectSlotAccess.h"
#include "display/EffectScreens.h"

#include <string>
#include <string_view>
#include <vector>

namespace relic::gui
{

/** EFFECTS: the chain order indicator CH -> DLY -> REV. */
class ChainPanel final : public Panel
{
public:
    ChainPanel(ControlSet& set, bool dim);

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    const juce::Component* firstChip = nullptr; ///< the CHAIN caption and arrows follow the chips
};

/** One effect: on/off LED and title, type dropdown, knobs and a small screen. */
class EffectPanel final : public Panel
{
public:
    enum class Kind
    {
        Chorus,
        Delay,
        Reverb
    };

    EffectPanel(ControlSet& set, Kind kind);

    /** Connects the type menu to the plugin's slots (@p slotAccess), its changes to @p undo. Either may be
       null: without slots the menu is disabled and the knobs present the slot's default effect. */
    void attach(EffectSlotAccess* slotAccess, juce::UndoManager* undo);

    /** The FX slot (zero-based) this panel shows. */
    [[nodiscard]] int slot() const noexcept { return slotIndex; }

    /** Follows the slot: its effect (the menu, the knobs' presentation, the screen's name) and,
        on the delay, SYNC. Then redraws the screen, faded as far as the controls are: a screen
        describing an effect that has no parameters behind it must not look live. */
    void refresh();

    /** The effects the type menu offers, in menu order: its category's, plus the slot's own effect
        when that is of another category (a preset can put any effect in any slot). */
    [[nodiscard]] const std::vector<std::string_view>& menuEffects() const noexcept { return menuIds; }

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    void followSlot();
    void fillMenu();
    void chooseFromMenu();
    void followSync();

    Kind kind;
    int slotIndex = 0;
    std::string_view category; ///< the effects the type menu offers; empty for the chorus panel
    EffectSlotAccess* slots = nullptr;
    juce::UndoManager* history = nullptr;
    juce::ComboBox* typeMenu = nullptr;
    std::vector<std::string_view> menuIds;
    std::string shownType; ///< the effect the controls present
    juce::String shownName;
    std::uint64_t shownVersion = 0;
    bool followed = false;
    std::vector<BindableControl*> slotControls; ///< every control on one of the slot's pNN
    RotaryKnob* timeKnob = nullptr;
    LedToggle* syncToggle = nullptr;
    juce::String title;
    int titleRuleFrom = 0;
    int typeLeft = 0;
    const juce::Component* syncLed = nullptr;
    std::vector<RotaryKnob*> knobs;
    EffectScreen* screen = nullptr;
};

} // namespace relic::gui
