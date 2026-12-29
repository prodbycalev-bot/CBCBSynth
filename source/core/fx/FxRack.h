#pragma once

#include "Effect.h"
#include "FxParams.h"

#include "core/util/ReleasePool.h"

#include <array>
#include <atomic>
#include <memory>
#include <span>
#include <vector>

namespace relic
{

class ModMatrix;
class ParameterRegistry;

/** The 8-slot effects rack (docs/ARCHITECTURE.md §10), serial: slot 1 into slot 2 and so on.

    Each slot holds at most one Effect. The slot owns the dry path: the effect replaces a copy of
    the block with its wet output, and the slot blends that against the dry input by its mix, with
    bypass as a mix of zero. Mix, bypass and a change of effect all ramp over kRampMs, per sample,
    so none of them steps the output. A slot that is bypassed and has finished ramping out does no
    work at all, and its effect is reset before it is next heard, so it never replays a stale tail.

    Threads. prepare(), installNow(), publish() and collectGarbage() are for the message thread;
    process() and reset() for the audio thread. A change of effect is the swap protocol of
    ARCHITECTURE.md §8: the message thread builds and prepares the new effect and publish()es it
    through an atomic pointer; the audio thread adopts it at a block start, fades the old one out
    and the new one in, and hands the old one to a ReleasePool, which collectGarbage() empties on
    the message thread. Nothing is constructed or destroyed on the audio thread.

    Parameters are read straight from the registry once per block, plus the mod matrix's global
    offset for each (every mix and pNN is a global destination, ADR-007).

    TODO(phase-6): the parallel A/B split with its crossfade, reordering slots through the same swap
    protocol, and the effects' exported modulation sources (`gr`, `env`). Tracked as RELIC-039.
*/
class FxRack
{
public:
    /** Mix, bypass and effect-change ramps. Long enough that a full-scale step becomes a slope
        well below audibility as a click; short enough to feel immediate under a mouse. */
    static constexpr float kRampMs = 10.0f;

    FxRack() = default;
    ~FxRack();

    FxRack(const FxRack&) = delete;
    FxRack& operator=(const FxRack&) = delete;
    FxRack(FxRack&&) = delete;
    FxRack& operator=(FxRack&&) = delete;

    /** Binds the slots to their parameters and sizes the scratch buffers. Message thread, while
        the audio thread is not running (prepareToPlay). Allocates. Keeps installed effects; their
        own prepare() is the caller's, as it is for publish(). */
    void prepare(const ParameterRegistry& registry, double sampleRate, int maxBlockSize);

    /** Puts @p effect (prepared, or null for an empty slot) in @p slot at once, with no ramp.
        Message thread, while the audio thread is not running. */
    void installNow(int slot, std::unique_ptr<Effect> effect);

    /** Hands @p effect (prepared, or null to empty the slot) to the audio thread, which ramps to
        it at its next block. Message thread, any time. An earlier hand-over to the same slot that
        the audio thread has not yet taken is destroyed here, replaced by this one. */
    void publish(int slot, std::unique_ptr<Effect> effect);

    /** Destroys what the audio thread has retired. Message thread; call after publish() and on a
        timer. Returns how many objects it freed. */
    std::size_t collectGarbage() noexcept { return pool.drain(); }

    /** Clears every effect's state and settles every ramp at its target. Audio thread, or any
        thread while it is not running. */
    void reset() noexcept;

    /** Runs the rack over one block, in place. @p matrix may be null (no modulation). */
    void process(const ParameterRegistry& registry,
                 const ModMatrix* matrix,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept;

    /** The effect the audio thread is running in @p slot, or null. For tests and the message
        thread's diagnostics only: it changes under a concurrent process(). */
    [[nodiscard]] const Effect* liveEffect(int slot) const noexcept;

    /** True while @p slot is ramping between effects. Test use, as liveEffect(). */
    [[nodiscard]] bool isSwapping(int slot) const noexcept;

private:
    /** A published effect in transit. A box, so that "empty the slot" (a null effect) can be told
        apart from "nothing published" (a null pointer). */
    struct Handover
    {
        std::unique_ptr<Effect> effect;
    };

    struct Slot
    {
        std::unique_ptr<Effect> live;
        std::unique_ptr<Effect> incoming;
        bool swapping = false;

        float wet = 0.0f;       ///< current mix x (not bypassed), ramped
        float swapGain = 1.0f;  ///< ramps to 0 and back across a change of effect
        bool idle = true;       ///< not processing: bypassed and settled, or empty
        bool needsReset = true; ///< reset the effect before it is next heard

        int bypassIndex = -1;
        int mixIndex = -1;
        std::array<int, kFxParamsPerSlot> paramIndex{};
        std::array<float, kFxParamsPerSlot> values{};
    };

    void adoptHandovers() noexcept;
    void processChunk(Slot& slot,
                      float wetTarget,
                      const EffectContext& context,
                      std::span<float> left,
                      std::span<float> right) noexcept;
    [[nodiscard]] static float
    readNormalised(const ParameterRegistry& registry, const ModMatrix* matrix, int index) noexcept;

    std::array<Slot, kNumFxSlots> slots{};
    std::array<std::atomic<Handover*>, kNumFxSlots> pending{};

    /** Retired effects and hand-over boxes; each adoption retires at most two. */
    ReleasePool pool{ std::size_t{ 4 } * kNumFxSlots };

    std::vector<float> wetLeft;
    std::vector<float> wetRight;
    int maxBlock = 0;
    float rampStep = 1.0f; ///< per-sample ramp increment, 1 / (kRampMs in samples)
};

} // namespace relic
