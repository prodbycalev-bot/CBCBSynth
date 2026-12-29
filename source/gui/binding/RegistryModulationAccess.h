#pragma once

#include "ModulationAccess.h"

#include "core/modulation/ModPlan.h"
#include "core/params/ParameterRegistry.h"

#include <memory>

namespace relic::gui
{

/** ModulationAccess straight onto a ParameterRegistry, with no processor behind it.

    For tools and tests only, like RegistryParameterAccess: it compiles the routing for slot
    status but publishes it nowhere. The plugin's own implementation hands it to the processor.
*/
class RegistryModulationAccess final : public ModulationAccess
{
public:
    explicit RegistryModulationAccess(const ParameterRegistry& registryToUse)
        : registry(registryToUse)
        , plan(compileModPlan(current, registry))
    {
        for (int i = 0; i < registry.size(); ++i)
        {
            const auto& spec = registry.spec(i);

            if (spec.isModDestination)
                destinationList.push_back({ std::string{ spec.id }, std::string{ spec.name } });
        }
    }

    [[nodiscard]] const ModRouting& routing() const override { return current; }

    void setRouting(const ModRouting& newRouting) override
    {
        current = newRouting;
        plan = compileModPlan(current, registry);
        ++version;
    }

    [[nodiscard]] std::uint64_t routingVersion() const noexcept override { return version; }

    [[nodiscard]] std::string slotProblem(int slot) const override
    {
        return plan->status[static_cast<std::size_t>(slot)] == ModSlotStatus::Active ||
                       plan->status[static_cast<std::size_t>(slot)] == ModSlotStatus::Empty
                   ? std::string{}
                   : describeSlotStatus(*plan, slot);
    }

    [[nodiscard]] bool
    wouldCreateCycle(const ModRouting& routing, int slot, std::string_view destinationId) const override
    {
        return relic::wouldCreateCycle(routing, slot, std::string{ destinationId }, registry);
    }

    [[nodiscard]] const std::vector<ModDestination>& destinations() const override { return destinationList; }

    /** Changes the routing as a state load would: not through the GUI. For tests. */
    void loadFromHost(const ModRouting& newRouting) { setRouting(newRouting); }

private:
    const ParameterRegistry& registry;
    ModRouting current;
    std::unique_ptr<ModPlan> plan;
    std::vector<ModDestination> destinationList;
    std::uint64_t version = 0;
};

} // namespace relic::gui
