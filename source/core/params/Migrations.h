#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace relic
{

/** A flat id → value view of saved state, as migrations see it.

    Deliberately not tied to JSON or to juce::var: a migration is a small, testable transformation
    on parameter values, and keeping it independent of the serialisation format means the same
    migration runs for a preset file, for host state, and for a hand-written test fixture.

    Insertion order is preserved so that a migrated document round-trips in a readable order.
*/
class StateValues
{
public:

    void set (std::string_view id, double value);

    [[nodiscard]] std::optional<double> get (std::string_view id) const;

    [[nodiscard]] bool contains (std::string_view id) const;

    /** Moves a value to a new id, keeping its position. No-op if @p oldId is absent.
        @returns true if something was renamed.
    */
    bool rename (std::string_view oldId, std::string_view newId);

    /** @returns true if something was removed. */
    bool remove (std::string_view id);

    /** Applies @p transform to the value at @p id, if present. */
    bool transform (std::string_view id, double (*transform) (double));

    [[nodiscard]] std::size_t size() const noexcept
    {
        return entries.size();
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return entries.empty();
    }

    struct Entry
    {
        std::string id;
        double value;
    };

    [[nodiscard]] std::span<const Entry> all() const noexcept
    {
        return { entries.data(), entries.size() };
    }

private:

    [[nodiscard]] Entry* find (std::string_view id);
    [[nodiscard]] const Entry* find (std::string_view id) const;

    std::vector<Entry> entries;
};

/** One step from version N to version N+1. */
struct Migration
{
    int fromVersion;
    void (*apply) (StateValues&);
    std::string_view description;
};

/** The migration chain, ordered by fromVersion and contiguous.

    Empty while the schema is still at version 1 — there is nothing older to migrate from. When a
    parameter is renamed, re-ranged or removed, a step is appended here, RELIC_STATE_SCHEMA_VERSION
    in cmake/Version.cmake is bumped, and a fixture for the old version goes into the tests.
*/
[[nodiscard]] std::span<const Migration> migrationTable() noexcept;

enum class MigrationOutcome
{
    upToDate,        ///< already at the target version; nothing was changed
    migrated,        ///< one or more steps were applied
    futureVersion,   ///< state is newer than this build understands — refused, nothing changed
    missingStep      ///< the chain has a gap; a programming error, refused rather than guessed at
};

struct MigrationResult
{
    MigrationOutcome outcome = MigrationOutcome::upToDate;
    int fromVersion = 0;
    int toVersion = 0;
    int stepsApplied = 0;
    std::string message;

    [[nodiscard]] bool ok() const noexcept
    {
        return outcome == MigrationOutcome::upToDate || outcome == MigrationOutcome::migrated;
    }
};

/** Brings @p values from @p fromVersion up to @p toVersion.

    A state from a *newer* version is refused rather than loaded partially: silently dropping
    parameters a newer build added would turn "open an old session in an old build" into data loss.
*/
[[nodiscard]] MigrationResult migrate (StateValues& values, int fromVersion, int toVersion);

/** Overload targeting this build's current schema version. */
[[nodiscard]] MigrationResult migrate (StateValues& values, int fromVersion);

} // namespace relic
