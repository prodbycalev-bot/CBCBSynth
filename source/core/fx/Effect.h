#pragma once

#include "core/params/ParamRange.h"
#include "core/params/ParamSpec.h"

#include <span>
#include <string_view>

namespace relic
{

/** Each FX slot has 16 generic parameters (ADR-007): `fx.slot<N>.p01` to `.p16`. */
inline constexpr int kFxParamsPerSlot = 16;

/** One of an effect's own parameters: what a slot's generic `pNN` means while that effect is in
    the slot. The host sees the generic parameter as 0 to 100 %; the rack maps it through `range`.
    Static storage only, as ParamSpec: string_views and spans must outlive the descriptor. */
struct EffectParam
{
    std::string_view name;
    ParamRange range{};
    float defaultPlain = 0.0f;
    ParamUnit unit = ParamUnit::None;
    ParamType type = ParamType::Float;

    /** Step names, for ParamType::Choice. */
    // NOLINTNEXTLINE(readability-redundant-member-init): see ParamSpec::choices
    std::span<const std::string_view> choices{};

    [[nodiscard]] float defaultNormalised() const noexcept { return range.toNormalised(defaultPlain); }

    /** The plain value for a slot parameter at @p normalised (0..1); discrete types are rounded. */
    [[nodiscard]] float fromNormalised(float normalised) const noexcept
    {
        const auto plain = range.fromNormalised(normalised);
        return type == ParamType::Float ? plain : range.snap(plain);
    }
};

/** What an effect is: its stable id, its name in the UI, and its parameters (at most 16).

    `id` is saved in state and presets and is the contract for which effect a slot holds, so it is
    never renamed or reused, as a parameter id is not. The parameters' order is the contract for
    what each `pNN` means, so it is append-only too (ADR-007). */
struct EffectDescriptor
{
    std::string_view id;
    std::string_view displayName;

    /** For grouping in the slot's type menu ("Modulation", "Delay", "Reverb"...). */
    std::string_view category;

    /** The slot's mix when this effect is chosen for it, in percent. */
    float defaultMixPercent = 100.0f;

    std::span<const EffectParam> params;
};

/** What an effect needs from the host each block, besides its parameters. */
struct EffectContext
{
    double bpm = 120.0;
    bool hostPlaying = false;

    /** The host block's note-on positions, in samples from the block's start, ascending: what a
        MIDI-keyed effect (the ducker) triggers from (ADR-029). Views the processor's own storage,
        valid for this process() call only. */
    // The explicit {} is what lets aggregate initializers that stop before it leave it out without
    // -Wmissing-field-initializers.
    std::span<const int> noteOns{}; // NOLINT(readability-redundant-member-init): see above

    /** Where the span handed to process() starts within the host block. The rack splits a block
        longer than its prepared maximum into chunks and advances this for each, so an effect maps
        `noteOns` onto its own samples as `noteOns[k] - blockOffset`. */
    int blockOffset = 0;
};

/** One effect unit.

    The rack owns the dry path: process() replaces the block with the effect's fully wet output,
    and the slot crossfades it against the dry signal by its mix and bypass. Units are stereo in,
    stereo out; a mono effect processes each channel alike.

    prepare() allocates and is called off the audio thread, before the effect is published to it.
    reset(), process() and everything they call follow the rules of the audio thread in CLAUDE.md.
*/
class Effect
{
public:
    virtual ~Effect() = default;

    Effect() = default;
    Effect(const Effect&) = delete;
    Effect& operator=(const Effect&) = delete;
    Effect(Effect&&) = delete;
    Effect& operator=(Effect&&) = delete;

    [[nodiscard]] virtual const EffectDescriptor& descriptor() const noexcept = 0;

    /** Sizes buffers for @p sampleRate and blocks of up to @p maxBlockSize. Allocates. */
    virtual void prepare(double sampleRate, int maxBlockSize) = 0;

    /** Clears all state (delay lines, filters, tails) to silence. Bounded work, no allocation. */
    virtual void reset() noexcept = 0;

    /** Processes one block in place. @p values holds the plain value of each descriptor parameter,
        in descriptor order, already modulated; it changes at most once per block, so a unit
        smooths whatever would step audibly. Blocks are never longer than prepare()'s maximum. */
    virtual void process(std::span<const float> values,
                         const EffectContext& context,
                         std::span<float> left,
                         std::span<float> right) noexcept = 0;
};

} // namespace relic
