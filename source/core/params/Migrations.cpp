#include "Migrations.h"

#include <relic/RelicConfig.h>

#include <algorithm>
#include <array>

namespace relic
{

StateValues::Entry* StateValues::find (std::string_view id)
{
    const auto it = std::find_if (entries.begin(), entries.end(),
                                  [id] (const Entry& entry) { return entry.id == id; });

    return it == entries.end() ? nullptr : &(*it);
}

const StateValues::Entry* StateValues::find (std::string_view id) const
{
    const auto it = std::find_if (entries.begin(), entries.end(),
                                  [id] (const Entry& entry) { return entry.id == id; });

    return it == entries.end() ? nullptr : &(*it);
}

void StateValues::set (std::string_view id, double value)
{
    if (auto* existing = find (id))
    {
        existing->value = value;
        return;
    }

    entries.push_back (Entry { std::string { id }, value });
}

std::optional<double> StateValues::get (std::string_view id) const
{
    if (const auto* entry = find (id))
        return entry->value;

    return std::nullopt;
}

bool StateValues::contains (std::string_view id) const
{
    return find (id) != nullptr;
}

bool StateValues::rename (std::string_view oldId, std::string_view newId)
{
    auto* entry = find (oldId);

    if (entry == nullptr)
        return false;

    // If the new id is already present, the old value wins: a rename means "this is the same
    // setting under a new name", so the stored one is the user's.
    if (auto* existing = find (newId); existing != nullptr && existing != entry)
    {
        existing->value = entry->value;
        return remove (oldId);
    }

    entry->id = std::string { newId };
    return true;
}

bool StateValues::remove (std::string_view id)
{
    const auto it = std::find_if (entries.begin(), entries.end(),
                                  [id] (const Entry& entry) { return entry.id == id; });

    if (it == entries.end())
        return false;

    entries.erase (it);
    return true;
}

bool StateValues::transform (std::string_view id, double (*transformFn) (double))
{
    if (transformFn == nullptr)
        return false;

    if (auto* entry = find (id))
    {
        entry->value = transformFn (entry->value);
        return true;
    }

    return false;
}

std::span<const Migration> migrationTable() noexcept
{
    // Schema version 1 is the first released format, so there is nothing to migrate from yet.
    // This is intentionally empty rather than absent: migrate() is already wired up and tested,
    // so the first real migration is one table entry and a fixture, not new plumbing.
    static constexpr std::array<Migration, 0> table {};
    return { table.data(), table.size() };
}

MigrationResult migrate (StateValues& values, int fromVersion, int toVersion)
{
    MigrationResult result;
    result.fromVersion = fromVersion;
    result.toVersion = toVersion;

    if (fromVersion > toVersion)
    {
        result.outcome = MigrationOutcome::futureVersion;
        result.message = "state is from schema version " + std::to_string (fromVersion)
                       + ", which is newer than this build understands (version "
                       + std::to_string (toVersion) + ")";
        return result;
    }

    if (fromVersion == toVersion)
    {
        result.outcome = MigrationOutcome::upToDate;
        return result;
    }

    const auto table = migrationTable();

    for (int version = fromVersion; version < toVersion; ++version)
    {
        const auto step = std::find_if (table.begin(), table.end(),
                                        [version] (const Migration& m)
                                        { return m.fromVersion == version; });

        if (step == table.end())
        {
            result.outcome = MigrationOutcome::missingStep;
            result.message = "no migration registered from schema version "
                           + std::to_string (version) + " to " + std::to_string (version + 1);
            return result;
        }

        step->apply (values);
        ++result.stepsApplied;
    }

    result.outcome = MigrationOutcome::migrated;
    return result;
}

MigrationResult migrate (StateValues& values, int fromVersion)
{
    return migrate (values, fromVersion, kStateSchemaVersion);
}

} // namespace relic
