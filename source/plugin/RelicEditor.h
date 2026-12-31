#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace relic
{

class RelicProcessor;
class HostParameterAccess;
class HostEffectSlotAccess;
class HostEngineAccess;
class HostModulationAccess;
class HostPresetAccess;

namespace gui
{
class MainView;
}

/** The plugin's editor window.

    A thin host for gui::MainView, which is the whole interface and knows nothing about the
    processor. This class is the only place the two meet (ADR-018): it hands the view a
    HostParameterAccess, so every control writes through the host, and an adapter over the
    processor's OutputTap, so the displays read the output without touching the audio thread.

    It also owns what belongs to the window rather than the interface (ADR-015): the 1200 x 760
    base size, the fixed 30:19 aspect ratio, the 75%–200% scale range, and remembering the user's
    chosen size. The view is always laid out at the base size and scaled with a transform, so every
    coordinate in the GUI kit is in base pixels and drawing stays vector-sharp at any scale.
*/
class RelicEditor final : public juce::AudioProcessorEditor
{
public:
    explicit RelicEditor(RelicProcessor& processorToUse);
    ~RelicEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class TapAdapter;

    RelicProcessor& processor;

    /** Remembered across sessions, per user, so reopening the editor does not reset the size. */
    std::unique_ptr<juce::ApplicationProperties> properties;

    juce::ComponentBoundsConstrainer constrainer;

    // Declared before the view: the view holds pointers to both, so they must outlive it.
    std::unique_ptr<HostParameterAccess> access;
    std::unique_ptr<HostModulationAccess> modulation;
    std::unique_ptr<HostPresetAccess> presets;
    std::unique_ptr<HostEffectSlotAccess> effectSlots;
    std::unique_ptr<HostEngineAccess> engines;
    std::unique_ptr<TapAdapter> tapAdapter;
    std::unique_ptr<gui::MainView> view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RelicEditor)
};

} // namespace relic
