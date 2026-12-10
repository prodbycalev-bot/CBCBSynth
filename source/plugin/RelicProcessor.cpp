#include "RelicProcessor.h"

#include "HostParameter.h"
#include "RelicEditor.h"
#include "core/presets/StateStore.h"

#include <relic/RelicConfig.h>

#include <cmath>

namespace relic
{

// Main output plus an optional sidechain input.
//
// The sidechain is declared now, in the first release, even though nothing reads it until the
// envelope-follower modulation source arrives in Phase 3. A plugin's bus layout is part of its host
// contract in the same way its parameter ids are: adding an input bus later would change how
// existing projects instantiate it. Declaring it once, up front, costs nothing.
//
// BusesProperties is a protected nested type, so it is built here in the initialiser list rather
// than in a helper function.
RelicProcessor::RelicProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                               .withInput("Sidechain", juce::AudioChannelSet::stereo(), false))
{
    buildParameters();
}

RelicProcessor::~RelicProcessor() = default;

void RelicProcessor::buildParameters()
{
    // Build order is fixed, and must match the order the manifest tool uses or the manifest
    // describes a layout that does not exist (docs/ARCHITECTURE.md §4).
    registry.add(globalParams());

    // TODO(phase-3): mod slots, macros. TODO(phase-4): engine parameter union.
    // TODO(phase-6): FX slot parameters. Tracked as RELIC-004 in docs/ROADMAP.md.

    const auto error = registry.finalise();

    if (!error.empty())
    {
        // A malformed spec table is a programming error, not a runtime condition: there is no
        // sensible way to run with a broken parameter layout, and silently continuing would hand
        // the host a parameter list that does not match the manifest.
        jassertfalse;
        DBG("Relic: parameter registry is invalid: " << juce::String{ error });
    }

    for (int i = 0; i < registry.size(); ++i)
        addParameter(new HostParameter(registry.spec(i), registry.valuePointer(i)));
}

void RelicProcessor::prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    currentBlockSize = maximumExpectedSamplesPerBlock;

    // Only the parameters the output stage actually uses. The frame exists so that the eventual
    // ~1500-parameter union (ADR-002) costs nothing per block.
    std::vector<int> tracked;
    const auto masterIndex = registry.indexOf(ids::kMasterGain);

    if (masterIndex >= 0)
        tracked.push_back(masterIndex);

    globalFrame.prepare(registry, tracked, sampleRate);
    masterGainSlot = masterIndex >= 0 ? globalFrame.slotFor(masterIndex) : -1;

    peakLevel.store(0.0f, std::memory_order_relaxed);

    // TODO(phase-4): prepare the active engine here (sample rate, block size, oversampling).
    // Tracked as RELIC-006 in docs/ROADMAP.md.
}

void RelicProcessor::releaseResources()
{
    // Anything the audio thread handed over must be freed here rather than left until destruction:
    // releaseResources is the host telling us it is done calling processBlock.
    releasePool.drain();
}

bool RelicProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainOutput = layouts.getMainOutputChannelSet();

    if (mainOutput != juce::AudioChannelSet::mono() && mainOutput != juce::AudioChannelSet::stereo())
        return false;

    const auto& sidechain = layouts.getMainInputChannelSet();

    // Disabled, mono or stereo. Anything else would need a channel-mapping policy we have no use
    // for: the sidechain only ever feeds an envelope follower.
    return sidechain.isDisabled() || sidechain == juce::AudioChannelSet::mono() ||
           sidechain == juce::AudioChannelSet::stereo();
}

void RelicProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Marks this thread as the audio thread, so the debug-build allocation and lock checks apply to
    // everything below. First line of the function on purpose.
    const RtGuard::Scope rtScope;
    const juce::ScopedNoDenormals noDenormals;

    juce::ignoreUnused(midi); // TODO(phase-3): route to the voice allocator (RELIC-006)

    const auto numSamples = buffer.getNumSamples();
    const auto numOutputChannels = getMainBusNumOutputChannels();

    // The host may hand us a buffer with more channels than the output bus uses (a stereo-out,
    // stereo-sidechain layout arrives as four channels). Clearing all of them avoids leaving the
    // sidechain's input samples in a channel the host might read as output.
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.clear(channel, 0, numSamples);

    // TODO(phase-4): render the active engine into the output bus here. Until then the output is
    // silence, and what follows is the real output stage operating on it. Silence is the honest
    // answer for an instrument with no engine; nothing here fakes a signal. Tracked as RELIC-006.

    globalFrame.snapshotTargets(registry);

    if (masterGainSlot >= 0 && numOutputChannels > 0)
    {
        auto* const* outputs = buffer.getArrayOfWritePointers();

        if (globalFrame.smoother(masterGainSlot).isSmoothing())
        {
            for (int sample = 0; sample < numSamples; ++sample)
            {
                const auto gain =
                    juce::Decibels::decibelsToGain(globalFrame.nextSample(masterGainSlot), -60.0f);

                for (int channel = 0; channel < numOutputChannels; ++channel)
                    outputs[channel][sample] *= gain;
            }
        }
        else
        {
            // Settled: one gain for the whole block, and the smoother still needs advancing so
            // that its internal position stays in step with elapsed time.
            const auto gain = juce::Decibels::decibelsToGain(globalFrame.base(masterGainSlot), -60.0f);
            globalFrame.skip(masterGainSlot, numSamples);

            for (int channel = 0; channel < numOutputChannels; ++channel)
                juce::FloatVectorOperations::multiply(outputs[channel], gain, numSamples);
        }
    }

    // Peak for the editor's meter. Lossy by design: the editor reads whenever it repaints, and a
    // missed frame is invisible.
    float blockPeak = 0.0f;

    for (int channel = 0; channel < numOutputChannels; ++channel)
        blockPeak = std::fmax(blockPeak, buffer.getMagnitude(channel, 0, numSamples));

    float previousPeak = peakLevel.load(std::memory_order_relaxed);

    while (blockPeak > previousPeak &&
           !peakLevel.compare_exchange_weak(previousPeak, blockPeak, std::memory_order_relaxed))
    {
        // compare_exchange_weak refreshes previousPeak on failure; loop until we win or another
        // writer has already stored something louder.
    }
}

float RelicProcessor::readAndResetPeakLevel() noexcept
{
    return peakLevel.exchange(0.0f, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* RelicProcessor::createEditor()
{
    return new RelicEditor(*this);
}

bool RelicProcessor::hasEditor() const
{
    return true;
}

const juce::String RelicProcessor::getName() const
{
    return JucePlugin_Name;
}

bool RelicProcessor::acceptsMidi() const
{
    return true;
}

bool RelicProcessor::producesMidi() const
{
    return false;
}

bool RelicProcessor::isMidiEffect() const
{
    return false;
}

double RelicProcessor::getTailLengthSeconds() const
{
    // TODO(phase-6): report the FX rack's longest tail (reverb and delay dominate). Zero is honest
    // while there is nothing in the signal path that rings on. Tracked as RELIC-006.
    return 0.0;
}

int RelicProcessor::getNumPrograms()
{
    // Relic has its own preset browser (Phase 7) rather than exposing host program slots. One
    // program is the minimum some hosts accept.
    return 1;
}

int RelicProcessor::getCurrentProgram()
{
    return 0;
}

void RelicProcessor::setCurrentProgram(int index)
{
    juce::ignoreUnused(index);
}

const juce::String RelicProcessor::getProgramName(int index)
{
    juce::ignoreUnused(index);
    return "Default";
}

void RelicProcessor::changeProgramName(int index, const juce::String& newName)
{
    juce::ignoreUnused(index, newName);
}

void RelicProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    StateStore::writeToBlock(StateStore::save(registry), destData);
}

void RelicProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    const auto json = StateStore::readFromBlock(data, sizeInBytes);

    if (json.isEmpty())
        return; // not our data, or a newer wrapper: leave the current state alone

    const auto result = StateStore::load(registry, json);

    if (!result.ok)
    {
        DBG("Relic: could not restore state: " << result.error);
        return;
    }

    if (!result.unknownIds.isEmpty())
    {
        // Expected when opening a project saved by a build with more engines in it. Worth a note in
        // a debug build, not worth bothering the user about.
        DBG("Relic: ignored " << result.unknownIds.size() << " unknown parameter(s) while restoring state");
    }

    // Jump straight to the restored values instead of gliding to them from whatever was loaded
    // before; a preset load is not a parameter move.
    globalFrame.snapAll(registry);
    releasePool.drain();
}

} // namespace relic

/** Entry point the plugin wrappers call to construct the processor. */
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new relic::RelicProcessor();
}
