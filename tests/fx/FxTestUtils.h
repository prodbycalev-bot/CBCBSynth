#pragma once

// Helpers for the effect tests: build a registered effect, set its parameters by name, and render
// a signal through it in blocks.

#include "core/fx/Effect.h"
#include "core/fx/EffectFactory.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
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

/** The steady-state gain of @p effect for a sine at @p hz of peak @p amplitude, in both channels
    alike: the RMS of the output over the second half of @p seconds over that of the input. Use a
    whole number of seconds and an integer @p hz so the window holds whole cycles. */
inline float steadySineGain(Effect& effect,
                            const EffectValues& values,
                            double hz,
                            float amplitude,
                            double sampleRate = 48000.0,
                            double seconds = 1.0)
{
    const auto n = static_cast<std::size_t>(seconds * sampleRate);
    std::vector<float> left(n);
    for (std::size_t i = 0; i < n; ++i)
        left[i] = amplitude * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * hz *
                                                          static_cast<double>(i) / sampleRate));
    auto right = left;
    const auto input = left;
    render(effect, values, left, right, 256);

    const auto half = n / 2;
    double in = 0.0;
    double out = 0.0;
    for (std::size_t i = half; i < n; ++i)
    {
        in += static_cast<double>(input[i]) * static_cast<double>(input[i]);
        out += static_cast<double>(left[i]) * static_cast<double>(left[i]);
    }
    return static_cast<float>(std::sqrt(out / in));
}

/** True if @p x is a subnormal float: non-zero and smaller than the smallest normal. */
inline bool isDenormal(float x) noexcept
{
    return x != 0.0f && std::abs(x) < std::numeric_limits<float>::min();
}

} // namespace relic::test
