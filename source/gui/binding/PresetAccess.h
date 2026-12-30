#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <vector>

namespace relic::gui
{

/** One preset as the browser lists it. */
struct PresetListing
{
    juce::String key; ///< the library's stable key
    juce::String name;
    juce::String category;
    juce::String author;
    juce::String description;
    juce::StringArray tags; ///< category, character and genre
    bool factory = false;
    bool favourite = false;
};

/** The preset library, as the GUI is allowed to see it (ARCHITECTURE.md §9, ADR-018).

    The fourth interface between the editor and the plugin, beside ParameterAccess, AudioTap and
    ModulationAccess. Loading a preset replaces parameters, routing and effects together, which
    only the plugin can do, so the GUI asks for it by key. Message thread only.
*/
class PresetAccess
{
public:
    virtual ~PresetAccess() = default;

    /** Every preset, in browser order: factory first, then user, each by category and name. */
    [[nodiscard]] virtual std::vector<PresetListing> presets() const = 0;

    /** The current preset's name; "Init" when the state names none. */
    [[nodiscard]] virtual juce::String currentName() const = 0;

    /** The current preset's key, or empty when it is not in the library. */
    [[nodiscard]] virtual juce::String currentKey() const = 0;

    /** The current preset's category, for prefilling a save. */
    [[nodiscard]] virtual juce::String currentCategory() const = 0;

    /** Loads a preset. False, with @p error set, when it cannot be loaded; nothing changes then. */
    virtual bool load(const juce::String& key, juce::String& error) = 0;

    virtual void loadInit() = 0;

    /** Saves the current sound as a user preset; it becomes the current preset. */
    virtual bool
    save(const juce::String& name, const juce::String& category, bool overwrite, juce::String& error) = 0;

    /** True when a user preset of that name would be replaced by save(). */
    [[nodiscard]] virtual bool userPresetExists(const juce::String& name) const = 0;

    virtual bool remove(const juce::String& key, juce::String& error) = 0;

    virtual void setFavourite(const juce::String& key, bool favourite) = 0;

    /** The whole current state, to put back if the user cancels a browse that auditioned others. */
    [[nodiscard]] virtual juce::MemoryBlock captureState() = 0;
    virtual void restoreState(const juce::MemoryBlock& state) = 0;

    /** Changes whenever the list, the current preset or a favourite changes. */
    [[nodiscard]] virtual std::uint64_t version() const = 0;
};

} // namespace relic::gui
