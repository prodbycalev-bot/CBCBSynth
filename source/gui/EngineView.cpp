#include "EngineView.h"

#include <array>

namespace relic::gui
{

namespace
{

struct Entry
{
    std::string_view id;
    EngineViewRegistry::CreateFn create = nullptr;
};

std::array<Entry, EngineViewRegistry::kMaxViews>& entries() noexcept
{
    static std::array<Entry, EngineViewRegistry::kMaxViews> all{};
    return all;
}

int& count() noexcept
{
    static int n = 0;
    return n;
}

const Entry* find(std::string_view id) noexcept
{
    for (int i = 0; i < count(); ++i)
        if (entries()[static_cast<std::size_t>(i)].id == id)
            return &entries()[static_cast<std::size_t>(i)];

    return nullptr;
}

} // namespace

bool EngineViewRegistry::add(std::string_view engineId, CreateFn create) noexcept
{
    if (create == nullptr || find(engineId) != nullptr || count() >= kMaxViews)
        return false;

    entries()[static_cast<std::size_t>(count()++)] = { engineId, create };
    return true;
}

std::unique_ptr<EngineView> EngineViewRegistry::create(std::string_view engineId)
{
    const auto* entry = find(engineId);
    return entry != nullptr ? entry->create() : nullptr;
}

bool EngineViewRegistry::has(std::string_view engineId) noexcept
{
    return find(engineId) != nullptr;
}

std::vector<std::string_view> EngineViewRegistry::ids()
{
    std::vector<std::string_view> all;
    all.reserve(static_cast<std::size_t>(count()));
    for (int i = 0; i < count(); ++i)
        all.push_back(entries()[static_cast<std::size_t>(i)].id);
    return all;
}

} // namespace relic::gui
