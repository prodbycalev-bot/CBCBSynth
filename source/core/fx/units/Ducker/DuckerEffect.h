#pragma once

#include "core/fx/Effect.h"

namespace relic
{

/** A MIDI-triggered ducker: every note-on pulls the level down by Depth and lets it back up, the
    "pumping" of a sidechained pad, keyed from the notes instead of a kick drum (ADR-029).

    On a note-on the duck envelope rises from where it is to 1 in Attack, linearly, holds for Hold,
    then falls back as a one-pole with time constant Release; the gain is -Depth dB times the
    envelope, so the level moves in dB as an analogue VCA's does. A note-on during Hold or Release
    starts a new attack from the present envelope, so repeated notes never click. Keyed from the
    note-on positions the rack hands down (EffectContext::noteOns), sample-accurate. A sidechain
    audio input is RELIC-043; the envelope as a modulation source is RELIC-039.
*/
class DuckerEffect final : public Effect
{
public:
    enum Param
    {
        kDepth,
        kAttack,
        kHold,
        kRelease,
        kNumParams
    };

    [[nodiscard]] static const EffectDescriptor& describe() noexcept;

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    /** The duck envelope, 0 (no ducking) to 1 (Depth dB down). */
    [[nodiscard]] float envelope() const noexcept { return level; }

    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process(std::span<const float> values,
                 const EffectContext& context,
                 std::span<float> left,
                 std::span<float> right) noexcept override;

private:
    enum class Stage
    {
        Idle,
        Attack,
        Hold,
        Release
    };

    double sampleRate = 48000.0;
    Stage stage = Stage::Idle;
    float level = 0.0f;
    float attackFrom = 0.0f; ///< the envelope when the attack began
    int attackElapsed = 0;   ///< samples since the attack began
    int holdLeft = 0;
};

} // namespace relic
