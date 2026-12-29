#pragma once

#include "Effect.h"

#include <memory>
#include <span>
#include <string_view>

namespace relic
{

/** Every registered effect, as EngineFactory is for engines.

    Registration is explicit: registerAllEffects(), generated from source/core/fx/units/units.cmake,
    calls each unit's RELIC_REGISTER_EFFECT function (the pattern of ADR-025). The list is kept
    ordered by id, so menus and tests see the same order whatever order units are added in.
*/
class EffectFactory
{
public:
    using CreateFn = std::unique_ptr<Effect> (*)();
    using DescribeFn = const EffectDescriptor& (*)() noexcept;

    struct Entry
    {
        DescribeFn describe = nullptr;
        CreateFn create = nullptr;
    };

    static constexpr int kMaxEffects = 32;

    /** Called by RELIC_REGISTER_EFFECT's function. False if full or already registered. */
    static bool add(DescribeFn describe, CreateFn create) noexcept;

    /** Registered effects, sorted by id. */
    [[nodiscard]] static std::span<const Entry> entries() noexcept;

    /** The descriptor for @p id, or null. */
    [[nodiscard]] static const EffectDescriptor* find(std::string_view id) noexcept;

    /** A new, unprepared effect, or null if @p id is not registered. Allocates: never on the audio
        thread. */
    [[nodiscard]] static std::unique_ptr<Effect> create(std::string_view id);
};

/** Registers every effect listed in source/core/fx/units/units.cmake. Idempotent and thread-safe;
    call before using EffectFactory. Defined in the generated RegisteredEffects.cpp. */
void registerAllEffects() noexcept;

} // namespace relic

/** Registers an effect type. Put it in the unit's .cpp file, inside namespace relic.

    It defines `relicRegisterEffect_<Type>()`, which the generated registerAllEffects() calls for
    `relic_add_effect(<Name>)` as `relicRegisterEffect_<Name>Effect()`, so the class is named
    `<Name>Effect`. The type needs `static const EffectDescriptor& describe() noexcept` and a
    default constructor.
*/
#define RELIC_REGISTER_EFFECT(EffectType)                                        \
    void relicRegisterEffect_##EffectType();                                     \
    void relicRegisterEffect_##EffectType()                                      \
    {                                                                            \
        ::relic::EffectFactory::add(&EffectType::describe,                       \
                                    []() -> std::unique_ptr<::relic::Effect>     \
                                    { return std::make_unique<EffectType>(); }); \
    }
