#include "ParamFrame.h"

#include <cassert>

namespace relic
{

void ParamFrame::prepare (ParameterRegistry& registry,
                          std::span<const int> registryIndices,
                          double sampleRate)
{
    assert (registry.isFinalised() && "ParamFrame::prepare before the registry was finalised");

    smoothers.assign (registryIndices.size(), ValueSmoother {});
    indices.assign (registryIndices.begin(), registryIndices.end());

    // Reverse map covering the whole registry: a few kilobytes, and it turns slotFor() into one
    // bounds check and one load instead of a search.
    slotOfRegistry.assign (static_cast<std::size_t> (registry.size()), -1);

    for (std::size_t slot = 0; slot < indices.size(); ++slot)
    {
        const auto registryIndex = indices[slot];
        assert (registryIndex >= 0 && registryIndex < registry.size());

        slotOfRegistry[static_cast<std::size_t> (registryIndex)] = static_cast<int> (slot);

        const auto& spec = registry.spec (registryIndex);
        auto& smoother = smoothers[slot];

        smoother.snapTo (registry.plain (registryIndex));
        smoother.prepare (sampleRate, spec.smoothingMs, spec.smoothing);
        smoother.snapTo (registry.plain (registryIndex));
    }
}

void ParamFrame::snapshotTargets (const ParameterRegistry& registry) noexcept
{
    for (std::size_t slot = 0; slot < indices.size(); ++slot)
        smoothers[slot].setTarget (registry.plain (indices[slot]));
}

void ParamFrame::snapAll (const ParameterRegistry& registry) noexcept
{
    for (std::size_t slot = 0; slot < indices.size(); ++slot)
        smoothers[slot].snapTo (registry.plain (indices[slot]));
}

int ParamFrame::slotFor (int registryIndex) const noexcept
{
    if (registryIndex < 0 || registryIndex >= static_cast<int> (slotOfRegistry.size()))
        return -1;

    return slotOfRegistry[static_cast<std::size_t> (registryIndex)];
}

bool ParamFrame::isSmoothing() const noexcept
{
    for (const auto& smoother : smoothers)
        if (smoother.isSmoothing())
            return true;

    return false;
}

} // namespace relic
