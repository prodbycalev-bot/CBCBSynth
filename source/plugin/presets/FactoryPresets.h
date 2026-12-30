#pragma once

#include <juce_core/juce_core.h>

#include <utility>
#include <vector>

namespace relic
{

/** The embedded factory bank as (name, document) pairs for PresetLibrary::setFactory. The name is
    `<engine>/<file name>`, from each preset's own `engine` field, so two engines' banks can use the
    same file names without their keys colliding. */
[[nodiscard]] std::vector<std::pair<juce::String, juce::String>> factoryPresetDocuments();

} // namespace relic
