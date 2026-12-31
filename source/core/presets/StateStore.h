#pragma once

#include "PresetMetadata.h"
#include "core/modulation/ModRouting.h"
#include "core/params/ParameterRegistry.h"

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace relic
{

/** Options for StateStore::save.

    At namespace scope rather than nested in StateStore: a default argument on a member function
    cannot use a nested class's default member initialiser, because the enclosing class is still
    incomplete at that point.
*/
struct StateSaveOptions
{
    /** Pretty-printed with one parameter per line. Host state is written compact; preset files and
        debugging want it readable. */
    bool pretty = false;

    /** The mod matrix's routing, written as a `modulation` section after the parameters when any
        slot is routed (ADR-026). Null, or nothing routed: no section, and the bytes are exactly
        those of a state from before the matrix existed. */
    const ModRouting* modRouting = nullptr;

    /** The FX rack's effect type per slot ("" for an empty slot), written as an `fx` section when
        not empty. The caller leaves it empty when the layout is the default one, so a state that
        never changed a slot's effect has the bytes it had before the rack existed. */
    juce::StringArray fxSlots;

    /** Also write each value's exact normalised form, as `"n"` beside the plain `"value"`, and keep
        every value that differs from its default by any amount. Host state sets this; preset files
        do not, so a hand-edited preset's `value` is never overridden.

        Plain units in six decimals cannot hold what a host can set on a steeply skewed range: the
        bottom 1 to 2 % of an envelope time's travel lies within a few float steps of its minimum, so
        it saved as the minimum and a host's project reloaded changed (clap-validator's
        state-reproducibility tests). A load of a state at the current schema version restores `n`
        exactly; an older state, which a migration may have rewritten, uses `value`. */
    bool exactValues = false;

    /** Written as a `preset` section ahead of the parameters when not null and not empty: preset
        files always, host state once a preset has been loaded. */
    const PresetMetadata* metadata = nullptr;

    /** The active engine's id, written as `activeEngine` after the plugin version when not empty
        (ADR-033). The caller leaves it empty for the default engine, so a state from before engines
        could be switched keeps its bytes. */
    juce::String activeEngine;

    /** Engines' own state (Engine::getState()), written as an `engineState` section, one entry per
        engine id with its state version, when any is given. */
    struct EngineState
    {
        juce::String engineId;
        int version = 1;
        juce::var state;
    };

    std::vector<EngineState> engineStates;
};

/** Outcome of StateStore::load. */
struct StateLoadResult
{
    bool ok = false;

    /** Parameters that were present in the state and applied. */
    int applied = 0;

    /** Ids in the state that this build has no parameter for. Not an error on its own. */
    juce::StringArray unknownIds;

    /** Populated when ok is false. */
    juce::String error;

    /** The `modulation` section; empty when the state has none, as every state from before the
        matrix existed. */
    ModRouting modRouting;

    /** Source ids in the modulation section that this build does not have. Their slots are left
        unrouted. */
    juce::StringArray unknownModSources;

    /** The `fx` section's slot types, as saved; empty when the state has none, which means the
        default layout. */
    juce::StringArray fxSlots;

    /** The `preset` section; empty when the state has none. */
    PresetMetadata metadata;

    /** `activeEngine`; empty when the state names none, which means the default engine. */
    juce::String activeEngine;

    /** The `engineState` section's entries; an engine with none in the state restores its defaults. */
    std::vector<StateSaveOptions::EngineState> engineStates;
};

/** Serialises and restores plugin state.
 *
 *  Format, per ADR-011: a JSON document carrying a schema version and the parameters whose values
 *  differ from their defaults. Only non-default values are stored, which keeps a session file small
 *  and makes a diff between two states readable.
 *
 *  Restoring runs the value set through the migration chain first, so a state written by an older
 *  build is brought up to the current schema before anything is applied, and a state from a newer
 *  build is refused rather than applied piecemeal.
 *
 *  Unknown ids are reported but not fatal: a project saved with a build that had more engines
 *  should still open, minus the parameters this build does not have.
 *
 *  This is the one serializer ADR-011 calls for: host state is this JSON compacted and deflated,
 *  and Phase 7's preset files will be the same JSON plus a metadata block.
 */
class StateStore
{
public:
    using SaveOptions = StateSaveOptions;
    using LoadResult = StateLoadResult;

    /** Encodes the registry's current values as JSON. */
    [[nodiscard]] static juce::String save(const ParameterRegistry& registry,
                                           const StateSaveOptions& options = {});

    /** Applies a JSON document to the registry.

        Parameters absent from the document are reset to their defaults, so loading a state is a
        complete description rather than a patch over whatever happened to be loaded before.

        On failure the registry is left untouched.
    */
    [[nodiscard]] static StateLoadResult load(ParameterRegistry& registry, const juce::String& json);

    /** The `preset` section of a document, without parsing or applying anything else: what the
        preset browser reads for every file it lists. Empty metadata when the document is not JSON
        or has no section. */
    [[nodiscard]] static PresetMetadata readMetadata(const juce::String& json);

    /** The `pluginVersion` a document was written by, or empty. */
    [[nodiscard]] static juce::String readPluginVersion(const juce::String& json);

    /** Wraps a JSON document for `getStateInformation`: a magic word, the wrapper version and a
        deflated payload. The magic word lets a future format change be detected rather than
        mis-parsed, and the compression matters because some hosts call getStateInformation on
        every GUI change.
    */
    static void writeToBlock(const juce::String& json, juce::MemoryBlock& destination);

    /** Reverses writeToBlock. Returns an empty string if the data is not a Relic state blob.

        Also accepts a bare JSON document, so a state written by a build before the wrapper existed
        — or pasted in by hand during development — still loads.
    */
    [[nodiscard]] static juce::String readFromBlock(const void* data, int sizeInBytes);
};

} // namespace relic
