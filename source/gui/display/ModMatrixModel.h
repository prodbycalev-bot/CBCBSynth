#pragma once

#include "binding/ModulationAccess.h"
#include "binding/ParameterAccess.h"

#include "core/modulation/ModRouting.h"
#include "core/modulation/ModSource.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace relic::gui
{

/** The mod matrix as the editor sees it: the routing, each slot's amount and bypass, and every
    edit the two matrix views and the knobs' "Modulate with" menu make (ADR-026).

    Both views draw this one object and redraw when it broadcasts a change (handoff: "This list and
    the node graph edit the same routing data"). Routing edits go to the plugin through
    ModulationAccess and onto this model's undo history; amounts and bypasses are host parameters
    and go through ParameterAccess, one gesture per edit, so hosts record them as automation.

    Without a ModulationAccess (the snapshot tool, some tests) the model is empty and read-only:
    isLive() is false, edits do nothing, and the views say so by being disabled.
*/
class ModMatrixModel final : public juce::ChangeBroadcaster
{
public:
    /** Either may be null. Both must outlive the model. */
    ModMatrixModel(ModulationAccess* modulation, ParameterAccess* parameters);

    [[nodiscard]] bool isLive() const noexcept { return access != nullptr; }

    // --- Reading -------------------------------------------------------------------------------

    [[nodiscard]] const ModRouting& routing() const noexcept { return current; }

    [[nodiscard]] const ModSlotRouting& slot(int slot) const noexcept
    {
        return current.slots[static_cast<std::size_t>(slot)];
    }

    /** The slots in use (a source or a destination set), in slot order: what the list shows. */
    [[nodiscard]] const std::vector<int>& rows() const noexcept { return usedSlots; }

    /** The slot's amount, -1..1 (the parameter's -100..100 %). */
    [[nodiscard]] float amount(int slot) const noexcept;
    [[nodiscard]] bool bypassed(int slot) const noexcept;

    /** Why a routed slot does nothing, or empty. */
    [[nodiscard]] std::string problem(int slot) const;

    [[nodiscard]] const std::vector<ModDestination>& destinations() const noexcept;

    /** A destination's display name, or its ID if this build does not know it. */
    [[nodiscard]] juce::String destinationName(std::string_view id) const;
    [[nodiscard]] static juce::String sourceName(ModSource source);

    /** True if routing @p slot to @p destinationId would make a meta-modulation loop. */
    [[nodiscard]] bool wouldLoop(int slot, std::string_view destinationId) const;

    /** Sum of the amounts of the active, unbypassed slots into @p destinationId, -1..1 each: what
        a knob's modulation ring shows. */
    [[nodiscard]] float depthInto(std::string_view destinationId) const noexcept;

    // --- Editing -------------------------------------------------------------------------------
    // Each is one undoable step. All do nothing when the model is not live.

    void setSource(int slot, ModSource source);
    void setVia(int slot, ModSource via);

    /** Refuses (returns false) a destination that would make a loop. */
    bool setDestination(int slot, std::string_view destinationId);
    void setCurve(int slot, ModCurve curve);
    void setSteps(int slot, int steps);
    void setPolarity(int slot, ModPolarity polarity);
    void setLag(int slot, float lagMs);
    void setBypassed(int slot, bool shouldBypass);

    /** Empties the slot and returns its amount and bypass to their defaults. */
    void clearSlot(int slot);
    void clearAll();

    /** Keeps every route and amount, and returns each slot's via, curve, polarity, lag and range
        to their defaults: the RESET button. */
    void resetShaping();

    /** A new row: the first empty slot gets @p source and no destination yet. Returns the slot,
        or -1 when all are in use. */
    int addRow(ModSource source = ModSource::Lfo1);

    /** A complete route in the first empty slot, at @p amount (-1..1): the knobs' "Modulate with"
        menu. Returns the slot, or -1 when all are in use or the route would loop. */
    int addRoute(ModSource source, std::string_view destinationId, float amount);

    /** Random amounts for the routed slots, each -1..1: the RANDOM button. */
    void randomiseAmounts(juce::Random& random);

    /** An amount drag: one host gesture from begin to end. Not on the undo history: the host
        records it as automation. */
    void beginAmount(int slot);
    void setAmount(int slot, float amount);
    void endAmount(int slot);

    // --- History and polling --------------------------------------------------------------------

    bool undo();
    bool redo();

    [[nodiscard]] bool canUndo() const { return history.canUndo(); }

    /** The editor's one undo history: matrix edits and FX slot type changes go on it together,
        so Cmd/Ctrl+Z steps back through both in the order they were made. */
    [[nodiscard]] juce::UndoManager& undoManager() noexcept { return history; }

    /** Picks up changes the GUI did not make (a state load, automation of an amount or bypass)
        and broadcasts if anything moved. Returns true if it did. Called by the editor's poll. */
    bool poll();

private:
    struct Snapshot
    {
        ModRouting routing;
        std::array<float, kNumModSlots> amounts{}; ///< normalised parameter values
        std::array<float, kNumModSlots> bypasses{};
    };

    class Step;

    [[nodiscard]] Snapshot snapshot() const;

    /** Applies @p next as one undoable step named @p name. */
    void commit(const Snapshot& next, const juce::String& name);
    void apply(const Snapshot& state);
    void refresh();
    static void writeParameter(ParameterHandle* handle, float normalised);

    [[nodiscard]] int firstEmptySlot() const noexcept;

    ModulationAccess* access;
    std::array<ParameterHandle*, kNumModSlots> amountHandles{};
    std::array<ParameterHandle*, kNumModSlots> bypassHandles{};

    ModRouting current;
    std::vector<int> usedSlots;
    std::uint64_t seenVersion = 0;
    std::array<float, kNumModSlots> seenAmounts{};
    std::array<bool, kNumModSlots> seenBypasses{};
    std::vector<ModDestination> noDestinations;

    juce::UndoManager history;
};

} // namespace relic::gui
