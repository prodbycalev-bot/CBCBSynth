#pragma once

// Helpers for the effect tests: build a registered effect, set its parameters by name, and render
// a signal through it in blocks.

#include "core/fx/Effect.h"
#include "core/fx/EffectFactory.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string_view>
#include <vector>

namespace relic::test
{

/** An effect's parameter values in plain units, starting at its defaults. */
struct EffectValues
{
    const EffectDescriptor* descriptor = nullptr;
    std::vector<float> plain;

    explicit EffectValues(const EffectDescriptor& d)
        : descriptor(&d)
    {
        for (const auto& p : d.params)
            plain.push_back(p.defaultPlain);
    }

    EffectValues& set(std::string_view name, float value)
    {
        for (std::size_t i = 0; i < descriptor->params.size(); ++i)
        {
            if (descriptor->params[i].name == name)
            {
                plain[i] = value;
                return *this;
            }
        }

        FAIL("no parameter named " << name);
        return *this;
    }

    /** Every parameter at its minimum (0) or maximum (1) normalised value. */
    EffectValues& setAllNormalised(float n)
    {
        for (std::size_t i = 0; i < descriptor->params.size(); ++i)
            plain[i] = descriptor->params[i].fromNormalised(n);
        return *this;
    }
};

inline std::unique_ptr<Effect>
makeEffect(std::string_view id, double sampleRate = 48000.0, int maxBlock = 512)
{
    registerAllEffects();
    auto effect = EffectFactory::create(id);
    REQUIRE(effect != nullptr);
    effect->prepare(sampleRate, maxBlock);
    return effect;
}

/** Runs @p left and @p right through @p effect in place, in blocks of @p block samples. */
inline void render(Effect& effect,
                   const EffectValues& values,
                   std::vector<float>& left,
                   std::vector<float>& right,
                   int block = 256,
                   EffectContext context = {})
{
    const auto n = std::min(left.size(), right.size());

    for (std::size_t start = 0; start < n; start += static_cast<std::size_t>(block))
    {
        const auto count = std::min(static_cast<std::size_t>(block), n - start);
        effect.process(values.plain,
                       context,
                       std::span{ left }.subspan(start, count),
                       std::span{ right }.subspan(start, count));
    }
}

/** True if @p x is a subnormal float: non-zero and smaller than the smallest normal. */
inline bool isDenormal(float x) noexcept
{
    return x != 0.0f && std::abs(x) < std::numeric_limits<float>::min();
}

} // namespace relic::test
