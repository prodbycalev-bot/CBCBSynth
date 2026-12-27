#pragma once

#include "ModRouting.h"

#include "core/params/ParameterRegistry.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace relic
{

/** Why a slot is not in a plan. */
enum class ModSlotStatus : std::uint8_t
{
    Active,
    Empty,              ///< no source or no destination: nothing to do
    UnknownDestination, ///< the id is not a parameter of this build
    NotADestination,    ///< the parameter cannot be modulated
    Cycle               ///< meta-modulation that would feed back on itself
};

/** One routed slot, resolved against a registry. Plain data for the audio thread. */
struct CompiledModSlot
{
    int slot = 0;
    ModSource source = ModSource::None;
    ModSource via = ModSource::None;
    int destination = -1; ///< registry index
    int metaSlot = -1;    ///< the slot whose amount this one modulates, or -1
    ModCurve curve = ModCurve::Linear;
    int steps = 8;
    float polarityScale = 1.0f; ///< source mapping: value * scale + offset
    float polarityOffset = 0.0f;
    float lagMs = 0.0f;
    float clampMin = -1.0f;
    float clampMax = 1.0f;
    bool perVoice = false;
    bool globalDestination = false; ///< the destination is a ModScope::Global parameter
    bool sourceIsGlobal = true;     ///< read from the matrix's global values, not the voice's
    bool viaIsGlobal = true;
};

/** A compiled routing: the routed slots in evaluation order (docs/ARCHITECTURE.md §5.2).

    Built on the message thread by compileModPlan(), published to the audio thread by pointer and
    never changed afterwards. Meta-modulation is ordered so a slot that modulates another slot's
    amount is evaluated first. */
struct ModPlan
{
    std::vector<CompiledModSlot> order;

    /** Each registry index any slot writes, once: what the evaluator clears per tick. */
    std::vector<int> destinations;

    std::array<ModSlotStatus, kNumModSlots> status{};

    /** For a Cycle, the slot it would loop with (zero-based); -1 otherwise. */
    std::array<int, kNumModSlots> cycleWith{};

    [[nodiscard]] bool empty() const noexcept { return order.empty(); }
};

/** Resolves @p routing against @p registry. Allocates: message thread only.

    A slot whose meta-modulation would close a loop is left out and reported as Cycle, with the
    slot it loops through, rather than evaluated in some arbitrary order. */
[[nodiscard]] std::unique_ptr<ModPlan> compileModPlan(const ModRouting& routing,
                                                      const ParameterRegistry& registry);

/** Why @p routing's slot @p slot is or is not active, for the GUI. */
[[nodiscard]] std::string describeSlotStatus(const ModPlan& plan, int slot);

/** True if routing @p slot to @p destinationId would create a meta-modulation loop. The GUI
    refuses such a routing when it is made (docs/ARCHITECTURE.md §5.2). */
[[nodiscard]] bool wouldCreateCycle(const ModRouting& routing,
                                    int slot,
                                    const std::string& destinationId,
                                    const ParameterRegistry& registry);

} // namespace relic
