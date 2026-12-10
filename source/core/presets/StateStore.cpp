#include "core/presets/StateStore.h"

#include "core/params/Migrations.h"

#include <relic/RelicConfig.h>

#include <cmath>

namespace relic
{

namespace
{

constexpr const char* kMagic = "RLC1";
constexpr int kWrapperVersion = 1;

constexpr const char* kKeySchemaVersion = "schemaVersion";
constexpr const char* kKeyPluginVersion = "pluginVersion";
constexpr const char* kKeyParameters = "parameters";

/** Fixed 6-decimal formatting, matching the parameter manifest, so a state file is stable and
    diffable rather than varying with locale or default precision.
*/
juce::String numberToString(double value)
{
    return juce::String(value, 6);
}

} // namespace

juce::String StateStore::save(const ParameterRegistry& registry, StateSaveOptions options)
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
        const auto plain = registry.plain(i);

        // Only what differs from the default. Comparing in plain units with a tolerance derived
        // from the range avoids writing an entry for a value that is a rounding artefact of the
        // normalised round trip.
        const auto tolerance = std::fmax(1.0e-6f, spec.range.span() * 1.0e-6f);

        if (std::fabs(plain - spec.defaultPlain) <= tolerance)
            continue;

        entries.add(indent2 + "{\"id\":" + space +
                    juce::JSON::toString(juce::String{ spec.id.data(), spec.id.size() }) + "," + space +
                    "\"value\":" + space + numberToString(static_cast<double>(plain)) + "}");
    }

    juce::String json;
    json << "{" << newline;
    json << indent1 << "\"" << kKeySchemaVersion << "\":" << space << kStateSchemaVersion << "," << newline;
    json << indent1 << "\"" << kKeyPluginVersion << "\":" << space << "\"" << kVersionString << "\","
         << newline;
    json << indent1 << "\"" << kKeyParameters << "\":" << space << "[" << newline;
    json << entries.joinIntoString("," + newline) << newline;
    json << indent1 << "]" << newline;
    json << "}" << newline;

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

    for (const auto& entry : *parameterArray)
    {
        if (!entry.isObject())
            continue;

        const auto id = entry["id"].toString();

        if (id.isEmpty())
            continue;

        values.set(id.toStdString(), static_cast<double>(entry["value"]));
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

        registry.setPlain(index, static_cast<float>(entry.value));
        ++result.applied;
    }

    result.ok = true;
    return result;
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
