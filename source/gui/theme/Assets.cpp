#include "Assets.h"

#include <RelicAssets.h>

#include <cstring>

namespace relic::gui::assets
{

std::span<const std::byte> file(const char* originalFileName) noexcept
{
    // Look up by original file name rather than by BinaryData's mangled identifier, so renaming a
    // resource is a one-line change in CMake and a compile-time-invisible change here is caught
    // by the assertion in the caller instead of becoming a wrong guess at a symbol name.
    for (int i = 0; i < RelicAssets::namedResourceListSize; ++i)
    {
        const auto* name = RelicAssets::namedResourceList[i];

        if (std::strcmp(RelicAssets::getNamedResourceOriginalFilename(name), originalFileName) != 0)
            continue;

        int size = 0;
        const auto* data = RelicAssets::getNamedResource(name, size);
        return { reinterpret_cast<const std::byte*>(data), static_cast<std::size_t>(size) };
    }

    return {};
}

juce::Image logo()
{
    const auto bytes = file("cbcb_logo_pink.png");
    jassert(!bytes.empty());
    return juce::ImageCache::getFromMemory(bytes.data(), static_cast<int>(bytes.size()));
}

} // namespace relic::gui::assets
