#include "ModPlan.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

/** The source mapping for a polarity: value * scale + offset. */
void polarityMapping(ModSource source, ModPolarity polarity, float& scale, float& offset) noexcept
{
    scale = 1.0f;
    offset = 0.0f;

    if (source == ModSource::None)
        return;

    const auto bipolar = modSourceInfo(source).bipolar;

    if (polarity == ModPolarity::Unipolar && bipolar)
    {
        scale = 0.5f;
        offset = 0.5f;
    }
    else if (polarity == ModPolarity::Bipolar && !bipolar)
    {
        scale = 2.0f;
        offset = -1.0f;
    }
}

/** Resolves one slot's destination: its registry index, and the slot whose amount it is. */
ModSlotStatus
resolveDestination(const ModSlotRouting& s, const ParameterRegistry& registry, int& index, int& metaSlot)
{
    index = -1;
    metaSlot = -1;

    if (!s.isRouted())
        return ModSlotStatus::Empty;

    index = registry.indexOf(s.destination);

    if (index < 0)
        return ModSlotStatus::UnknownDestination;

    if (!registry.spec(index).isModDestination)
        return ModSlotStatus::NotADestination;

    metaSlot = modSlotForAmountId(s.destination);
    return ModSlotStatus::Active;
}

} // namespace

std::unique_ptr<ModPlan> compileModPlan(const ModRouting& routing, const ParameterRegistry& registry)
{
    auto plan = std::make_unique<ModPlan>();
    plan->cycleWith.fill(-1);

    std::array<int, kNumModSlots> destination{};
    std::array<int, kNumModSlots> metaSlot{};

    for (int s = 0; s < kNumModSlots; ++s)
    {
        const auto i = static_cast<std::size_t>(s);
        plan->status[i] = resolveDestination(routing.slots[i], registry, destination[i], metaSlot[i]);
    }

    const auto isActive = [&plan](int s)
    { return plan->status[static_cast<std::size_t>(s)] == ModSlotStatus::Active; };

    // Loops. A slot modulates at most one other slot's amount, so the meta-modulation graph has
    // out-degree one and a slot is on a loop exactly when following its targets comes back to it.
    // A slot that only feeds into a loop, or is fed by one, is not itself on it and stays active.
    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (!isActive(s))
            continue;

        int at = metaSlot[static_cast<std::size_t>(s)];

        for (int step = 0; step < kNumModSlots && at >= 0; ++step)
        {
            if (at == s)
            {
                plan->cycleWith[static_cast<std::size_t>(s)] = metaSlot[static_cast<std::size_t>(s)];
                break;
            }

            at = metaSlot[static_cast<std::size_t>(at)];
        }
    }

    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (plan->cycleWith[static_cast<std::size_t>(s)] >= 0)
            plan->status[static_cast<std::size_t>(s)] = ModSlotStatus::Cycle;
    }

    // Kahn's algorithm over what is left: slot A -> slot B when A modulates B's amount, so A is
    // evaluated first (docs/ARCHITECTURE.md §5.2). With the loops removed every slot sorts.
    std::array<int, kNumModSlots> inDegree{};

    for (int s = 0; s < kNumModSlots; ++s)
    {
        const auto target = metaSlot[static_cast<std::size_t>(s)];

        if (isActive(s) && target >= 0 && isActive(target))
            ++inDegree[static_cast<std::size_t>(target)];
    }

    std::vector<int> ready;
    std::vector<int> sorted;
    ready.reserve(kNumModSlots);
    sorted.reserve(kNumModSlots);

    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (isActive(s) && inDegree[static_cast<std::size_t>(s)] == 0)
            ready.push_back(s);
    }

    while (!ready.empty())
    {
        // Lowest slot first, so the same routing always compiles to the same plan.
        const auto it = std::min_element(ready.begin(), ready.end());
        const auto s = *it;
        ready.erase(it);
        sorted.push_back(s);

        const auto target = metaSlot[static_cast<std::size_t>(s)];

        if (target >= 0 && isActive(target) && --inDegree[static_cast<std::size_t>(target)] == 0)
            ready.push_back(target);
    }

    // Scope: per voice if the source or via is, or if a per-voice slot modulates this one's
    // amount. Sorted order visits every modulator before what it modulates.
    std::array<bool, kNumModSlots> perVoice{};

    for (const auto s : sorted)
    {
        const auto i = static_cast<std::size_t>(s);
        const auto& r = routing.slots[i];
        perVoice[i] = perVoice[i] || modSourceInfo(r.source).scope == ModScope::PerVoice ||
                      (r.via != ModSource::None && modSourceInfo(r.via).scope == ModScope::PerVoice);

        if (perVoice[i] && metaSlot[i] >= 0)
            perVoice[static_cast<std::size_t>(metaSlot[i])] = true;
    }

    for (const auto s : sorted)
    {
        const auto i = static_cast<std::size_t>(s);
        const auto& r = routing.slots[i];

        CompiledModSlot c;
        c.slot = s;
        c.source = r.source;
        c.via = r.via;
        c.destination = destination[i];
        c.metaSlot = metaSlot[i];
        c.curve = r.curve;
        c.steps = std::clamp(r.steps, kMinStepCount, kMaxStepCount);
        polarityMapping(r.source, r.polarity, c.polarityScale, c.polarityOffset);
        c.lagMs = std::clamp(std::isfinite(r.lagMs) ? r.lagMs : 0.0f, 0.0f, kMaxLagMs);
        c.clampMin = std::clamp(std::isfinite(r.clampMin) ? r.clampMin : -1.0f, -1.0f, 1.0f);
        c.clampMax = std::clamp(std::isfinite(r.clampMax) ? r.clampMax : 1.0f, c.clampMin, 1.0f);
        c.perVoice = perVoice[i];
        c.sourceIsGlobal = modSourceInfo(r.source).scope == ModScope::Global;
        c.viaIsGlobal = modSourceInfo(r.via).scope == ModScope::Global;
        c.globalDestination = registry.spec(c.destination).modScope == ModScope::Global;
        plan->order.push_back(c);

        if (c.metaSlot < 0 &&
            std::find(plan->destinations.begin(), plan->destinations.end(), c.destination) ==
                plan->destinations.end())
            plan->destinations.push_back(c.destination);
    }

    return plan;
}

std::string describeSlotStatus(const ModPlan& plan, int slot)
{
    if (slot < 0 || slot >= kNumModSlots)
        return {};

    switch (plan.status[static_cast<std::size_t>(slot)])
    {
    case ModSlotStatus::Active: return "Active";
    case ModSlotStatus::Empty: return "Not routed";
    case ModSlotStatus::UnknownDestination: return "Destination not available in this version";
    case ModSlotStatus::NotADestination: return "That control cannot be modulated";
    case ModSlotStatus::Cycle:
    {
        const auto other = plan.cycleWith[static_cast<std::size_t>(slot)];
        return other >= 0 ? "Disabled: it would modulate itself through slot " + std::to_string(other + 1)
                          : std::string{ "Disabled: it would modulate itself" };
    }
    }

    return {};
}

bool wouldCreateCycle(const ModRouting& routing,
                      int slot,
                      const std::string& destinationId,
                      const ParameterRegistry& registry)
{
    if (slot < 0 || slot >= kNumModSlots)
        return false;

    auto trial = routing;
    auto& s = trial.slots[static_cast<std::size_t>(slot)];
    s.destination = destinationId;

    if (s.source == ModSource::None)
        s.source = ModSource::Macro1; // routed for the check, whatever the source will be

    const auto plan = compileModPlan(trial, registry);
    return plan->status[static_cast<std::size_t>(slot)] == ModSlotStatus::Cycle;
}

} // namespace relic
