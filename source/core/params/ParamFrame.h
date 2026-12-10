#pragma once

#include "ParameterRegistry.h"
#include "ValueSmoother.h"

#include <span>
#include <vector>

namespace relic
{

/** Per-block snapshot of the parameters that the current configuration actually uses.

    The registry holds every parameter the plugin has — with eight engines that is on the order of
    1500 (ADR-002). Reading and smoothing all of them every block would be waste, since only the
    active engine's parameters plus the shared sections can affect the output.

    ParamFrame is prepared with the subset of registry indices that matter, and from then on:

      - snapshotTargets() reads those atomics once per block and feeds the smoothers (RT-safe)
      - base(slot) gives the per-block value
      - nextSample(slot) advances a per-sample smoother

    Callers work in *slots* — dense indices into this frame — rather than registry indices, so the
    per-sample path is a contiguous array walk. Translate once with slotFor() outside the loop.
*/
class ParamFrame
{
public:

    /** Allocates and configures smoothers for @p registryIndices.

        Not RT-safe: call from prepareToPlay, or off-thread as part of building a new engine
        configuration. Smoothers start snapped to the registry's current values, so the first block
        after a preset load does not ramp up from zero.
    */
    void prepare (ParameterRegistry& registry,
                  std::span<const int> registryIndices,
                  double sampleRate);

    /** Reads the subset's atomics and sets smoother targets. RT-safe; call once per block. */
    void snapshotTargets (const ParameterRegistry& registry) noexcept;

    /** Snaps every smoother to its parameter's current value, skipping the ramp.
        Use after a preset load or a sample-rate change. RT-safe.
    */
    void snapAll (const ParameterRegistry& registry) noexcept;

    /** Dense slot for a registry index, or -1 if that parameter is not in this frame. */
    [[nodiscard]] int slotFor (int registryIndex) const noexcept;

    [[nodiscard]] int numSlots() const noexcept
    {
        return static_cast<int> (smoothers.size());
    }

    /** Registry index behind a slot. */
    [[nodiscard]] int registryIndexFor (int slot) const noexcept
    {
        return indices[static_cast<std::size_t> (slot)];
    }

    /** Current value in plain units, without advancing a per-sample smoother. */
    [[nodiscard]] float base (int slot) const noexcept
    {
        return smoothers[static_cast<std::size_t> (slot)].current();
    }

    /** Advances the slot's smoother by one sample and returns the new value. */
    float nextSample (int slot) noexcept
    {
        return smoothers[static_cast<std::size_t> (slot)].nextSample();
    }

    /** Advances a slot without reading intermediate values. */
    void skip (int slot, int numSamples) noexcept
    {
        smoothers[static_cast<std::size_t> (slot)].skip (numSamples);
    }

    /** True if any slot is still ramping. Lets a caller take a cheaper path on a settled block. */
    [[nodiscard]] bool isSmoothing() const noexcept;

    [[nodiscard]] ValueSmoother& smoother (int slot) noexcept
    {
        return smoothers[static_cast<std::size_t> (slot)];
    }

private:

    std::vector<ValueSmoother> smoothers;
    std::vector<int> indices;          ///< slot -> registry index
    std::vector<int> slotOfRegistry;   ///< registry index -> slot, or -1
};

} // namespace relic
