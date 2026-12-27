#pragma once

#include "Engine.h"

#include <memory>
#include <span>
#include <string_view>

namespace relic
{

/** Every registered engine.

    Registration is explicit: registerAllEngines(), generated from source/engines/engines.cmake,
    calls each engine's RELIC_REGISTER_ENGINE function (ADR-025). The list is kept ordered by
    engine id, so the parameter layout built from it is the same whatever order engines are added
    in (ARCHITECTURE.md §4.1).
*/
class EngineFactory
{
public:
    using CreateFn = std::unique_ptr<Engine> (*)();
    using DescribeFn = const EngineDescriptor& (*)() noexcept;

    struct Entry
    {
        DescribeFn describe = nullptr;
        CreateFn create = nullptr;
    };

    static constexpr int kMaxEngines = 16;

    /** Called by RELIC_REGISTER_ENGINE's function. False if full or already registered. */
    static bool add(DescribeFn describe, CreateFn create) noexcept;

    /** Registered engines, sorted by id. */
    [[nodiscard]] static std::span<const Entry> entries() noexcept;

    /** A new engine, or null if @p id is not registered. Allocates: never on the audio thread. */
    [[nodiscard]] static std::unique_ptr<Engine> create(std::string_view id);

    /** Number of registered engines. */
    [[nodiscard]] static int count() noexcept { return static_cast<int>(entries().size()); }
};

/** Registers every engine listed in source/engines/engines.cmake. Idempotent and thread-safe;
    call before using EngineFactory. Defined in the generated RegisteredEngines.cpp, which the
    relic_engines library (relic_link_engines in CMake) provides. Allocates nothing. */
void registerAllEngines() noexcept;

} // namespace relic

/** Registers an engine type. Put it in the engine's .cpp file, inside namespace relic.

    It defines `relicRegisterEngine_<Type>()`, which the generated registerAllEngines() calls. The
    generated call is `relicRegisterEngine_<Name>Engine()` for `relic_add_engine(<Name>)` in
    source/engines/engines.cmake, so the class is named `<Name>Engine` (Dream80 -> Dream80Engine).
    The type needs `static const EngineDescriptor& descriptor() noexcept` and a default
    constructor.
*/
#define RELIC_REGISTER_ENGINE(EngineType)                                        \
    void relicRegisterEngine_##EngineType();                                     \
    void relicRegisterEngine_##EngineType()                                      \
    {                                                                            \
        ::relic::EngineFactory::add(&EngineType::descriptor,                     \
                                    []() -> std::unique_ptr<::relic::Engine>     \
                                    { return std::make_unique<EngineType>(); }); \
    }
