#include "EffectFactory.h"

#include <algorithm>
#include <array>

namespace relic
{

namespace
{

struct Table
{
    std::array<EffectFactory::Entry, EffectFactory::kMaxEffects> entries{};
    int count = 0;
};

Table& table() noexcept
{
    static Table t;
    return t;
}

} // namespace

bool EffectFactory::add(DescribeFn describe, CreateFn create) noexcept
{
    auto& t = table();

    if (describe == nullptr || create == nullptr || t.count >= kMaxEffects)
        return false;

    const auto& d = describe();

    // A descriptor with more parameters than a slot has would silently lose the rest.
    if (d.id.empty() || d.params.size() > static_cast<std::size_t>(kFxParamsPerSlot))
        return false;

    for (int i = 0; i < t.count; ++i)
    {
        if (t.entries[static_cast<std::size_t>(i)].describe().id == d.id)
            return false; // registered twice: keep the first
    }

    t.entries[static_cast<std::size_t>(t.count)] = Entry{ describe, create };
    ++t.count;

    std::sort(t.entries.begin(),
              t.entries.begin() + t.count,
              [](const Entry& a, const Entry& b) { return a.describe().id < b.describe().id; });
    return true;
}

std::span<const EffectFactory::Entry> EffectFactory::entries() noexcept
{
    const auto& t = table();
    return { t.entries.data(), static_cast<std::size_t>(t.count) };
}

const EffectDescriptor* EffectFactory::find(std::string_view id) noexcept
{
    for (const auto& entry : entries())
    {
        if (entry.describe().id == id)
            return &entry.describe();
    }

    return nullptr;
}

std::unique_ptr<Effect> EffectFactory::create(std::string_view id)
{
    for (const auto& entry : entries())
    {
        if (entry.describe().id == id)
            return entry.create();
    }

    return nullptr;
}

} // namespace relic
