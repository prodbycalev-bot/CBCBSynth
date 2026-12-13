#pragma once

#include <juce_graphics/juce_graphics.h>

#include <span>

namespace relic::gui::assets
{

/** Bytes of a file embedded from resources/ (source/gui/CMakeLists.txt), by its original file
    name. Empty if no such file was embedded, which is a build error the caller asserts on. */
[[nodiscard]] std::span<const std::byte> file(const char* originalFileName) noexcept;

/** The CBCB logo, decoded once and cached by JUCE's ImageCache. */
[[nodiscard]] juce::Image logo();

} // namespace relic::gui::assets
