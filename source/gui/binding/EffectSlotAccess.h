#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace relic::gui
{

/** Which effect each FX slot holds, as the GUI is allowed to see it (ADR-018, ADR-027).

    The fifth interface between the editor and the plugin, beside ParameterAccess, AudioTap,
    ModulationAccess and PresetAccess. A slot's effect is state, not a host parameter (ADR-007):
    the plugin builds the new effect off the audio thread and publishes it, so the GUI asks for the
    change by id. The slot's parameters stay where they are, and a slot's Nth parameter is always
    its effect's Nth, so the editor only re-presents its knobs. Message thread only.
*/
class EffectSlotAccess
{
public:
    virtual ~EffectSlotAccess() = default;

    /** The id of the effect in @p slot (zero-based), or empty for an empty slot. */
    [[nodiscard]] virtual std::string slotType(int slot) const = 0;

    /** Puts @p effectId (a registered id, or empty to clear) in @p slot. */
    virtual void setSlotType(int slot, std::string_view effectId) = 0;

    /** Changes whenever any slot's effect changes, by the GUI or by a state load. */
    [[nodiscard]] virtual std::uint64_t version() const = 0;
};

} // namespace relic::gui
