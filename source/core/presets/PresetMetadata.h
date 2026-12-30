#pragma once

#include <juce_core/juce_core.h>

namespace relic
{

/** What a preset file says about itself (ARCHITECTURE.md §9).

    Written as a `preset` section at the top of a preset file, ahead of the parameters. Host state
    carries it too once a preset has been loaded, so a reopened project still names the preset it
    started from. The favourite flag is not here: it lives in the user's favourites file, so a
    factory preset's file never changes when someone stars it.
*/
struct PresetMetadata
{
    juce::String name;
    juce::String author;

    /** The engine id the preset was made for (`dream80`). Empty: any engine, as Init is. */
    juce::String engine;

    /** One word for the browser's first filter: Bass, Lead, Pad, Keys, Brass, Strings, Pluck,
        Sequence, Effect, Init. Free text; these are the ones the factory bank uses. */
    juce::String category;

    /** Character and genre tags (`warm`, `bright`, `evolving`; `ambient`, `synthwave`). */
    juce::StringArray character;
    juce::StringArray genre;

    juce::String description;

    [[nodiscard]] bool empty() const noexcept { return name.isEmpty(); }

    /** Every tag: the category, then character, then genre, each once. */
    [[nodiscard]] juce::StringArray allTags() const
    {
        juce::StringArray tags;
        if (category.isNotEmpty())
            tags.add(category);
        tags.addArray(character);
        tags.addArray(genre);
        tags.removeDuplicates(true);
        return tags;
    }

    [[nodiscard]] bool operator==(const PresetMetadata&) const = default;
};

} // namespace relic
