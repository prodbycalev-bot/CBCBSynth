#pragma once

// What a factory patch is made of, shared by every engine's bank. See FactoryPresetTool.cpp.

#include "core/modulation/ModRouting.h"

#include <string_view>
#include <utility>
#include <vector>

namespace relic::factory
{

inline constexpr const char* kAuthor = "Relic Factory";

/** One pin of an engine's patch matrix (Engine::pinMatrix()): row, column, level. */
struct Pin
{
    int row = 0;
    int column = 0;
    float level = 1.0f;
};

/** One cell of an engine's step pattern (Engine::stepPattern(), ADR-035): lane, step, value. */
struct Step
{
    int lane = 0;
    int step = 0;
    float value = 0.0f;
};

struct Effect
{
    int slot = 0;                                           ///< 0-based rack slot
    std::string_view type;                                  ///< effect id
    float mix = 50.0f;                                      ///< percent
    std::vector<std::pair<std::string_view, float>> values; ///< by the effect's parameter names
};

struct Route
{
    ModSource source = ModSource::None;
    std::string_view destination;
    float amount = 0.0f; ///< percent of the destination's range
    ModSource via = ModSource::None;
    float lagMs = 0.0f;
    ModPolarity polarity = ModPolarity::Source;
};

struct Patch
{
    std::string_view file;
    std::string_view name;
    std::string_view engine;
    std::string_view category;
    std::vector<std::string_view> character;
    std::vector<std::string_view> genre;
    std::string_view description;
    std::vector<std::pair<std::string_view, float>> values; ///< host parameter id, plain value
    std::vector<Effect> effects;
    std::vector<Route> routes;

    /** The engine's pin matrix, for engines that have one. Written through the engine's own
        getState(), so it is byte for byte what the processor saves. */
    std::vector<Pin> pins;

    /** The cells of the engine's step pattern that differ from its default, for engines that have
        one (ADR-035). Written through the engine's getState(), like the pins. */
    std::vector<Step> steps = {};
};

struct Bank
{
    std::string_view folder;
    std::vector<Patch> patches;
};

} // namespace relic::factory
