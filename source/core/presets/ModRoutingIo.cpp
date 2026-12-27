#include "core/presets/ModRoutingIo.h"

#include <algorithm>
#include <array>
#include <utility>

namespace relic::modrouting
{

namespace
{

constexpr std::array<std::pair<ModCurve, const char*>, 5> kCurves{ {
    { ModCurve::Linear, "linear" },
    { ModCurve::Exponential, "exp" },
    { ModCurve::Logarithmic, "log" },
    { ModCurve::SCurve, "s" },
    { ModCurve::Step, "step" },
} };

constexpr std::array<std::pair<ModPolarity, const char*>, 3> kPolarities{ {
    { ModPolarity::Source, "source" },
    { ModPolarity::Unipolar, "uni" },
    { ModPolarity::Bipolar, "bi" },
} };

/** Floats are stored at a fixed resolution, so the text written is the text read back: a saved
    state reloads to identical bytes (the state-reproducibility test hosts run). */
constexpr double kLagResolution = 1000.0;    // 1 microsecond
constexpr double kClampResolution = 10000.0; // 0.0001 of the destination's range

double quantised(float value, double resolution)
{
    return static_cast<double>(std::llround(static_cast<double>(value) * resolution)) / resolution;
}

juce::String sourceId(ModSource source)
{
    const auto id = modSourceInfo(source).id;
    return juce::String{ id.data(), id.size() };
}

} // namespace

juce::String curveId(ModCurve curve)
{
    for (const auto& [value, id] : kCurves)
    {
        if (value == curve)
            return id;
    }

    return "linear";
}

juce::String polarityId(ModPolarity polarity)
{
    for (const auto& [value, id] : kPolarities)
    {
        if (value == polarity)
            return id;
    }

    return "source";
}

juce::var toVar(const ModRouting& routing)
{
    juce::Array<juce::var> slots;
    const ModSlotRouting defaults;

    for (int s = 0; s < kNumModSlots; ++s)
    {
        const auto& r = routing.slots[static_cast<std::size_t>(s)];

        if (r == defaults)
            continue;

        auto* object = new juce::DynamicObject{};
        object->setProperty("slot", s + 1);
        object->setProperty("source", sourceId(r.source));
        object->setProperty("via", sourceId(r.via));
        object->setProperty("dest", juce::String{ r.destination });
        object->setProperty("curve", curveId(r.curve));
        object->setProperty("steps", std::clamp(r.steps, kMinStepCount, kMaxStepCount));
        object->setProperty("polarity", polarityId(r.polarity));
        object->setProperty("lagMs", quantised(r.lagMs, kLagResolution));
        object->setProperty("min", quantised(r.clampMin, kClampResolution));
        object->setProperty("max", quantised(r.clampMax, kClampResolution));
        slots.add(juce::var{ object });
    }

    return juce::var{ slots };
}

void fromVar(const juce::var& section, ModRouting& routing, juce::StringArray& unknownSources)
{
    routing = ModRouting{};
    const auto* entries = section.getArray();

    if (entries == nullptr)
        return;

    const auto source = [&](const juce::var& value) -> ModSource
    {
        const auto id = value.toString();

        if (id.isEmpty())
            return ModSource::None;

        if (const auto found = modSourceFromId(id.toStdString()))
            return *found;

        unknownSources.addIfNotAlreadyThere(id);
        return ModSource::None;
    };

    const auto number = [](const juce::var& value, double fallback)
    { return value.isDouble() || value.isInt() || value.isInt64() ? static_cast<double>(value) : fallback; };

    for (const auto& entry : *entries)
    {
        if (!entry.isObject())
            continue;

        const auto slot = static_cast<int>(number(entry["slot"], 0.0)) - 1;

        if (slot < 0 || slot >= kNumModSlots)
            continue;

        ModSlotRouting r;
        r.source = source(entry["source"]);
        r.via = source(entry["via"]);
        r.destination = entry["dest"].toString().toStdString();

        const auto curve = entry["curve"].toString();
        for (const auto& [value, id] : kCurves)
        {
            if (curve == id)
                r.curve = value;
        }

        const auto polarity = entry["polarity"].toString();
        for (const auto& [value, id] : kPolarities)
        {
            if (polarity == id)
                r.polarity = value;
        }

        r.steps = std::clamp(static_cast<int>(number(entry["steps"], 8.0)), kMinStepCount, kMaxStepCount);
        r.lagMs = std::clamp(static_cast<float>(number(entry["lagMs"], 0.0)), 0.0f, kMaxLagMs);
        r.clampMin = std::clamp(static_cast<float>(number(entry["min"], -1.0)), -1.0f, 1.0f);
        r.clampMax = std::clamp(static_cast<float>(number(entry["max"], 1.0)), r.clampMin, 1.0f);
        routing.slots[static_cast<std::size_t>(slot)] = std::move(r);
    }
}

} // namespace relic::modrouting
