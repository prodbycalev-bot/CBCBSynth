#pragma once

#include "RelicProcessor.h"
#include "binding/EffectSlotAccess.h"

namespace relic
{

/** The editor's view of which effect each FX slot holds, over the processor (ADR-018, ADR-027).
    Message thread only, as the processor's slot types are. */
class HostEffectSlotAccess final : public gui::EffectSlotAccess
{
public:
    explicit HostEffectSlotAccess(RelicProcessor& processorToUse)
        : processor(processorToUse)
    {
    }

    [[nodiscard]] std::string slotType(int slot) const override
    {
        return std::string{ processor.fxSlotType(slot) };
    }

    void setSlotType(int slot, std::string_view effectId) override
    {
        processor.setFxSlotType(slot, effectId);
    }

    [[nodiscard]] std::uint64_t version() const override { return processor.fxLayoutVersion(); }

private:
    RelicProcessor& processor;
};

} // namespace relic
