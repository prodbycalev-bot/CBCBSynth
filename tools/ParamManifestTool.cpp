// Prints the canonical parameter manifest to stdout.
//
// The manifest is the frozen record of the plugin's host-facing parameter contract: ids, types,
// ranges, defaults and step counts. A test compares the live registry against the checked-in copy,
// so a parameter cannot change range or disappear without someone noticing.
//
// Regenerate with scripts/update_param_manifest.sh — never by hand.

#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"

#include <cstdio>
#include <iostream>

int main()
{
    relic::ParameterRegistry registry;

    // Must match the build order used by the plugin, or the manifest describes a layout that does
    // not exist. Engines, mod slots, FX slots and macros join this list in later phases.
    registry.add(relic::globalParams());

    const auto error = registry.finalise();

    if (!error.empty())
    {
        // Return value discarded: we return a failure code on the next line regardless, so a
        // failed write to stderr leaves nothing to report it with.
        (void)std::fprintf(stderr, "parameter registry is invalid: %s\n", error.c_str());
        return 1;
    }

    std::cout << registry.toManifestJson();
    return 0;
}
