#include "FxRack.h"

#include "core/modulation/ModMatrix.h"
#include "core/params/ParameterRegistry.h"

#include <algorithm>
#include <cmath>

namespace relic
{

FxRack::~FxRack()
{
    // Hand-overs the audio thread never took are still ours. The audio thread is gone by now.
    for (auto& p : pending)
        delete p.exchange(nullptr); // NOLINT(cppcoreguidelines-owning-memory): published by publish()

    (void)pool.drain();
}

void FxRack::prepare(const ParameterRegistry& registry, double sampleRate, int maxBlockSize)
{
    maxBlock = std::max(maxBlockSize, 1);
    wetLeft.assign(static_cast<std::size_t>(maxBlock), 0.0f);
    wetRight.assign(static_cast<std::size_t>(maxBlock), 0.0f);

    const auto rampSamples = std::max(1.0, sampleRate * static_cast<double>(kRampMs) / 1000.0);
    rampStep = static_cast<float>(1.0 / rampSamples);

    for (int s = 0; s < kNumFxSlots; ++s)
    {
        auto& slot = slots[static_cast<std::size_t>(s)];
        slot.bypassIndex = registry.indexOf(fxSlotBypassId(s));
        slot.mixIndex = registry.indexOf(fxSlotMixId(s));

        for (int p = 0; p < kFxParamsPerSlot; ++p)
            slot.paramIndex[static_cast<std::size_t>(p)] = registry.indexOf(fxSlotParamId(s, p));
    }

    reset();
}

void FxRack::installNow(int slot, std::unique_ptr<Effect> effect)
{
    if (slot < 0 || slot >= kNumFxSlots)
        return;

    // A hand-over the audio thread never took is superseded by this one.
    const std::unique_ptr<Handover> superseded{ pending[static_cast<std::size_t>(slot)].exchange(nullptr) };

    auto& s = slots[static_cast<std::size_t>(slot)];
    s.live = std::move(effect);
    s.incoming.reset();
    s.swapping = false;
    s.swapGain = 1.0f;
    s.needsReset = true;
}

void FxRack::publish(int slot, std::unique_ptr<Effect> effect)
{
    if (slot < 0 || slot >= kNumFxSlots)
        return;

    auto box = std::make_unique<Handover>();
    box->effect = std::move(effect);

    // The previous value is either null (taken) or a box the audio thread never saw, which is
    // therefore ours to destroy.
    const std::unique_ptr<Handover> superseded{ pending[static_cast<std::size_t>(slot)].exchange(
        box.release()) };
}

void FxRack::reset() noexcept
{
    for (auto& slot : slots)
    {
        if (slot.incoming != nullptr && slot.swapping)
        {
            // Settle a swap in progress at its destination, as if its ramp had finished. The old
            // effect goes to the pool; if the pool is full it simply stays until the next swap.
            if (pool.retire(std::move(slot.live)))
            {
                slot.live = std::move(slot.incoming);
                slot.swapping = false;
            }
        }

        if (slot.live != nullptr)
            slot.live->reset();

        slot.swapGain = slot.swapping ? 0.0f : 1.0f;
        slot.wet = 0.0f;
        slot.idle = true;
        slot.needsReset = false;
    }
}

void FxRack::adoptHandovers() noexcept
{
    for (std::size_t i = 0; i < slots.size(); ++i)
    {
        // Each adoption can retire the box and a superseded incoming effect: take one only when
        // both are sure to fit, so no retirement can fail after the exchange.
        if (pool.capacity() - pool.pending() < 3)
            return;

        std::unique_ptr<Handover> box{ pending[i].exchange(nullptr) };

        if (box == nullptr)
            continue;

        auto& slot = slots[i];
        (void)pool.retire(std::move(slot.incoming));

        if (slot.live == nullptr)
        {
            // Nothing to fade out: start the new effect at once, from silence.
            slot.live = std::move(box->effect);
            slot.swapping = false;
            slot.swapGain = 0.0f;
        }
        else
        {
            slot.incoming = std::move(box->effect);
            slot.swapping = true;
        }

        slot.needsReset = true;
        (void)pool.retire(std::move(box));
    }
}

float FxRack::readNormalised(const ParameterRegistry& registry, const ModMatrix* matrix, int index) noexcept
{
    if (index < 0)
        return 0.0f;

    auto n = registry.normalised(index);

    if (matrix != nullptr)
        n += matrix->globalOffset(index);

    return std::clamp(n, 0.0f, 1.0f);
}

void FxRack::process(const ParameterRegistry& registry,
                     const ModMatrix* matrix,
                     const EffectContext& context,
                     std::span<float> left,
                     std::span<float> right) noexcept
{
    adoptHandovers();

    const auto numSamples = std::min(left.size(), right.size());

    for (auto& slot : slots)
    {
        if (slot.live == nullptr && !slot.swapping)
        {
            // An empty slot passes the signal through; its ramps restart from silence.
            slot.wet = 0.0f;
            slot.idle = true;
            continue;
        }

        const auto bypassed = slot.bypassIndex < 0 || registry.plain(slot.bypassIndex) >= 0.5f;
        const auto wetTarget = bypassed ? 0.0f : readNormalised(registry, matrix, slot.mixIndex);

        for (std::size_t start = 0; start < numSamples; start += static_cast<std::size_t>(maxBlock))
        {
            // Per chunk, not per block: a swap that completes between chunks must not hand the new
            // effect values mapped through the old one's ranges.
            if (slot.live != nullptr)
            {
                const auto params = slot.live->descriptor().params;

                for (std::size_t p = 0; p < params.size(); ++p)
                    slot.values[p] =
                        params[p].fromNormalised(readNormalised(registry, matrix, slot.paramIndex[p]));
            }

            const auto count = std::min(static_cast<std::size_t>(maxBlock), numSamples - start);
            auto chunkContext = context;
            chunkContext.blockOffset = context.blockOffset + static_cast<int>(start);
            processChunk(
                slot, wetTarget, chunkContext, left.subspan(start, count), right.subspan(start, count));
        }
    }
}

void FxRack::processChunk(Slot& slot,
                          float wetTarget,
                          const EffectContext& context,
                          std::span<float> left,
                          std::span<float> right) noexcept
{
    const auto n = left.size();

    // A change of effect in a slot that is silent anyway has nothing to fade: complete it now.
    if (slot.swapping && slot.wet <= 0.0f && wetTarget <= 0.0f && pool.capacity() - pool.pending() >= 1)
    {
        (void)pool.retire(std::move(slot.live));
        slot.live = std::move(slot.incoming);
        slot.swapping = false;
        slot.swapGain = 1.0f;
    }

    // Settled out of the signal: no work, and a fresh start when it is next heard.
    if (!slot.swapping && slot.wet <= 0.0f && wetTarget <= 0.0f)
    {
        slot.wet = 0.0f;
        slot.idle = true;
        slot.needsReset = true;
        return;
    }

    if (slot.live == nullptr)
    {
        // Ramping into a slot that is being emptied has nothing to blend: finish the swap now.
        slot.live = std::move(slot.incoming);
        slot.swapping = false;
        slot.swapGain = 0.0f;
        return;
    }

    if (slot.needsReset)
    {
        slot.live->reset();
        slot.needsReset = false;
    }

    slot.idle = false;

    const std::span<float> wetL{ wetLeft.data(), n };
    const std::span<float> wetR{ wetRight.data(), n };
    std::copy(left.begin(), left.end(), wetL.begin());
    std::copy(right.begin(), right.end(), wetR.begin());

    slot.live->process(std::span<const float>{ slot.values.data(), slot.live->descriptor().params.size() },
                       context,
                       wetL,
                       wetR);

    const auto step = rampStep;
    auto wet = slot.wet;
    auto swapGain = slot.swapGain;
    const auto swapTarget = slot.swapping ? 0.0f : 1.0f;

    for (std::size_t i = 0; i < n; ++i)
    {
        wet += std::clamp(wetTarget - wet, -step, step);
        swapGain += std::clamp(swapTarget - swapGain, -step, step);

        const auto w = wet * swapGain;
        left[i] += w * (wetL[i] - left[i]);
        right[i] += w * (wetR[i] - right[i]);
    }

    slot.wet = wet;
    slot.swapGain = swapGain;

    // The old effect has faded out: retire it and start the new one (or none) from silence.
    if (slot.swapping && swapGain <= 0.0f && pool.capacity() - pool.pending() >= 1)
    {
        (void)pool.retire(std::move(slot.live));
        slot.live = std::move(slot.incoming);
        slot.swapping = false;
        slot.needsReset = true;

        if (slot.live == nullptr)
        {
            slot.wet = 0.0f;
            slot.idle = true;
        }
    }
}

const Effect* FxRack::liveEffect(int slot) const noexcept
{
    return slot >= 0 && slot < kNumFxSlots ? slots[static_cast<std::size_t>(slot)].live.get() : nullptr;
}

bool FxRack::isSwapping(int slot) const noexcept
{
    return slot >= 0 && slot < kNumFxSlots && slots[static_cast<std::size_t>(slot)].swapping;
}

} // namespace relic
