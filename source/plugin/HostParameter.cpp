#include "HostParameter.h"

#include "core/params/ParamFormat.h"

#include <cmath>

namespace relic
{

namespace
{

/** Builds a juce::NormalisableRange that behaves identically to our ParamRange.

    Rather than handing JUCE the range endpoints and a skew factor and trusting the two
    implementations to agree, the conversion lambdas delegate straight to ParamRange. There is then
    exactly one definition of what a normalised value means, which is what keeps saved automation
    meaning the same thing on both sides of the boundary.
*/
juce::NormalisableRange<float> makeHostRange(const ParamRange& range)
{
    juce::NormalisableRange<float> result{ range.minValue,
                                           range.maxValue,
                                           [range](float, float, float normalised)
                                           { return range.fromNormalised(normalised); },
                                           [range](float, float, float plain)
                                           { return range.toNormalised(plain); },
                                           [range](float, float, float plain) { return range.snap(plain); } };

    result.interval = range.interval;
    return result;
}

juce::String labelForUnit(ParamUnit unit)
{
    // The host shows the label next to a value it has formatted itself, so it wants the bare unit
    // without the leading space that our own formatter includes.
    const juce::String suffix{ unitSuffix(unit) };
    return suffix.trimStart();
}

} // namespace

HostParameter::HostParameter(const ParamSpec& spec, std::atomic<float>* value)
    : juce::RangedAudioParameter(
          juce::ParameterID{ juce::String{ spec.id.data(), spec.id.size() }, spec.versionHint },
          juce::String{ spec.name.data(), spec.name.size() })
    , paramSpec(spec)
    , valueRef(value)
    , hostRange(makeHostRange(spec.range))
    , displayName(juce::String{ spec.name.data(), spec.name.size() })
    , unitLabel(labelForUnit(spec.unit))
{
    jassert(valueRef != nullptr);
}

const juce::NormalisableRange<float>& HostParameter::getNormalisableRange() const
{
    return hostRange;
}

float HostParameter::getValue() const
{
    return valueRef->load(std::memory_order_relaxed);
}

void HostParameter::setValue(float newNormalisedValue)
{
    const auto clamped = juce::jlimit(0.0f, 1.0f, newNormalisedValue);

    // Discrete parameters are snapped here rather than only on display, so that a host writing a
    // value between two steps does not leave the plugin in a state no UI can represent.
    if (paramSpec.isDiscrete())
    {
        const auto snapped = paramSpec.range.snap(paramSpec.range.fromNormalised(clamped));
        valueRef->store(paramSpec.range.toNormalised(snapped), std::memory_order_relaxed);
        return;
    }

    valueRef->store(clamped, std::memory_order_relaxed);
}

float HostParameter::getDefaultValue() const
{
    return paramSpec.defaultNormalised();
}

juce::String HostParameter::getName(int maximumStringLength) const
{
    return displayName.substring(0, maximumStringLength);
}

juce::String HostParameter::getLabel() const
{
    return unitLabel;
}

juce::String HostParameter::getText(float normalisedValue, int maximumStringLength) const
{
    char buffer[64]{};
    formatValue(
        paramSpec, paramSpec.range.fromNormalised(normalisedValue), buffer, static_cast<int>(sizeof(buffer)));

    const juce::String text{ buffer };

    return maximumStringLength > 0 ? text.substring(0, maximumStringLength) : text;
}

float HostParameter::getValueForText(const juce::String& text) const
{
    float plain = paramSpec.defaultPlain;

    if (!parseValue(paramSpec, text.toRawUTF8(), plain))
        return paramSpec.defaultNormalised();

    return paramSpec.range.toNormalised(plain);
}

int HostParameter::getNumSteps() const
{
    const auto steps = paramSpec.range.numSteps();

    // JUCE's sentinel for "continuous" rather than 0, which some hosts read as "no valid values".
    return steps > 0 ? steps : juce::AudioProcessor::getDefaultNumParameterSteps();
}

bool HostParameter::isDiscrete() const
{
    return paramSpec.isDiscrete();
}

bool HostParameter::isBoolean() const
{
    return paramSpec.type == ParamType::Bool;
}

bool HostParameter::isAutomatable() const
{
    return paramSpec.automatable;
}

} // namespace relic
