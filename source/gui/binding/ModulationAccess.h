#pragma once

#include "core/modulation/ModRouting.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace relic::gui
{

/** A parameter the matrix can modulate, as the destination picker lists it. */
struct ModDestination
{
    std::string id;   ///< the parameter's stable ID
    std::string name; ///< its display name
};

/** The mod matrix's routing, as the GUI is allowed to see it (ADR-026, ADR-018).

    The third and last interface between the editor and the plugin, beside ParameterAccess and
    AudioTap. Routing is not a host parameter (ADR-026): it is state that the plugin compiles and
    publishes to the audio thread, so the GUI reads and replaces it whole through this. A slot's
    amount and bypass are host parameters and go through ParameterAccess like any knob.

    Message thread only.
*/
class ModulationAccess
{
public:
    virtual ~ModulationAccess() = default;

    [[nodiscard]] virtual const ModRouting& routing() const = 0;

    /** Replaces the routing. The plugin compiles and publishes it before returning. */
    virtual void setRouting(const ModRouting& routing) = 0;

    /** Changes whenever the routing is replaced, by the GUI or by a state load, so the editor
        can poll for changes it did not make. */
    [[nodiscard]] virtual std::uint64_t routingVersion() const noexcept = 0;

    /** Why a routed slot does nothing (unknown destination, loop), or empty when it works or
        is empty. */
    [[nodiscard]] virtual std::string slotProblem(int slot) const = 0;

    /** True if routing @p slot to @p destinationId would create a meta-modulation loop. */
    [[nodiscard]] virtual bool
    wouldCreateCycle(const ModRouting& routing, int slot, std::string_view destinationId) const = 0;

    /** Every parameter the active engine and the matrix accept as a destination, in registry
        order. */
    [[nodiscard]] virtual const std::vector<ModDestination>& destinations() const = 0;
};

} // namespace relic::gui
