#pragma once

#include "ModParams.h"
#include "ModSource.h"

#include <array>
#include <cstdint>
#include <string>

namespace relic
{

/** The shape applied to a slot's source before its amount (docs/ARCHITECTURE.md §5.2). Applied to
    the magnitude, so a bipolar source keeps its sign. Saved by name (ModRoutingIo). */
enum class ModCurve : std::uint8_t
{
    Linear,
    Exponential, ///< slow start: u squared
    Logarithmic, ///< fast start: 1 - (1 - u) squared
    SCurve,      ///< smoothstep: u squared times (3 - 2u)
    Step         ///< quantised to `steps` levels
};

/** How a slot reads its source's range. */
enum class ModPolarity : std::uint8_t
{
    Source,   ///< as the source is: 0..1 or -1..1
    Unipolar, ///< 0..1; a bipolar source is mapped (x + 1) / 2
    Bipolar   ///< -1..1; a unipolar source is mapped 2x - 1
};

/** One slot's routing: everything but its amount and bypass, which are host parameters
    (`mod.slotNN.amount`, `mod.slotNN.bypass`). Edited on the message thread only. */
struct ModSlotRouting
{
    ModSource source = ModSource::None;
    ModSource via = ModSource::None; ///< scales the amount; None for 1
    std::string destination;         ///< a parameter id; a slot's amount id for meta-modulation
    ModCurve curve = ModCurve::Linear;
    int steps = 8; ///< for ModCurve::Step, 2..32
    ModPolarity polarity = ModPolarity::Source;
    float lagMs = 0.0f;     ///< one-pole time constant on the slot's output; 0 for none
    float clampMin = -1.0f; ///< limits on the slot's output, in units of the destination's range
    float clampMax = 1.0f;

    [[nodiscard]] bool isRouted() const noexcept { return source != ModSource::None && !destination.empty(); }

    /** Exact equality: a routing loaded from its own saved state compares equal to the original. */
    [[nodiscard]] bool operator==(const ModSlotRouting& other) const noexcept
    {
        // Floats compared as "neither is less": exact, without -Wfloat-equal, and 0 equals -0.
        const auto same = [](float a, float b) { return !(a < b) && !(b < a); };

        return source == other.source && via == other.via && destination == other.destination &&
               curve == other.curve && steps == other.steps && polarity == other.polarity &&
               same(lagMs, other.lagMs) && same(clampMin, other.clampMin) && same(clampMax, other.clampMax);
    }
};

/** The whole matrix's routing. A value type, copied freely on the message thread. */
struct ModRouting
{
    std::array<ModSlotRouting, kNumModSlots> slots{};

    bool operator==(const ModRouting&) const = default;
};

inline constexpr int kMinStepCount = 2;
inline constexpr int kMaxStepCount = 32;
inline constexpr float kMaxLagMs = 10000.0f;

} // namespace relic
