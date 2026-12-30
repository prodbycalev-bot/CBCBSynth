#pragma once

#include "RelicProcessor.h"
#include "binding/PresetAccess.h"

namespace relic
{

/** The editor's view of the preset library, over the processor (ADR-018). Message thread only. */
class HostPresetAccess final : public gui::PresetAccess
{
public:
    explicit HostPresetAccess(RelicProcessor& processorToUse)
        : processor(processorToUse)
    {
    }

    [[nodiscard]] std::vector<gui::PresetListing> presets() const override
    {
        auto& library = processor.presetLibrary();
        std::vector<gui::PresetListing> out;
        out.reserve(library.entries().size());

        for (const auto& e : library.entries())
            out.push_back({ e.key,
                            e.metadata.name,
                            e.metadata.category,
                            e.metadata.author,
                            e.metadata.description,
                            e.metadata.allTags(),
                            e.factory,
                            library.isFavourite(e.key) });

        return out;
    }

    [[nodiscard]] juce::String currentName() const override
    {
        const auto& m = processor.currentPreset();
        return m.empty() ? juce::String{ "Init" } : m.name;
    }

    [[nodiscard]] juce::String currentKey() const override { return processor.currentPresetKey(); }

    [[nodiscard]] juce::String currentCategory() const override { return processor.currentPreset().category; }

    bool load(const juce::String& key, juce::String& error) override
    {
        return processor.loadPreset(key, error);
    }

    void loadInit() override { processor.loadInitPreset(); }

    bool
    save(const juce::String& name, const juce::String& category, bool overwrite, juce::String& error) override
    {
        PresetMetadata m;
        m.name = name;
        m.author = "User";
        m.engine = processor.currentEngineId();
        m.category = category;
        return processor.saveUserPreset(m, overwrite, error);
    }

    [[nodiscard]] bool userPresetExists(const juce::String& name) const override
    {
        return processor.presetLibrary()
            .userFolder()
            .getChildFile(PresetLibrary::fileNameFor(name.trim()))
            .existsAsFile();
    }

    bool remove(const juce::String& key, juce::String& error) override
    {
        return processor.removeUserPreset(key, error);
    }

    void setFavourite(const juce::String& key, bool favourite) override
    {
        processor.setPresetFavourite(key, favourite);
    }

    [[nodiscard]] juce::MemoryBlock captureState() override
    {
        juce::MemoryBlock block;
        processor.getStateInformation(block);
        return block;
    }

    void restoreState(const juce::MemoryBlock& state) override
    {
        processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    }

    [[nodiscard]] std::uint64_t version() const override { return processor.presetVersion(); }

private:
    RelicProcessor& processor;
};

} // namespace relic
