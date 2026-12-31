#include "core/presets/StateStore.h"

#include "core/presets/ModRoutingIo.h"

#include "core/params/Migrations.h"

#include <relic/RelicConfig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <utility>

namespace relic
{

namespace
{

constexpr const char* kMagic = "RLC1";
constexpr int kWrapperVersion = 1;

constexpr const char* kKeySchemaVersion = "schemaVersion";
constexpr const char* kKeyPluginVersion = "pluginVersion";
constexpr const char* kKeyParameters = "parameters";
constexpr const char* kKeyModulation = "modulation";
constexpr const char* kKeyFx = "fx";
constexpr const char* kKeyValue = "value";
constexpr const char* kKeyExactNormalised = "n";
constexpr const char* kKeyPreset = "preset";
constexpr const char* kKeyActiveEngine = "activeEngine";
constexpr const char* kKeyEngineState = "engineState";
constexpr const char* kKeyEngineStateVersion = "version";
constexpr const char* kKeyEngineStateBody = "state";

// The preset section's keys, in the order they are written.
constexpr const char* kKeyName = "name";
constexpr const char* kKeyAuthor = "author";
constexpr const char* kKeyEngine = "engine";
constexpr const char* kKeyCategory = "category";
constexpr const char* kKeyCharacter = "character";
constexpr const char* kKeyGenre = "genre";
constexpr const char* kKeyDescription = "description";

juce::String stringList(const juce::StringArray& items)
{
    juce::Array<juce::var> list;
    for (const auto& item : items)
        list.add(item);
    return juce::JSON::toString(juce::var{ list }, true);
}

juce::StringArray readStringList(const juce::var& value)
{
    juce::StringArray items;
    if (const auto* list = value.getArray(); list != nullptr)
        for (const auto& item : *list)
            if (item.isString() && item.toString().isNotEmpty())
                items.add(item.toString());
    return items;
}

PresetMetadata metadataFrom(const juce::var& section)
{
    PresetMetadata m;
    if (!section.isObject())
        return m;
    m.name = section[kKeyName].toString();
    m.author = section[kKeyAuthor].toString();
    m.engine = section[kKeyEngine].toString();
    m.category = section[kKeyCategory].toString();
    m.character = readStringList(section[kKeyCharacter]);
    m.genre = readStringList(section[kKeyGenre]);
    m.description = section[kKeyDescription].toString();
    return m;
}

/** Fixed 6-decimal formatting, matching the parameter manifest, so a state file is stable and
    diffable rather than varying with locale or default precision.
*/
juce::String numberToString(double value)
{
    return { value, 6 };
}

/** A normalised value as text that parses back to exactly the same float. Nine significant digits
    identify any float; seventeen identify the double it widens to, and so the float exactly, if
    parsing through double ever rounds the shorter form to a neighbour. */
juce::String exactNormalisedText(float normalised)
{
    std::array<char, 40> buffer{};

    for (const auto digits : { 9, 17 })
    {
        // At most 24 characters ("-1.2345678901234567e-38"), well inside the buffer.
        if (std::snprintf(buffer.data(), buffer.size(), "%.*g", digits, static_cast<double>(normalised)) <= 0)
            continue;

        const juce::String text{ buffer.data() };

        // Bitwise equality is the point: the text must reload to this very float.
        if (std::equal_to<float>{}(static_cast<float>(text.getDoubleValue()), normalised))
            return text;
    }

    return juce::String{ buffer.data() };
}

/** Steps stableValueText() takes at most. In practice it settles in one or two; the cap only bounds
    the work for a range whose round trip never settles. */
constexpr int kMaxStableSteps = 8;

/** What a load does with a stored number: parse it, set it in plain units, read it back. Mirrors
    StateStore::load and ParameterRegistry::setPlain exactly, clamp included. */
float reloadedPlain(const ParamRange& range, const juce::String& text)
{
    const auto parsed = static_cast<float>(text.getDoubleValue());
    return range.fromNormalised(std::clamp(range.toNormalised(parsed), 0.0f, 1.0f));
}

/** The text to store for a value: one that a load followed by a save writes back unchanged.

    The registry holds normalised values and the state stores plain units, so a load converts
    through the range and a save converts back. In float that round trip is not exact for a skewed
    or wide range (20 Hz to 20 kHz has a step of 0.002 Hz near the top), and with six decimals the
    error shows in the text: the second save differed from the first, which a host reads as a
    changed project and clap-validator's state-reproducibility-binary test fails. Repeating
    "format, reload" until the text stops changing gives a text that is its own reload. If it
    cycles instead, the smallest value in the cycle is chosen, which any member of the cycle also
    reaches, so the result is the same however it is entered. */
juce::String stableValueText(const ParamRange& range, float plain)
{
    std::array<juce::String, kMaxStableSteps + 1> seen;
    seen[0] = numberToString(static_cast<double>(plain));

    for (int step = 1; step <= kMaxStableSteps; ++step)
    {
        auto next = numberToString(
            static_cast<double>(reloadedPlain(range, seen[static_cast<std::size_t>(step - 1)])));

        for (int earlier = 0; earlier < step; ++earlier)
        {
            if (seen[static_cast<std::size_t>(earlier)] != next)
                continue;

            if (earlier == step - 1)
                return next; // settled

            // A cycle from `earlier` to `step - 1`: take its smallest value.
            auto smallest = seen[static_cast<std::size_t>(earlier)];

            for (int k = earlier + 1; k < step; ++k)
            {
                const auto& candidate = seen[static_cast<std::size_t>(k)];

                if (candidate.getDoubleValue() < smallest.getDoubleValue())
                    smallest = candidate;
            }

            return smallest;
        }

        seen[static_cast<std::size_t>(step)] = std::move(next);
    }

    return seen[kMaxStableSteps];
}

} // namespace

juce::String StateStore::save(const ParameterRegistry& registry, const StateSaveOptions& options)
{
    jassert(registry.isFinalised());

    const juce::String newline = options.pretty ? "\n" : "";
    const juce::String indent1 = options.pretty ? "  " : "";
    const juce::String indent2 = options.pretty ? "    " : "";
    const juce::String space = options.pretty ? " " : "";

    juce::StringArray entries;

    for (int i = 0; i < registry.size(); ++i)
    {
        const auto& spec = registry.spec(i);
        const auto text = stableValueText(spec.range, registry.plain(i));
        const auto idText = juce::JSON::toString(juce::String{ spec.id.data(), spec.id.size() });

        if (options.exactValues)
        {
            // Every value that is not exactly the default, which is what a load restores for an
            // absent entry: nothing is lost to a tolerance.
            const auto exact = exactNormalisedText(registry.normalised(i));

            if (exact == exactNormalisedText(spec.defaultNormalised()))
                continue;

            entries.add(indent2 + "{\"id\":" + space + idText + "," + space + "\"" + kKeyValue +
                        "\":" + space + text + "," + space + "\"" + kKeyExactNormalised + "\":" + space +
                        exact + "}");
            continue;
        }

        // Only what differs from the default. Comparing in plain units with a tolerance derived
        // from the range avoids writing an entry for a value that is a rounding artefact of the
        // normalised round trip. The comparison uses the stored text's value, so a reloaded
        // state makes the same decision as the original.
        const auto tolerance = std::fmax(1.0e-6f, spec.range.span() * 1.0e-6f);

        if (std::fabs(static_cast<float>(text.getDoubleValue()) - spec.defaultPlain) <= tolerance)
            continue;

        entries.add(indent2 + "{\"id\":" + space + idText + "," + space + "\"" + kKeyValue + "\":" + space +
                    text + "}");
    }

    juce::String json;
    json << "{" << newline;
    json << indent1 << "\"" << kKeySchemaVersion << "\":" << space << kStateSchemaVersion << "," << newline;
    json << indent1 << "\"" << kKeyPluginVersion << "\":" << space << "\"" << kVersionString << "\","
         << newline;

    if (options.activeEngine.isNotEmpty())
        json << indent1 << "\"" << kKeyActiveEngine << "\":" << space
             << juce::JSON::toString(options.activeEngine) << "," << newline;

    if (options.metadata != nullptr && !options.metadata->empty())
    {
        // One key a line, in a fixed order, so a preset file diffs cleanly.
        const auto& m = *options.metadata;
        const auto text = [](const juce::String& s) { return juce::JSON::toString(s); };
        juce::StringArray lines;
        lines.add(indent2 + "\"" + kKeyName + "\":" + space + text(m.name));
        lines.add(indent2 + "\"" + kKeyAuthor + "\":" + space + text(m.author));
        lines.add(indent2 + "\"" + kKeyEngine + "\":" + space + text(m.engine));
        lines.add(indent2 + "\"" + kKeyCategory + "\":" + space + text(m.category));
        lines.add(indent2 + "\"" + kKeyCharacter + "\":" + space + stringList(m.character));
        lines.add(indent2 + "\"" + kKeyGenre + "\":" + space + stringList(m.genre));
        lines.add(indent2 + "\"" + kKeyDescription + "\":" + space + text(m.description));

        json << indent1 << "\"" << kKeyPreset << "\":" << space << "{" << newline;
        json << lines.joinIntoString("," + newline) << newline;
        json << indent1 << "}," << newline;
    }
    json << indent1 << "\"" << kKeyParameters << "\":" << space << "[" << newline;
    json << entries.joinIntoString("," + newline) << newline;
    json << indent1 << "]";

    if (options.modRouting != nullptr)
    {
        const auto section = modrouting::toVar(*options.modRouting);

        if (const auto* slots = section.getArray(); slots != nullptr && !slots->isEmpty())
        {
            juce::StringArray lines;

            for (const auto& slot : *slots)
                lines.add(indent2 + juce::JSON::toString(slot, true));

            json << "," << newline;
            json << indent1 << "\"" << kKeyModulation << "\":" << space << "[" << newline;
            json << lines.joinIntoString("," + newline) << newline;
            json << indent1 << "]";
        }
    }

    if (!options.fxSlots.isEmpty())
    {
        juce::Array<juce::var> slots;

        for (const auto& type : options.fxSlots)
            slots.add(type);

        json << "," << newline;
        json << indent1 << "\"" << kKeyFx << "\":" << space << juce::JSON::toString(juce::var{ slots }, true);
    }

    if (!options.engineStates.empty())
    {
        // One engine a line, each a compact object, so a preset file stays readable.
        juce::StringArray lines;

        for (const auto& entry : options.engineStates)
        {
            auto* object =
                new juce::DynamicObject(); // NOLINT(cppcoreguidelines-owning-memory): owned by the var
            object->setProperty(kKeyEngineStateVersion, entry.version);
            object->setProperty(kKeyEngineStateBody, entry.state);
            lines.add(indent2 + juce::JSON::toString(entry.engineId) + ":" + space +
                      juce::JSON::toString(juce::var{ object }, true));
        }

        json << "," << newline;
        json << indent1 << "\"" << kKeyEngineState << "\":" << space << "{" << newline;
        json << lines.joinIntoString("," + newline) << newline;
        json << indent1 << "}";
    }

    json << newline << "}" << newline;

    return json;
}

StateLoadResult StateStore::load(ParameterRegistry& registry, const juce::String& json)
{
    jassert(registry.isFinalised());

    StateLoadResult result;

    juce::var parsed;

    if (juce::JSON::parse(json, parsed).failed() || !parsed.isObject())
    {
        result.error = "state is not a JSON object";
        return result;
    }

    const auto schemaVersion = static_cast<int>(parsed[kKeySchemaVersion]);

    if (schemaVersion <= 0)
    {
        result.error = "state has no usable " + juce::String{ kKeySchemaVersion };
        return result;
    }

    const auto* parameterArray = parsed[kKeyParameters].getArray();

    if (parameterArray == nullptr)
    {
        result.error = "state has no " + juce::String{ kKeyParameters } + " array";
        return result;
    }

    // Collect first, migrate, then apply — so a state that cannot be migrated leaves the registry
    // exactly as it was rather than half-updated.
    StateValues values;

    // Exact normalised values, trusted only from a state at the current schema version: a migration
    // may rewrite a value, and then only the migrated plain value is right.
    std::map<std::string, float, std::less<>> exact;
    const auto exactIsCurrent = schemaVersion == kStateSchemaVersion;

    for (const auto& entry : *parameterArray)
    {
        if (!entry.isObject())
            continue;

        const auto id = entry["id"].toString();

        if (id.isEmpty())
            continue;

        values.set(id.toStdString(), static_cast<double>(entry[kKeyValue]));

        if (exactIsCurrent && entry.hasProperty(kKeyExactNormalised))
            exact[id.toStdString()] = static_cast<float>(static_cast<double>(entry[kKeyExactNormalised]));
    }

    const auto migration = migrate(values, schemaVersion);

    if (!migration.ok())
    {
        result.error = juce::String{ migration.message };
        return result;
    }

    // Absent parameters go back to their defaults: a loaded state is a complete description of the
    // plugin, not a patch over whatever was there before.
    registry.resetToDefaults();

    for (const auto& entry : values.all())
    {
        const auto index = registry.indexOf(entry.id);

        if (index < 0)
        {
            result.unknownIds.add(juce::String{ entry.id });
            continue;
        }

        if (const auto found = exact.find(entry.id); found != exact.end())
            registry.setNormalised(index, std::clamp(found->second, 0.0f, 1.0f));
        else
            registry.setPlain(index, static_cast<float>(entry.value));

        ++result.applied;
    }

    modrouting::fromVar(parsed[kKeyModulation], result.modRouting, result.unknownModSources);

    if (const auto* slots = parsed[kKeyFx].getArray(); slots != nullptr)
    {
        for (const auto& slot : *slots)
            result.fxSlots.add(slot.isString() ? slot.toString() : juce::String{});
    }

    result.metadata = metadataFrom(parsed[kKeyPreset]);
    result.activeEngine = parsed[kKeyActiveEngine].toString();

    if (const auto* engines = parsed[kKeyEngineState].getDynamicObject(); engines != nullptr)
    {
        for (const auto& property : engines->getProperties())
        {
            const auto& entry = property.value;

            if (!entry.isObject())
                continue;

            result.engineStates.push_back(StateSaveOptions::EngineState{
                property.name.toString(),
                static_cast<int>(entry[kKeyEngineStateVersion]),
                entry[kKeyEngineStateBody],
            });
        }
    }

    result.ok = true;
    return result;
}

PresetMetadata StateStore::readMetadata(const juce::String& json)
{
    juce::var parsed;
    if (juce::JSON::parse(json, parsed).failed() || !parsed.isObject())
        return {};
    return metadataFrom(parsed[kKeyPreset]);
}

juce::String StateStore::readPluginVersion(const juce::String& json)
{
    juce::var parsed;
    if (juce::JSON::parse(json, parsed).failed() || !parsed.isObject())
        return {};
    return parsed[kKeyPluginVersion].toString();
}

void StateStore::writeToBlock(const juce::String& json, juce::MemoryBlock& destination)
{
    destination.reset();

    // The header stream must be destroyed before the payload stream is created. A
    // MemoryOutputStream resizes the block to its own write position when it flushes, and it
    // flushes on destruction — so a header stream still in scope would, on leaving this function,
    // destruct after the payload stream and truncate the block back to these 8 bytes. That lost
    // the entire payload while still producing a blob with a valid magic word, so it read back as
    // empty rather than as corrupt.
    {
        juce::MemoryOutputStream header{ destination, false };
        header.write(kMagic, 4);
        header.writeInt(kWrapperVersion);
    }

    juce::MemoryOutputStream compressed{ destination, true };
    juce::GZIPCompressorOutputStream deflate{ compressed, 9 };

    // getNumBytesAsUTF8 rather than strlen: it is the length JUCE already knows, and it does not
    // stop at an embedded null.
    deflate.write(json.toRawUTF8(), json.getNumBytesAsUTF8());
    deflate.flush();
}

juce::String StateStore::readFromBlock(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return {};

    const auto* bytes = static_cast<const char*>(data);

    if (sizeInBytes >= 8 && std::memcmp(bytes, kMagic, 4) == 0)
    {
        juce::MemoryInputStream input{ bytes + 4, static_cast<std::size_t>(sizeInBytes - 4), false };
        const auto wrapperVersion = input.readInt();

        if (wrapperVersion != kWrapperVersion)
            return {}; // a newer wrapper: refuse rather than mis-parse the payload

        juce::GZIPDecompressorInputStream inflate{ input };
        return inflate.readEntireStreamAsString();
    }

    // No magic word: treat it as a bare JSON document. Useful during development, and tolerant of
    // anything that wrote plain JSON into the host's state slot.
    if (bytes[0] == '{')
        return juce::String::fromUTF8(bytes, sizeInBytes);

    return {};
}

} // namespace relic
