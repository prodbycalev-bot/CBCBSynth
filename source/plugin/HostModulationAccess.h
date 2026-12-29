#pragma once

#include "RelicProcessor.h"
#include "binding/ModulationAccess.h"

#include "core/modulation/ModPlan.h"

namespace relic
{

/** The editor's view of the mod matrix's routing (ADR-026), over the processor: the third half of
    the boundary in ADR-018, beside HostParameterAccess and the output tap. The GUI kit sees only
    gui::ModulationAccess. Message thread only, as the processor's routing is. */
class HostModulationAccess final : public gui::ModulationAccess
{
public:
    explicit HostModulationAccess(RelicProcessor& processorToUse)
        : processor(processorToUse)
    {
        const auto& registry = processor.parameters();

        for (int i = 0; i < registry.size(); ++i)
        {
            const auto& spec = registry.spec(i);

            if (spec.isModDestination)
                destinationList.push_back({ std::string{ spec.id }, std::string{ spec.name } });
        }
    }

    [[nodiscard]] const ModRouting& routing() const override { return processor.modRouting(); }

    void setRouting(const ModRouting& routing) override { processor.setModRouting(routing); }

    [[nodiscard]] std::uint64_t routingVersion() const noexcept override
    {
        return processor.modRoutingVersion();
    }

    [[nodiscard]] std::string slotProblem(int slot) const override
    {
        const auto& plan = processor.modPlanStatus();
        const auto status = plan.status[static_cast<std::size_t>(slot)];
        return status == ModSlotStatus::Active || status == ModSlotStatus::Empty
                   ? std::string{}
                   : describeSlotStatus(plan, slot);
    }

    [[nodiscard]] bool
    wouldCreateCycle(const ModRouting& routing, int slot, std::string_view destinationId) const override
    {
        return relic::wouldCreateCycle(routing, slot, std::string{ destinationId }, processor.parameters());
    }

    [[nodiscard]] const std::vector<gui::ModDestination>& destinations() const override
    {
        return destinationList;
    }

private:
    RelicProcessor& processor;
    std::vector<gui::ModDestination> destinationList;
};

} // namespace relic
