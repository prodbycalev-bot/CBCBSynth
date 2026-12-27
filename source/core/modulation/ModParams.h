#pragma once

#include "ModSource.h"

#include "core/params/ParamSpec.h"

#include <span>
#include <string_view>

namespace relic
{

inline constexpr int kNumModSlots = 32;

/** Host parameters of the modulation system (docs/ARCHITECTURE.md §4.1): for each of the 32
    slots `mod.slotNN.amount` (bipolar, -100 to 100 %) and `mod.slotNN.bypass`, then `macro.1` to
    `macro.8` (0 to 100 %). Only the automatable fields are host parameters; a slot's source,
    via, destination, curve, polarity, lag and clamp are routing, saved with the state (ADR-026).

    Order: every amount, then every bypass, then the macros. Append-only like every parameter. */
[[nodiscard]] std::span<const ParamSpec> modulationParams() noexcept;

/** `mod.slotNN.amount` for a zero-based slot. */
[[nodiscard]] std::string_view modSlotAmountId(int slot) noexcept;

/** `mod.slotNN.bypass` for a zero-based slot. */
[[nodiscard]] std::string_view modSlotBypassId(int slot) noexcept;

/** `macro.N` for a zero-based macro. */
[[nodiscard]] std::string_view macroId(int macro) noexcept;

/** The zero-based slot whose amount parameter has this id, or -1. Meta-modulation targets one. */
[[nodiscard]] int modSlotForAmountId(std::string_view id) noexcept;

} // namespace relic
