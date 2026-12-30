#include "FactoryPresets.h"

#include "core/presets/StateStore.h"

#include <RelicPresets.h>

namespace relic
{

std::vector<std::pair<juce::String, juce::String>> factoryPresetDocuments()
{
    std::vector<std::pair<juce::String, juce::String>> documents;
    documents.reserve(static_cast<std::size_t>(RelicPresets::namedResourceListSize));

    for (int i = 0; i < RelicPresets::namedResourceListSize; ++i)
    {
        int size = 0;
        const auto* data = RelicPresets::getNamedResource(RelicPresets::namedResourceList[i], size);

        if (data == nullptr || size <= 0)
            continue;

        const auto document = juce::String::fromUTF8(data, size);
        const auto engine = StateStore::readMetadata(document).engine;
        const juce::String fileName{ RelicPresets::originalFilenames[i] };

        documents.emplace_back(engine.isEmpty() ? fileName : engine + "/" + fileName, document);
    }

    return documents;
}

} // namespace relic
