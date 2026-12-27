#include "EngineFactory.h"

#include <algorithm>
#include <array>

namespace relic
{

namespace
{

struct Table
{
    std::array<EngineFactory::Entry, EngineFactory::kMaxEngines> entries{};
    int count = 0;
};

/** Function-local, so it is constructed before the first registrar uses it, whatever order the
    translation units initialise in. */
Table& table() noexcept
{
    static Table t;
    return t;
}

} // namespace

bool EngineFactory::add(DescribeFn describe, CreateFn create) noexcept
{
    auto& t = table();

    if (describe == nullptr || create == nullptr || t.count >= kMaxEngines)
        return false;

    const auto id = describe().id;

    for (int i = 0; i < t.count; ++i)
    {
        if (t.entries[static_cast<std::size_t>(i)].describe().id == id)
            return false; // registered twice: keep the first
    }

    t.entries[static_cast<std::size_t>(t.count)] = Entry{ describe, create };
    ++t.count;

    std::sort(t.entries.begin(),
              t.entries.begin() + t.count,
              [](const Entry& a, const Entry& b) { return a.describe().id < b.describe().id; });
    return true;
}

std::span<const EngineFactory::Entry> EngineFactory::entries() noexcept
{
    const auto& t = table();
    return { t.entries.data(), static_cast<std::size_t>(t.count) };
}

std::unique_ptr<Engine> EngineFactory::create(std::string_view id)
{
    for (const auto& entry : entries())
    {
        if (entry.describe().id == id)
            return entry.create();
    }

    return nullptr;
}

} // namespace relic
