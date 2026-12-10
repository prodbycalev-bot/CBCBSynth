#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace relic
{

class RelicProcessor;

/** Placeholder editor.

    The real shell — header, engine view, bottom dock, macro strip, component library, theme tokens
    — is Phase 5. What is here now is deliberately minimal and says so on screen, rather than
    looking like an unfinished version of the final UI.

    What it does establish, because these are decisions the rest of the GUI will be built on
    (ADR-015): the base size of 1200 x 760 logical pixels, the fixed 30:19 aspect ratio, the 75%–200%
    scale range, and persistence of the user's chosen size.
*/
class RelicEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RelicEditor(RelicProcessor& processorToUse);
    ~RelicEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;

    RelicProcessor& processor;

    /** Remembered across sessions, per user, so reopening the editor does not reset the size. */
    std::unique_ptr<juce::ApplicationProperties> properties;

    juce::ComponentBoundsConstrainer constrainer;

    float meterLevel = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RelicEditor)
};

} // namespace relic
