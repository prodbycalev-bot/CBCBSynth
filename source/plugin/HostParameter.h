#pragma once

#include "core/params/ParamSpec.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace relic
{

/** Exposes one registry parameter to the host.

    This is the only class in the codebase that knows about JUCE's parameter types (ADR-016). It
    owns no value of its own: it reads and writes the `std::atomic<float>` that
    ParameterRegistry::valuePointer() handed it, so the host, the GUI and the audio thread are all
    looking at exactly the same word of memory and there is no synchronisation to get wrong.

    The registry must outlive every HostParameter built from it. In practice both are members of
    RelicProcessor, with the registry declared first.
*/
class HostParameter final : public juce::RangedAudioParameter
{
public:
    /** @param spec   description from the registry; must have static-storage strings
        @param value  the registry's atomic for this parameter, non-null
    */
    HostParameter(const ParamSpec& spec, std::atomic<float>* value);

    // ------------------------------------------------------------------- RangedAudioParameter

    const juce::NormalisableRange<float>& getNormalisableRange() const override;

    // ------------------------------------------------------------------ AudioProcessorParameter

    float getValue() const override;
    void setValue(float newNormalisedValue) override;
    float getDefaultValue() const override;

    juce::String getName(int maximumStringLength) const override;
    juce::String getLabel() const override;

    juce::String getText(float normalisedValue, int maximumStringLength) const override;
    float getValueForText(const juce::String& text) const override;

    int getNumSteps() const override;
    bool isDiscrete() const override;
    bool isBoolean() const override;
    bool isAutomatable() const override;

    /** The spec this parameter was built from. */
    [[nodiscard]] const ParamSpec& spec() const noexcept { return paramSpec; }

private:
    const ParamSpec& paramSpec;
    std::atomic<float>* valueRef;
    juce::NormalisableRange<float> hostRange;
    juce::String displayName;
    juce::String unitLabel;
};

} // namespace relic
