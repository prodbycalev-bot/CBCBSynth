#pragma once

#include "core/modulation/ModRouting.h"

#include <juce_core/juce_core.h>

/** The `modulation` section of saved state and presets (ADR-026): one object per routed slot.

    Sources and destinations are stored by their string ids. An unknown destination is kept as it
    is, so a state from a build with more engines comes back intact and the compiler reports the
    slot as unavailable; an unknown source leaves the slot unrouted and is reported. */
namespace relic::modrouting
{

/** The slots that are not in their default state, or an empty array when none are. */
[[nodiscard]] juce::var toVar(const ModRouting& routing);

/** Reads @p section into @p routing, which starts empty. Ids of sources this build lacks are added
    to @p unknownSources. Never fails: a malformed entry is skipped. */
void fromVar(const juce::var& section, ModRouting& routing, juce::StringArray& unknownSources);

[[nodiscard]] juce::String curveId(ModCurve curve);
[[nodiscard]] juce::String polarityId(ModPolarity polarity);

} // namespace relic::modrouting
