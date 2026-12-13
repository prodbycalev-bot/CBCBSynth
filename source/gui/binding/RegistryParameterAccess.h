#pragma once

#include "ParameterAccess.h"

#include "core/params/ParameterRegistry.h"

#include <memory>
#include <vector>

namespace relic::gui
{

/** ParameterAccess straight onto a ParameterRegistry, with no host in between.

    For tools and tests only: it writes the registry's atomics directly, so a host would never see
    the change. The plugin uses HostParameterAccess instead, which goes through HostParameter and
    therefore through the host's automation and undo. Counting the gestures here is what lets the
    tests prove that every control opens and closes its gestures correctly.
*/
class RegistryParameterAccess final : public ParameterAccess
{
public:
    explicit RegistryParameterAccess(ParameterRegistry& registryToUse)
        : registry(registryToUse)
    {
        for (int i = 0; i < registry.size(); ++i)
            handles.push_back(std::make_unique<Handle>(registry, i));
    }

    [[nodiscard]] ParameterHandle* find(std::string_view id) noexcept override
    {
        const auto index = registry.indexOf(id);
        return index >= 0 ? handles[static_cast<std::size_t>(index)].get() : nullptr;
    }

    struct Handle final : ParameterHandle
    {
        Handle(ParameterRegistry& r, int i)
            : reg(r)
            , index(i)
        {
        }

        [[nodiscard]] const ParamSpec& spec() const noexcept override { return reg.spec(index); }

        [[nodiscard]] float normalised() const noexcept override { return reg.normalised(index); }

        void beginGesture() override { ++gesturesBegun; }

        void setNormalised(float value) override
        {
            ++writes;
            writesOutsideGesture += (gesturesBegun == gesturesEnded) ? 1 : 0;
            reg.setNormalised(index, value);
        }

        void endGesture() override { ++gesturesEnded; }

        ParameterRegistry& reg;
        int index;
        int gesturesBegun = 0;
        int gesturesEnded = 0;
        int writes = 0;
        int writesOutsideGesture = 0;
    };

    /** The handle for @p id, for inspecting its gesture counts. Null if there is none. */
    [[nodiscard]] Handle* handleFor(std::string_view id) noexcept
    {
        const auto index = registry.indexOf(id);
        return index >= 0 ? handles[static_cast<std::size_t>(index)].get() : nullptr;
    }

private:
    ParameterRegistry& registry;
    std::vector<std::unique_ptr<Handle>> handles;
};

} // namespace relic::gui
