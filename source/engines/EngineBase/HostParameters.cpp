#include "HostParameters.h"

#include "EngineFactory.h"

#include "core/params/GlobalParams.h"

namespace relic
{

void addHostParameters(ParameterRegistry& registry)
{
    registry.add(globalParams());

    registerAllEngines();

    for (const auto& entry : EngineFactory::entries())
        registry.add(entry.describe().params);

    // TODO(phase-3): mod slots and macros. TODO(phase-6): FX slot parameters. Both append here,
    // after the engines. Tracked as RELIC-004 in docs/ROADMAP.md.
}

} // namespace relic
