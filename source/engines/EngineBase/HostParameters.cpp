#include "HostParameters.h"

#include "EngineFactory.h"

#include "core/modulation/ModParams.h"
#include "core/params/GlobalParams.h"

namespace relic
{

void addHostParameters(ParameterRegistry& registry)
{
    registry.add(globalParams());

    registerAllEngines();

    for (const auto& entry : EngineFactory::entries())
        registry.add(entry.describe().params);

    // The modulation system's slots and macros (ADR-026), after the engines.
    registry.add(modulationParams());

    // TODO(phase-6): FX slot parameters append here, after the modulation system. Tracked as
    // RELIC-004 in docs/ROADMAP.md.
}

} // namespace relic
