#pragma once

#include "PresetMetadata.h"

#include <juce_core/juce_core.h>

#include <vector>

namespace relic
{

/** One preset the browser can list. */
struct PresetEntry
{
    /** Stable identity: `factory:<file name>` or `user:<path under the user folder>`. Favourites
        are stored by key, so they survive a rescan and a factory bank that grows. */
    juce::String key;

    PresetMetadata metadata;
    bool factory = false;

    /** The user preset's file. Empty for a factory preset, which lives in the binary. */
    juce::File file;
};

/** What the browser shows: every condition here must hold. */
struct PresetFilter
{
    /** Words that must each appear, case ignored, in the name, author, description or a tag. */
    juce::String text;

    /** A tag that must be among the preset's category, character or genre tags. Empty: any. */
    juce::String tag;

    bool favouritesOnly = false;

    enum class Source
    {
        all,
        factory,
        user
    };
    Source source = Source::all;

    /** Engine id the preset must be for; presets with no engine (Init) match any. Empty: any. */
    juce::String engine;
};

/** The factory bank and the user's preset folder (ARCHITECTURE.md §9). Message thread only: it
 *  reads and writes files.
 *
 *  Factory presets come in as text (the plugin embeds them, so a bundle cannot lose them) and are
 *  read-only. User presets are `.json` files under one folder, its subfolders included, found by
 *  rescan(). Favourites are a list of keys in `favourites.json` beside the user presets, so
 *  starring a factory preset changes no preset file.
 *
 *  Entries are sorted factory first, then user, each by category and then name, case ignored:
 *  the order the browser lists them in and previous/next steps through.
 */
class PresetLibrary
{
public:
    /** Replaces the factory bank: (file name, document) pairs. Documents that are not presets
        (no name in their `preset` section) are skipped and counted in skippedFiles(). */
    void setFactory(const std::vector<std::pair<juce::String, juce::String>>& presets);

    /** Where user presets and the favourites file live. Created on first save if missing. Rescans. */
    void setUserFolder(const juce::File& folder);

    [[nodiscard]] const juce::File& userFolder() const noexcept { return userRoot; }

    /** Reads the user folder again, and the favourites file. */
    void rescan();

    [[nodiscard]] const std::vector<PresetEntry>& entries() const noexcept { return list; }

    /** Index into entries() of the entry with @p key, or -1. */
    [[nodiscard]] int indexOf(const juce::String& key) const;

    /** Indices into entries() that pass @p filter, in entries() order. */
    [[nodiscard]] std::vector<int> filter(const PresetFilter& filter) const;

    /** Every tag any entry has, sorted, case ignored, each once. */
    [[nodiscard]] juce::StringArray allTags() const;

    /** The preset's document: the embedded text, or the file's contents. Empty if a user file
        has gone since the last scan. */
    [[nodiscard]] juce::String document(int index) const;

    [[nodiscard]] bool isFavourite(const juce::String& key) const;

    /** Stars or unstars @p key and writes the favourites file. */
    juce::Result setFavourite(const juce::String& key, bool favourite);

    /** Writes @p document as a user preset named @p name: `<user folder>/<name>.json`, the name
        made safe for a file system. Replaces a user preset of the same file name only when
        @p overwrite is true. Rescans; @p key receives the new entry's key. */
    juce::Result
    saveUser(const juce::String& name, const juce::String& document, bool overwrite, juce::String& key);

    /** Deletes a user preset's file. Factory presets cannot be deleted. Rescans. */
    juce::Result removeUser(const juce::String& key);

    /** The file name saveUser would use for @p name. */
    [[nodiscard]] static juce::String fileNameFor(const juce::String& name);

    /** Factory documents, or user files, that could not be read as presets at the last scan. */
    [[nodiscard]] const juce::StringArray& skippedFiles() const noexcept { return skipped; }

private:
    void rebuild();
    void readFavourites();
    [[nodiscard]] juce::Result writeFavourites() const;
    [[nodiscard]] juce::File favouritesFile() const;

    std::vector<std::pair<juce::String, juce::String>> factoryDocuments;
    juce::File userRoot;
    std::vector<PresetEntry> list;
    juce::StringArray favourites;
    juce::StringArray skipped;
};

} // namespace relic
