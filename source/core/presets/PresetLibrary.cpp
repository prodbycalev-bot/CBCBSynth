#include "PresetLibrary.h"

#include "StateStore.h"

#include <algorithm>

namespace relic
{

namespace
{

constexpr const char* kFavouritesFileName = "favourites.json";
constexpr const char* kFactoryPrefix = "factory:";
constexpr const char* kUserPrefix = "user:";

/** Line endings for every file the library writes. juce::File::replaceWithText defaults to
    "\r\n" on every platform, which would make a saved preset differ from its document. */
constexpr const char* kLineEnding = "\n";

/** Longest file name saveUser writes, before `.json`: well inside every file system's limit. */
constexpr int kMaxFileNameLength = 80;

bool lessForBrowser(const PresetEntry& a, const PresetEntry& b)
{
    if (a.factory != b.factory)
        return a.factory;

    if (const auto c = a.metadata.category.compareIgnoreCase(b.metadata.category); c != 0)
        return c < 0;

    if (const auto c = a.metadata.name.compareIgnoreCase(b.metadata.name); c != 0)
        return c < 0;

    return a.key < b.key; // a stable order for two presets of the same name
}

bool containsWord(const PresetEntry& e, const juce::String& word)
{
    const auto& m = e.metadata;

    if (m.name.containsIgnoreCase(word) || m.author.containsIgnoreCase(word) ||
        m.description.containsIgnoreCase(word))
        return true;

    const auto tags = m.allTags();
    return std::ranges::any_of(tags,
                               [&word](const juce::String& tag) { return tag.containsIgnoreCase(word); });
}

} // namespace

void PresetLibrary::setFactory(const std::vector<std::pair<juce::String, juce::String>>& presets)
{
    factoryDocuments = presets;
    rebuild();
}

void PresetLibrary::setUserFolder(const juce::File& folder)
{
    userRoot = folder;
    rescan();
}

void PresetLibrary::rescan()
{
    readFavourites();
    rebuild();
}

void PresetLibrary::rebuild()
{
    list.clear();
    skipped.clear();

    for (const auto& [fileName, document] : factoryDocuments)
    {
        PresetEntry entry;
        entry.metadata = StateStore::readMetadata(document);

        if (entry.metadata.empty())
        {
            skipped.add(fileName);
            continue;
        }

        entry.key = kFactoryPrefix + fileName;
        entry.factory = true;
        list.push_back(std::move(entry));
    }

    if (userRoot.isDirectory())
    {
        for (const auto& found :
             juce::RangedDirectoryIterator(userRoot, true, "*.json", juce::File::findFiles))
        {
            const auto& file = found.getFile();

            if (file.getFileName() == kFavouritesFileName && file.getParentDirectory() == userRoot)
                continue;

            PresetEntry entry;
            entry.metadata = StateStore::readMetadata(file.loadFileAsString());

            if (entry.metadata.empty())
            {
                skipped.add(file.getRelativePathFrom(userRoot));
                continue;
            }

            // Forward slashes on every platform, so a favourite saved on one machine matches on
            // another.
            entry.key = kUserPrefix + file.getRelativePathFrom(userRoot).replaceCharacter('\\', '/');
            entry.file = file;
            list.push_back(std::move(entry));
        }
    }

    std::sort(list.begin(), list.end(), lessForBrowser);
}

int PresetLibrary::indexOf(const juce::String& key) const
{
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i].key == key)
            return static_cast<int>(i);

    return -1;
}

std::vector<int> PresetLibrary::filter(const PresetFilter& f) const
{
    juce::StringArray words;
    words.addTokens(f.text, " \t", "\"");
    words.removeEmptyStrings();

    std::vector<int> indices;

    for (std::size_t i = 0; i < list.size(); ++i)
    {
        const auto& e = list[i];

        if (f.source == PresetFilter::Source::factory && !e.factory)
            continue;
        if (f.source == PresetFilter::Source::user && e.factory)
            continue;
        if (f.favouritesOnly && !isFavourite(e.key))
            continue;
        if (f.engine.isNotEmpty() && e.metadata.engine.isNotEmpty() && e.metadata.engine != f.engine)
            continue;
        if (f.tag.isNotEmpty() && !e.metadata.allTags().contains(f.tag, true))
            continue;

        const auto matchesAll = std::all_of(
            words.begin(), words.end(), [&e](const juce::String& w) { return containsWord(e, w); });

        if (matchesAll)
            indices.push_back(static_cast<int>(i));
    }

    return indices;
}

juce::StringArray PresetLibrary::allTags() const
{
    juce::StringArray tags;

    for (const auto& e : list)
        tags.addArray(e.metadata.allTags());

    tags.removeDuplicates(true);
    tags.sortNatural();
    return tags;
}

juce::String PresetLibrary::document(int index) const
{
    if (index < 0 || index >= static_cast<int>(list.size()))
        return {};

    const auto& e = list[static_cast<std::size_t>(index)];

    if (!e.factory)
        return e.file.existsAsFile() ? e.file.loadFileAsString() : juce::String{};

    const auto fileName = e.key.fromFirstOccurrenceOf(kFactoryPrefix, false, false);

    for (const auto& [name, document] : factoryDocuments)
        if (name == fileName)
            return document;

    return {};
}

bool PresetLibrary::isFavourite(const juce::String& key) const
{
    return favourites.contains(key);
}

juce::Result PresetLibrary::setFavourite(const juce::String& key, bool favourite)
{
    if (favourite)
        favourites.addIfNotAlreadyThere(key);
    else
        favourites.removeString(key);

    return writeFavourites();
}

juce::File PresetLibrary::favouritesFile() const
{
    return userRoot.getChildFile(kFavouritesFileName);
}

void PresetLibrary::readFavourites()
{
    favourites.clear();

    if (userRoot == juce::File{})
        return;

    juce::var parsed;
    if (juce::JSON::parse(favouritesFile().loadFileAsString(), parsed).failed())
        return;

    if (const auto* keys = parsed["favourites"].getArray(); keys != nullptr)
        for (const auto& key : *keys)
            if (key.isString())
                favourites.addIfNotAlreadyThere(key.toString());
}

juce::Result PresetLibrary::writeFavourites() const
{
    if (userRoot == juce::File{})
        return juce::Result::fail("no user preset folder");

    if (const auto made = userRoot.createDirectory(); made.failed())
        return made;

    juce::StringArray sorted = favourites;
    sorted.sort(false);

    juce::Array<juce::var> keys;
    for (const auto& key : sorted)
        keys.add(key);

    auto* object = new juce::DynamicObject(); // NOLINT(cppcoreguidelines-owning-memory): owned by the var
    object->setProperty("favourites", keys);
    const auto text = juce::JSON::toString(juce::var{ object }) + "\n";

    return favouritesFile().replaceWithText(text, false, false, kLineEnding)
               ? juce::Result::ok()
               : juce::Result::fail("could not write " + favouritesFile().getFullPathName());
}

juce::String PresetLibrary::fileNameFor(const juce::String& name)
{
    // Letters, digits, spaces and a few safe marks; everything else becomes '-'. Trailing dots and
    // spaces go, which Windows refuses at the end of a name.
    juce::String safe;

    for (const auto c : name.trim())
    {
        const auto ok = juce::CharacterFunctions::isLetterOrDigit(c) || c == ' ' || c == '-' || c == '_' ||
                        c == '(' || c == ')' || c == '.' || c == '\'';
        safe += ok ? juce::String::charToString(c) : juce::String{ "-" };
    }

    safe = safe.substring(0, kMaxFileNameLength).trimCharactersAtEnd(". ");

    if (safe.isEmpty() || safe.startsWithChar('.'))
        safe = "Preset" + safe;

    return safe + ".json";
}

juce::Result PresetLibrary::saveUser(const juce::String& name,
                                     const juce::String& document,
                                     bool overwrite,
                                     juce::String& key)
{
    if (name.trim().isEmpty())
        return juce::Result::fail("a preset needs a name");

    if (userRoot == juce::File{})
        return juce::Result::fail("no user preset folder");

    if (const auto made = userRoot.createDirectory(); made.failed())
        return made;

    const auto file = userRoot.getChildFile(fileNameFor(name));

    if (file.existsAsFile() && !overwrite)
        return juce::Result::fail("a user preset called \"" + file.getFileNameWithoutExtension() +
                                  "\" already exists");

    if (!file.replaceWithText(document, false, false, kLineEnding))
        return juce::Result::fail("could not write " + file.getFullPathName());

    key = kUserPrefix + file.getRelativePathFrom(userRoot).replaceCharacter('\\', '/');
    rebuild();
    return juce::Result::ok();
}

juce::Result PresetLibrary::removeUser(const juce::String& key)
{
    const auto index = indexOf(key);

    if (index < 0)
        return juce::Result::fail("no such preset");

    const auto& e = list[static_cast<std::size_t>(index)];

    if (e.factory)
        return juce::Result::fail("factory presets cannot be deleted");

    if (!e.file.deleteFile())
        return juce::Result::fail("could not delete " + e.file.getFullPathName());

    if (isFavourite(key))
        (void)setFavourite(key, false);

    rebuild();
    return juce::Result::ok();
}

} // namespace relic
