#pragma once

#include "ParamSpec.h"

#include <atomic>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace relic
{

/** The authoritative list of every parameter the plugin has, and their current normalised values.

    Build order is fixed and checked (docs/ARCHITECTURE.md §4):

      1. construct
      2. add() each contributing block's spec table, in a deterministic order — globals, then every
         registered engine by engine id, then mod slots, then FX slots, then macros
      3. finalise() — sorts the id index, allocates the value array, applies defaults

    After finalise() the layout is frozen: no spec is added, removed or reordered for the lifetime
    of the instance. That is what lets the audio thread treat an index as a stable array offset, and
    what lets a host's saved automation keep meaning across sessions.

    Value access after finalise() is lock-free and RT-safe. Everything else is message-thread only.
*/
class ParameterRegistry
{
public:

    ParameterRegistry() = default;

    // Neither copyable nor movable, and not by accident: the audio thread reads this object in
    // place, and valuePointer() hands out pointers into it that the host parameter adapter keeps.
    // Moving one while a processBlock is in flight would be a race, so the type simply does not
    // allow it. Build it where it will live.
    ParameterRegistry (const ParameterRegistry&) = delete;
    ParameterRegistry& operator= (const ParameterRegistry&) = delete;
    ParameterRegistry (ParameterRegistry&&) = delete;
    ParameterRegistry& operator= (ParameterRegistry&&) = delete;

    // ---------------------------------------------------------------------------------------- build

    /** Appends a block of specs. Message thread, before finalise(). */
    void add (std::span<const ParamSpec> specs);

    /** Appends one spec. */
    void add (const ParamSpec& spec);

    /** Freezes the layout, builds the id lookup and applies defaults.

        @returns an empty string on success, or a description of the problem (a duplicate id, an
                 empty id, a default outside its range, a Choice without choices). The caller is
                 expected to treat a non-empty result as a programming error — the registry is a
                 compile-time-ish description that happens to be assembled at runtime.
    */
    [[nodiscard]] std::string finalise();

    [[nodiscard]] bool isFinalised() const noexcept
    {
        return finalised;
    }

    // ----------------------------------------------------------------------------------- inspection

    [[nodiscard]] int size() const noexcept
    {
        return static_cast<int> (specList.size());
    }

    [[nodiscard]] const ParamSpec& spec (int index) const noexcept;

    [[nodiscard]] std::span<const ParamSpec> specs() const noexcept
    {
        return { specList.data(), specList.size() };
    }

    /** Index of @p id, or -1 if there is no such parameter. Binary search, no allocation. */
    [[nodiscard]] int indexOf (std::string_view id) const noexcept;

    // ---------------------------------------------------------------------------------------- values

    /** Current normalised (0–1) value. RT-safe. */
    [[nodiscard]] float normalised (int index) const noexcept;

    /** Sets the normalised value, clamped to 0–1. RT-safe. */
    void setNormalised (int index, float value) noexcept;

    /** Current value in plain units. RT-safe. */
    [[nodiscard]] float plain (int index) const noexcept;

    /** Sets from a plain value, snapped and clamped to the parameter's range. RT-safe. */
    void setPlain (int index, float value) noexcept;

    /** Direct access to the atomic backing an index, for the host parameter adapter to share.
        Valid until the registry is destroyed. */
    [[nodiscard]] std::atomic<float>* valuePointer (int index) noexcept;

    void resetToDefaults() noexcept;

    // -------------------------------------------------------------------------------------- manifest

    /** Canonical JSON description of the frozen layout.

        Compared byte-for-byte against resources/param_manifest.json by a test, so that removing,
        retyping or re-ranging a released parameter cannot happen quietly. Formatting is fixed
        (sorted by id, "%.6f" for every number) so the comparison is stable across platforms.
    */
    [[nodiscard]] std::string toManifestJson() const;

private:

    struct IdEntry
    {
        std::string_view id;
        int index;
    };

    std::vector<ParamSpec> specList;
    std::vector<IdEntry> sortedIds;
    std::unique_ptr<std::atomic<float>[]> values;
    bool finalised = false;
};

} // namespace relic
