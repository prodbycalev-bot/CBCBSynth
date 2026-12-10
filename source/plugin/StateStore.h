#pragma once

#include "core/params/ParameterRegistry.h"

#include <juce_core/juce_core.h>

#include <string>

namespace relic
{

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
 *  TODO(phase-7): the parameter-to-JSON encoding here becomes the shared serializer in
 *  core/presets, so preset files and host state go through one code path as ADR-011 requires.
 *  Tracked as RELIC-002 in docs/ROADMAP.md.
 */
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
};

class StateStore
{
public:
    using SaveOptions = StateSaveOptions;
    using LoadResult = StateLoadResult;

    /** Encodes the registry's current values as JSON. */
    [[nodiscard]] static juce::String save(const ParameterRegistry& registry, StateSaveOptions options = {});

    /** Applies a JSON document to the registry.

        Parameters absent from the document are reset to their defaults, so loading a state is a
        complete description rather than a patch over whatever happened to be loaded before.

        On failure the registry is left untouched.
    */
    [[nodiscard]] static StateLoadResult load(ParameterRegistry& registry, const juce::String& json);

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
