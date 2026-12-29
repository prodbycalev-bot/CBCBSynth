#pragma once

#include "Effect.h"

#include "core/params/ParamSpec.h"

#include <span>
#include <string_view>

namespace relic
{

inline constexpr int kNumFxSlots = 8;

/** The FX rack's host parameters (ADR-007): for each of the 8 slots, `fx.slot<N>.bypass`,
    `fx.slot<N>.mix` and `fx.slot<N>.p01` to `.p16`, in that order, slot by slot. Appended to the
    host parameters after the modulation system's. Every one but bypass is a global modulation
    destination. Registers the effects (registerAllEffects()) on first call. */
[[nodiscard]] std::span<const ParamSpec> fxParams() noexcept;

/** Ids for slot @p slot (0-based), or empty out of range. */
[[nodiscard]] std::string_view fxSlotBypassId(int slot) noexcept;
[[nodiscard]] std::string_view fxSlotMixId(int slot) noexcept;
[[nodiscard]] std::string_view fxSlotParamId(int slot, int param) noexcept;

/** The effect id slot @p slot holds in a fresh plugin and in any state without an `fx` section;
    empty for an empty slot. */
[[nodiscard]] std::string_view defaultFxSlotType(int slot) noexcept;

} // namespace relic
