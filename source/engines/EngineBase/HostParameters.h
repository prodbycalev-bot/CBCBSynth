#pragma once

#include "core/params/ParameterRegistry.h"

namespace relic
{

/** Adds every host-facing parameter to @p registry, in the one fixed order the plugin, the
    manifest tool and the GUI snapshot tool all share (ARCHITECTURE.md §4): the globals, then each
    registered engine's parameters in engine-id order (ADR-002). Registers the engines first.

    Call once on an empty registry, then finalise() it. Off the audio thread only: it allocates.
*/
void addHostParameters(ParameterRegistry& registry);

} // namespace relic
