#include "HostParameters.h"

#include "EngineFactory.h"

#include "core/fx/FxParams.h"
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

    // The FX rack's slots (ADR-007), after the modulation system: appended last, as every block of
    // ids is, so no earlier id moves.
    registry.add(fxParams());
}

} // namespace relic
