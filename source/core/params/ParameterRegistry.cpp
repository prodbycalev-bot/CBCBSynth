#include "ParameterRegistry.h"

#include "../util/RtGuard.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

namespace relic
{

namespace
{
/** Fixed-format number for the manifest. "%.6f" everywhere, so the file is stable across
    platforms and a diff shows an actual change rather than a formatting difference.
*/
std::string manifestNumber(float value)
{
    char buffer[64]{};
    // Fixed format into a fixed buffer: truncation is impossible for a float, and there is
    // no recovery to attempt if it were, so the count is deliberately discarded.
    (void)std::snprintf(buffer, sizeof(buffer), "%.6f", static_cast<double>(value));
    return buffer;
}

const char* typeName(ParamType type) noexcept
{
    switch (type)
    {
    case ParamType::Float: return "float";
    case ParamType::Int: return "int";
    case ParamType::Choice: return "choice";
    case ParamType::Bool: return "bool";
    }

    return "float";
}

const char* unitName(ParamUnit unit) noexcept
{
    switch (unit)
    {
    case ParamUnit::None: return "none";
    case ParamUnit::Hertz: return "hz";
    case ParamUnit::Semitones: return "semitones";
    case ParamUnit::Cents: return "cents";
    case ParamUnit::Seconds: return "seconds";
    case ParamUnit::Milliseconds: return "milliseconds";
    case ParamUnit::Decibels: return "decibels";
    case ParamUnit::Percent: return "percent";
    case ParamUnit::Ratio: return "ratio";
    case ParamUnit::Beats: return "beats";
    }

    return "none";
}
} // namespace

void ParameterRegistry::add(std::span<const ParamSpec> newSpecs)
{
    assert(!finalised && "parameters cannot be added after finalise()");

    specList.reserve(specList.size() + newSpecs.size());

    for (const auto& spec : newSpecs)
        specList.push_back(spec);
}

void ParameterRegistry::add(const ParamSpec& spec)
{
    assert(!finalised && "parameters cannot be added after finalise()");
    specList.push_back(spec);
}

std::string ParameterRegistry::finalise()
{
    assert(!finalised && "finalise() called twice");

    // Validate before freezing anything, so a bad spec table is reported rather than half-applied.
    for (std::size_t i = 0; i < specList.size(); ++i)
    {
        const auto& spec = specList[i];

        if (spec.id.empty())
            return "parameter at index " + std::to_string(i) + " has an empty id";

        if (spec.range.span() <= 0.0f)
            return std::string{ spec.id } + ": range max must be greater than min";

        const auto snappedDefault = spec.range.snap(spec.defaultPlain);

        if (std::fabs(snappedDefault - spec.defaultPlain) > 1.0e-4f)
            return std::string{ spec.id } + ": default " + manifestNumber(spec.defaultPlain) +
                   " is outside its range or off its interval";

        if (spec.versionHint < 1)
            return std::string{ spec.id } + ": versionHint must be at least 1";

        // An equal-ratio ramp is undefined through zero. The smoother falls back to a linear ramp
        // if it meets one, but a spec that allows it is a mistake worth refusing at startup.
        if (spec.smoothing == SmoothMode::SampleGeometric && spec.range.minValue <= 0.0f)
            return std::string{ spec.id } + ": geometric smoothing needs a range above zero";

        if (spec.type == ParamType::Choice && spec.choices.empty())
            return std::string{ spec.id } + ": Choice parameter has no choices";

        if (spec.type == ParamType::Choice &&
            spec.choices.size() != static_cast<std::size_t>(spec.range.numSteps()))
        {
            return std::string{ spec.id } + ": has " + std::to_string(spec.choices.size()) + " choices but " +
                   std::to_string(spec.range.numSteps()) + " range steps";
        }
    }

    sortedIds.clear();
    sortedIds.reserve(specList.size());

    for (int i = 0; i < static_cast<int>(specList.size()); ++i)
        sortedIds.push_back({ specList[static_cast<std::size_t>(i)].id, i });

    std::sort(
        sortedIds.begin(), sortedIds.end(), [](const IdEntry& a, const IdEntry& b) { return a.id < b.id; });

    const auto duplicate = std::adjacent_find(
        sortedIds.begin(), sortedIds.end(), [](const IdEntry& a, const IdEntry& b) { return a.id == b.id; });

    if (duplicate != sortedIds.end())
        return "duplicate parameter id: " + std::string{ duplicate->id };

    // One allocation for every value, never resized again.
    values = std::make_unique<std::atomic<float>[]>(specList.size());
    finalised = true;
    resetToDefaults();

    return {};
}

const ParamSpec& ParameterRegistry::spec(int index) const noexcept
{
    assert(index >= 0 && index < size());
    return specList[static_cast<std::size_t>(index)];
}

int ParameterRegistry::indexOf(std::string_view id) const noexcept
{
    assert(finalised && "indexOf() before finalise()");

    const auto it =
        std::lower_bound(sortedIds.begin(),
                         sortedIds.end(),
                         id,
                         [](const IdEntry& entry, std::string_view target) { return entry.id < target; });

    if (it == sortedIds.end() || it->id != id)
        return -1;

    return it->index;
}

float ParameterRegistry::normalised(int index) const noexcept
{
    assert(finalised && index >= 0 && index < size());
    return values[static_cast<std::size_t>(index)].load(std::memory_order_relaxed);
}

void ParameterRegistry::setNormalised(int index, float value) noexcept
{
    assert(finalised && index >= 0 && index < size());

    const auto clamped = std::clamp(value, 0.0f, 1.0f);
    values[static_cast<std::size_t>(index)].store(clamped, std::memory_order_relaxed);
}

float ParameterRegistry::plain(int index) const noexcept
{
    return spec(index).range.fromNormalised(normalised(index));
}

void ParameterRegistry::setPlain(int index, float value) noexcept
{
    setNormalised(index, spec(index).range.toNormalised(value));
}

std::atomic<float>* ParameterRegistry::valuePointer(int index) noexcept
{
    assert(finalised && index >= 0 && index < size());
    return &values[static_cast<std::size_t>(index)];
}

void ParameterRegistry::resetToDefaults() noexcept
{
    assert(finalised);

    for (int i = 0; i < size(); ++i)
        values[static_cast<std::size_t>(i)].store(specList[static_cast<std::size_t>(i)].defaultNormalised(),
                                                  std::memory_order_relaxed);
}

std::string ParameterRegistry::toManifestJson() const
{
    assert(finalised && "toManifestJson() before finalise()");

    std::string json;
    json.reserve(specList.size() * 220 + 128);

    json += "{\n";
    json += "  \"manifestVersion\": 1,\n";
    json += "  \"parameterCount\": " + std::to_string(specList.size()) + ",\n";
    json += "  \"parameters\": [\n";

    // Sorted by id, not by index: the file is for spotting changes to the contract, and sorting by
    // id means adding a parameter produces a one-line diff instead of renumbering everything.
    for (std::size_t i = 0; i < sortedIds.size(); ++i)
    {
        const auto& entry = sortedIds[i];
        const auto& s = specList[static_cast<std::size_t>(entry.index)];

        json += R"(    { "id": ")";
        json += s.id;
        json += R"(", "type": ")";
        json += typeName(s.type);
        json += R"(", "unit": ")";
        json += unitName(s.unit);
        json += R"(", "min": )";
        json += manifestNumber(s.range.minValue);
        json += ", \"max\": ";
        json += manifestNumber(s.range.maxValue);
        json += ", \"skew\": ";
        json += manifestNumber(s.range.skew);
        json += ", \"interval\": ";
        json += manifestNumber(s.range.interval);
        json += ", \"default\": ";
        json += manifestNumber(s.defaultPlain);
        json += ", \"steps\": ";
        json += std::to_string(s.range.numSteps());
        json += ", \"automatable\": ";
        json += s.automatable ? "true" : "false";
        json += ", \"modDestination\": ";
        json += s.isModDestination ? "true" : "false";
        json += ", \"versionHint\": ";
        json += std::to_string(s.versionHint);
        json += " }";

        if (i + 1 < sortedIds.size())
            json += ',';

        json += '\n';
    }

    json += "  ]\n";
    json += "}\n";

    return json;
}

} // namespace relic
