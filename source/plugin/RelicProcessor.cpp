#include "RelicProcessor.h"

#include "HostParameter.h"
#include "RelicEditor.h"
#include "core/fx/EffectFactory.h"
#include "core/presets/StateStore.h"
#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/HostParameters.h"
#include "presets/FactoryPresets.h"

#include <relic/RelicConfig.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <span>
#include <string_view>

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
    heldNotes.setDownstream(&allocator);
    publishModPlan();

    // Every engine, built here and prepared together in prepareToPlay, so a switch allocates
    // nothing (ADR-033). buildParameters() has registered them.
    for (const auto& entry : EngineFactory::entries())
        if (auto created = EngineFactory::create(entry.describe().id); created != nullptr)
            engines.push_back(std::move(created));

    registerAllEffects();
    for (int s = 0; s < kNumFxSlots; ++s)
        fxTypes[static_cast<std::size_t>(s)] = std::string{ defaultFxSlotType(s) };
}

RelicProcessor::~RelicProcessor()
{
    // A plan published but never picked up is ours to free, as is anything still retired. The
    // audio thread has stopped.
    const std::unique_ptr<ModPlan> unclaimed{ pendingPlan.exchange(nullptr, std::memory_order_acq_rel) };
    releasePool.drain();
    (void)fxRack.collectGarbage();
}

std::string_view RelicProcessor::fxSlotType(int slot) const noexcept
{
    return slot >= 0 && slot < kNumFxSlots ? std::string_view{ fxTypes[static_cast<std::size_t>(slot)] }
                                           : std::string_view{};
}

std::unique_ptr<Effect> RelicProcessor::makeEffect(std::string_view effectId) const
{
    auto effect = EffectFactory::create(effectId);

    if (effect != nullptr)
        effect->prepare(currentSampleRate, currentBlockSize);

    return effect;
}

void RelicProcessor::setFxSlotType(int slot, std::string_view effectId)
{
    if (slot < 0 || slot >= kNumFxSlots)
        return;

    if (!effectId.empty() && EffectFactory::find(effectId) == nullptr)
        return;

    auto& type = fxTypes[static_cast<std::size_t>(slot)];

    if (type == effectId)
        return;

    type = std::string{ effectId };
    ++fxVersion;

    // Free what earlier swaps retired, so the pool has room for this one's.
    (void)fxRack.collectGarbage();

    // Before prepareToPlay there is no sample rate to build for: prepareToPlay installs the type.
    if (fxPrepared)
        fxRack.publish(slot, makeEffect(effectId));
}

juce::StringArray RelicProcessor::fxStateSection() const
{
    juce::StringArray slots;
    auto isDefault = true;

    for (int s = 0; s < kNumFxSlots; ++s)
    {
        const auto& type = fxTypes[static_cast<std::size_t>(s)];
        slots.add(juce::String{ type });
        isDefault = isDefault && type == defaultFxSlotType(s);
    }

    // The default layout writes nothing, so a state that never changed it keeps its old bytes.
    return isDefault ? juce::StringArray{} : slots;
}

void RelicProcessor::setModRouting(const ModRouting& newRouting)
{
    routing = newRouting;
    publishModPlan();
}

void RelicProcessor::publishModPlan()
{
    // Plans the audio thread retired since the last publish are freed here, so the pool has room
    // for the retirement this publish will cause.
    releasePool.drain();

    auto plan = compileModPlan(routing, registry);
    statusPlan = std::make_unique<ModPlan>(*plan);
    ++routingVersion;

    // If the audio thread has not taken the previous plan yet, it never will: free it here.
    const std::unique_ptr<ModPlan> superseded{ pendingPlan.exchange(plan.release(),
                                                                    std::memory_order_acq_rel) };
}

void RelicProcessor::adoptModPlan() noexcept
{
    // Only with room to retire the plan being replaced: retire() must not fail after the swap,
    // because the old plan could then be neither kept nor freed here. Without room the new plan
    // stays pending until the message thread drains the pool. Only this thread pushes, so the
    // count can only fall between this check and the push.
    if (livePlan != nullptr && releasePool.pending() + 1 >= releasePool.capacity())
        return;

    std::unique_ptr<ModPlan> next{ pendingPlan.exchange(nullptr, std::memory_order_acq_rel) };

    if (next == nullptr)
        return;

    // The matrix reads the old plan while switching (ModMatrix::setPlan), so it is retired after.
    modMatrix.setPlan(next.get());
    const auto retired = releasePool.retire(std::move(livePlan));
    jassert(retired); // guaranteed by the room check above
    juce::ignoreUnused(retired);
    livePlan = std::move(next);
}

void RelicProcessor::buildParameters()
{
    // Build order is fixed, and must match the order the manifest tool uses or the manifest
    // describes a layout that does not exist (docs/ARCHITECTURE.md §4).
    addHostParameters(registry);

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

    for (const auto id : { ids::kMasterGain,
                           ids::kMpe,
                           ids::kBendRange,
                           ids::kMpeBendRange,
                           ids::kVoiceMode,
                           ids::kVoices,
                           ids::kExtendedVoices,
                           ids::kUnison,
                           ids::kUnisonDetune })
    {
        if (const auto index = registry.indexOf(id); index >= 0)
            tracked.push_back(index);
    }

    globalFrame.prepare(registry, tracked, sampleRate);

    const auto slotOf = [this](std::string_view id)
    {
        const auto index = registry.indexOf(id);
        return index >= 0 ? globalFrame.slotFor(index) : -1;
    };

    masterGainSlot = slotOf(ids::kMasterGain);
    mpeSlot = slotOf(ids::kMpe);
    bendRangeSlot = slotOf(ids::kBendRange);
    mpeBendRangeSlot = slotOf(ids::kMpeBendRange);
    voiceModeSlot = slotOf(ids::kVoiceMode);
    voicesSlot = slotOf(ids::kVoices);
    extendedVoicesSlot = slotOf(ids::kExtendedVoices);
    unisonSlot = slotOf(ids::kUnison);
    unisonDetuneSlot = slotOf(ids::kUnisonDetune);

    // Every engine is prepared here, on the host's setup thread, never in processBlock. They share
    // one oversampler and one matrix, so they share its factor and control interval (ADR-033; a
    // test checks it). TODO(phase-9): the global.oversampling setting, RELIC-028.
    engine = nullptr;

    if (!engines.empty())
    {
        const auto& first = engines.front()->describe();
        oversampler = std::make_unique<dsp::Oversampler>(
            2, first.defaultOversamplingLog2, dsp::OversamplingMode::Live, dsp::OversamplingUse::Source);
        oversampler->prepare(maximumExpectedSamplesPerBlock);

        const auto factor = oversampler->factor();
        auto maxVoices = 1;

        for (const auto& each : engines)
        {
            const auto& d = each->describe();
            jassert(d.defaultOversamplingLog2 == first.defaultOversamplingLog2);
            jassert(d.controlInterval == first.controlInterval);
            each->prepare(
                EnginePrepare{ sampleRate * factor, maximumExpectedSamplesPerBlock * factor, d.maxVoices, 0 },
                registry);
            maxVoices = std::max(maxVoices, d.maxVoices);
        }

        // The audio thread is stopped: the selection is adopted directly, with no fade.
        activeEngineIndex = std::clamp(
            requestedEngine.load(std::memory_order_acquire), 0, static_cast<int>(engines.size()) - 1);
        engine = engines[static_cast<std::size_t>(activeEngineIndex)].get();
        engineFadeGain = 1.0f;
        engineFadeTarget = 1.0f;
        engineFadeStep = static_cast<float>(1.0 / std::max(1.0, kEngineFadeMs * 0.001 * sampleRate * factor));

        // The matrix ticks at the engines' control rate, at their own rate. Re-preparing keeps the
        // plan it is evaluating.
        modMatrix.prepare(registry, sampleRate * factor, maxVoices, first.controlInterval);
        allocator.setTarget(engine);
        setLatencySamples(oversampler->latencyToReport());
    }

    // The voices are reset with the engine, so the notes they were playing are forgotten too.
    allocator.reset();
    midiRouter.reset();
    heldNotes.clear();
    updateVoiceSettings();

    // The effects rack runs at the host rate, after the downsampler. Effects are rebuilt for the new
    // rate; the audio thread is stopped, so they are installed directly, with no swap.
    fxRack.prepare(registry, sampleRate, maximumExpectedSamplesPerBlock);

    for (int s = 0; s < kNumFxSlots; ++s)
        fxRack.installNow(s, makeEffect(fxTypes[static_cast<std::size_t>(s)]));

    fxMonoRight.assign(static_cast<std::size_t>(std::max(maximumExpectedSamplesPerBlock, 1)), 0.0f);
    fxPrepared = true;
    (void)fxRack.collectGarbage();

    tap.setSampleRate(sampleRate);
}

void RelicProcessor::releaseResources()
{
    // Anything the audio thread handed over must be freed here rather than left until destruction:
    // releaseResources is the host telling us it is done calling processBlock.
    releasePool.drain();
    (void)fxRack.collectGarbage();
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

void RelicProcessor::updateVoiceSettings() noexcept
{
    static_assert(static_cast<int>(VoiceMode::Poly) == static_cast<int>(VoiceModeSetting::Poly) &&
                      static_cast<int>(VoiceMode::Mono) == static_cast<int>(VoiceModeSetting::Mono) &&
                      static_cast<int>(VoiceMode::Legato) == static_cast<int>(VoiceModeSetting::Legato) &&
                      static_cast<int>(VoiceMode::Unison) == static_cast<int>(VoiceModeSetting::Unison),
                  "global.voiceMode choices and VoiceModeSetting must stay in the same order");

    AllocatorSettings settings = allocator.settings();

    if (voiceModeSlot >= 0)
        settings.mode = static_cast<VoiceModeSetting>(
            std::clamp(static_cast<int>(std::lround(globalFrame.base(voiceModeSlot))),
                       0,
                       static_cast<int>(VoiceModeSetting::Unison)));

    // The engine's own polyphony is the ceiling; Extended Voices raises it to the engine's maximum
    // (brief §1: true to the original by default, up to 32 with the Extended option).
    const bool extended = extendedVoicesSlot >= 0 && globalFrame.base(extendedVoicesSlot) >= 0.5f;
    auto maxVoices = VoiceAllocator::kMaxVoices;

    if (engine != nullptr)
    {
        const auto& d = engine->describe();
        maxVoices = extended ? d.maxVoices : std::min(d.nativeVoices, d.maxVoices);
    }

    if (voicesSlot >= 0)
        settings.voices =
            std::clamp(static_cast<int>(std::lround(globalFrame.base(voicesSlot))), 1, maxVoices);

    if (unisonSlot >= 0)
        settings.unison = unisonForChoice(static_cast<int>(std::lround(globalFrame.base(unisonSlot))));

    if (unisonDetuneSlot >= 0)
        settings.unisonDetuneCents = globalFrame.base(unisonDetuneSlot);

    allocator.setSettings(settings);
}

void RelicProcessor::renderEngine(std::span<float> left,
                                  std::span<float> right,
                                  int fromHost,
                                  int toHost) noexcept
{
    if (engine == nullptr || oversampler == nullptr || toHost <= fromHost)
        return;

    const auto factor = static_cast<std::size_t>(oversampler->factor());
    const auto offset = static_cast<std::size_t>(fromHost) * factor;
    const auto count = static_cast<std::size_t>(toHost - fromHost) * factor;
    engine->render(left.subspan(offset, count), right.subspan(offset, count));
}

void RelicProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Marks this thread as the audio thread, so the debug-build allocation and lock checks apply to
    // everything below. First line of the function on purpose.
    const RtGuard::Scope rtScope;
    const juce::ScopedNoDenormals noDenormals;

    globalFrame.snapshotTargets(registry);

    // MIDI first, in order. Settings apply before the block's messages, so a bend range changed
    // together with a note arriving in the same block already covers that note.
    MidiSettings midiSettings;
    midiSettings.mpeEnabled = mpeSlot >= 0 && globalFrame.base(mpeSlot) >= 0.5f;

    if (bendRangeSlot >= 0)
        midiSettings.bendRange = globalFrame.base(bendRangeSlot);

    if (mpeBendRangeSlot >= 0)
        midiSettings.mpeBendRange = globalFrame.base(mpeBendRangeSlot);

    followEngineSelection();
    midiRouter.setSettings(midiSettings, heldNotes);
    updateVoiceSettings();

    const auto numSamples = buffer.getNumSamples();
    const auto numOutputChannels = getMainBusNumOutputChannels();

    // Tempo and transport, read once for the engine and the effects.
    EffectContext fxContext;

    if (auto* playHead = getPlayHead(); playHead != nullptr)
    {
        if (const auto position = playHead->getPosition(); position.hasValue())
        {
            fxContext.bpm = position->getBpm().orFallback(120.0);
            fxContext.hostPlaying = position->getIsPlaying();
        }
    }

    // The engine renders at the oversampled rate. Between MIDI messages it renders up to each
    // message's position, so note starts and expression land on their sample.
    std::span<float> engineLeft;
    std::span<float> engineRight;

    if (engine != nullptr && oversampler != nullptr)
    {
        adoptModPlan();

        ModulationContext context;
        const auto& sources = midiRouter.sources();
        context.modWheel = sources.modWheel;
        context.channelPressure = sources.channelPressure;

        // Global sources are read at the block start, so a wheel move lands one block late at most.
        modMatrix.beginBlock(registry, sources.modWheel, sources.pitchBend, sources.channelPressure);
        context.matrix = &modMatrix;

        context.bpm = fxContext.bpm;
        context.hostPlaying = fxContext.hostPlaying;

        engine->beginBlock(registry, context);
        engineLeft = oversampler->sourceBlock(0, numSamples);
        engineRight = oversampler->sourceBlock(1, numSamples);
    }

    int rendered = 0;

    std::size_t noteOnCount = 0;

    for (const auto metadata : midi)
    {
        const auto position = std::clamp(metadata.samplePosition, 0, numSamples);

        // A note-on is 0x9n with a non-zero velocity; the buffer is in time order, so the list is
        // ascending, as EffectContext::noteOns promises.
        constexpr int kNoteOnStatus = 0x90;
        if (metadata.numBytes >= 3 && (metadata.data[0] & 0xF0) == kNoteOnStatus && metadata.data[2] > 0 &&
            noteOnCount < noteOnPositions.size())
            noteOnPositions[noteOnCount++] = position;

        renderEngine(engineLeft, engineRight, rendered, position);
        rendered = std::max(rendered, position);
        midiRouter.handleMessage(std::span{ metadata.data, static_cast<std::size_t>(metadata.numBytes) },
                                 heldNotes);
    }

    renderEngine(engineLeft, engineRight, rendered, numSamples);
    applyEngineFade(engineLeft, engineRight);
    soundingVoices.store(engine != nullptr ? engine->soundingVoiceCount() : 0, std::memory_order_relaxed);
    fxContext.noteOns = std::span<const int>{ noteOnPositions.data(), noteOnCount };

    // The host may hand us a buffer with more channels than the output bus uses (a stereo-out,
    // stereo-sidechain layout arrives as four channels). Clearing all of them avoids leaving the
    // sidechain's input samples in a channel the host might read as output.
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.clear(channel, 0, numSamples);

    if (!engineLeft.empty() && numOutputChannels > 0)
    {
        auto* const* outputs = buffer.getArrayOfWritePointers();
        const auto count = static_cast<std::size_t>(numSamples);

        if (numOutputChannels == 1)
        {
            // Mono out: fold the engine's stereo field down before the downsampler, at equal
            // weight so a centred voice keeps its level.
            for (std::size_t i = 0; i < engineLeft.size(); ++i)
                engineLeft[i] = 0.5f * (engineLeft[i] + engineRight[i]);

            oversampler->downsample(0, std::span{ outputs[0], count });
        }
        else
        {
            oversampler->downsample(0, std::span{ outputs[0], count });
            oversampler->downsample(1, std::span{ outputs[1], count });
        }
    }

    // The effects rack, after the downsampler and before the master gain, so the gain also scales
    // the effects' tails. With the matrix only when an engine evaluated it this block.
    if (numOutputChannels > 0)
    {
        auto* const* outputs = buffer.getArrayOfWritePointers();
        const auto* matrix = engine != nullptr ? &modMatrix : nullptr;

        if (numOutputChannels > 1)
        {
            const auto count = static_cast<std::size_t>(numSamples);
            fxRack.process(registry, matrix, fxContext, { outputs[0], count }, { outputs[1], count });
        }
        else
        {
            // Mono: the rack runs stereo on the output and a copy of it, then folds back down, in
            // chunks the copy can hold.
            const auto chunk = static_cast<int>(fxMonoRight.size());

            for (int start = 0; start < numSamples && chunk > 0; start += chunk)
            {
                const auto count = static_cast<std::size_t>(std::min(chunk, numSamples - start));
                const std::span left{ outputs[0] + start, count };
                const std::span right{ fxMonoRight.data(), count };
                std::copy(left.begin(), left.end(), right.begin());
                fxRack.process(registry, matrix, fxContext, left, right);

                for (std::size_t i = 0; i < count; ++i)
                    left[i] = 0.5f * (left[i] + right[i]);
            }
        }
    }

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

    // Last, so the displays show exactly what the host receives. Lossy and non-blocking, and a
    // single relaxed load when no editor is open.
    if (numOutputChannels > 0)
        tap.push(buffer.getArrayOfReadPointers(), numOutputChannels, numSamples);
}

void RelicProcessor::followEngineSelection() noexcept
{
    const auto wanted = requestedEngine.load(std::memory_order_acquire);

    if (engine == nullptr || wanted < 0 || wanted >= static_cast<int>(engines.size()) ||
        wanted == activeEngineIndex)
    {
        engineFadeTarget = 1.0f;
        return;
    }

    if (engineFadeGain > 0.0f)
    {
        engineFadeTarget = 0.0f; // still fading the old engine out
        return;
    }

    // Silent: swap. The old engine's voices go with it; the notes still held, including any that
    // arrived during the fade, start again on the new engine as it fades in.
    engine->reset();
    allocator.reset();
    activeEngineIndex = wanted;
    engine = engines[static_cast<std::size_t>(wanted)].get();
    engine->reset();
    allocator.setTarget(engine);

    // The new engine's own polyphony first: a change of voice count releases every note, so
    // applied after the replay it would release the notes just handed over.
    updateVoiceSettings();
    heldNotes.replay(allocator);
    engineFadeTarget = 1.0f;
}

void RelicProcessor::applyEngineFade(std::span<float> left, std::span<float> right) noexcept
{
    if (engineFadeGain >= 1.0f && engineFadeTarget >= 1.0f)
        return;

    const auto count = std::min(left.size(), right.size());

    for (std::size_t i = 0; i < count; ++i)
    {
        engineFadeGain = engineFadeTarget > engineFadeGain
                             ? std::min(engineFadeTarget, engineFadeGain + engineFadeStep)
                             : std::max(engineFadeTarget, engineFadeGain - engineFadeStep);
        left[i] *= engineFadeGain;
        right[i] *= engineFadeGain;
    }
}

int RelicProcessor::engineIndex(const juce::String& id) const noexcept
{
    for (std::size_t i = 0; i < engines.size(); ++i)
        if (id == juce::String{ std::string{ engines[i]->describe().id } })
            return static_cast<int>(i);

    return -1;
}

juce::StringArray RelicProcessor::engineIds() const
{
    juce::StringArray ids;
    for (const auto& each : engines)
        ids.add(juce::String{ std::string{ each->describe().id } });
    return ids;
}

juce::String RelicProcessor::engineDisplayName(const juce::String& id) const
{
    const auto index = engineIndex(id);
    return index < 0 ? juce::String{}
                     : juce::String{ std::string{
                           engines[static_cast<std::size_t>(index)]->describe().displayName } };
}

juce::String RelicProcessor::engineDisplayName() const
{
    return engineDisplayName(currentEngineId());
}

juce::String RelicProcessor::currentEngineId() const
{
    const auto index = requestedEngine.load(std::memory_order_acquire);
    return index >= 0 && index < static_cast<int>(engines.size())
               ? juce::String{ std::string{ engines[static_cast<std::size_t>(index)]->describe().id } }
               : juce::String{};
}

bool RelicProcessor::selectEngine(const juce::String& id)
{
    const auto index = engineIndex(id);

    if (index < 0)
        return false;

    if (index != requestedEngine.load(std::memory_order_acquire))
    {
        requestedEngine.store(index, std::memory_order_release);
        ++engineChanges;
        updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
    }

    return true;
}

PinMatrix* RelicProcessor::enginePins() noexcept
{
    const auto index = requestedEngine.load(std::memory_order_acquire);
    return index >= 0 && index < static_cast<int>(engines.size())
               ? engines[static_cast<std::size_t>(index)]->pinMatrix()
               : nullptr;
}

PinMatrix* RelicProcessor::enginePins(const juce::String& id) noexcept
{
    const auto index = engineIndex(id);
    return index >= 0 ? engines[static_cast<std::size_t>(index)]->pinMatrix() : nullptr;
}

PinMatrix* RelicProcessor::engineSteps(const juce::String& id) noexcept
{
    const auto index = engineIndex(id);
    return index >= 0 ? engines[static_cast<std::size_t>(index)]->stepPattern() : nullptr;
}

void RelicProcessor::notifyEngineStateEdited()
{
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

std::vector<StateSaveOptions::EngineState> RelicProcessor::engineStatesToSave(bool selectedOnly) const
{
    std::vector<StateSaveOptions::EngineState> states;
    const auto selected = requestedEngine.load(std::memory_order_acquire);

    for (std::size_t i = 0; i < engines.size(); ++i)
    {
        if (selectedOnly && static_cast<int>(i) != selected)
            continue;

        const auto& d = engines[i]->describe();
        auto state = engines[i]->getState();

        if (!state.isVoid())
            states.push_back({ juce::String{ std::string{ d.id } }, d.stateVersion, std::move(state) });
    }

    return states;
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

bool RelicProcessor::supportsMPE() const
{
    return true;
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
    return presetMetadata.empty() ? juce::String{ "Init" } : presetMetadata.name;
}

void RelicProcessor::changeProgramName(int index, const juce::String& newName)
{
    juce::ignoreUnused(index, newName);
}

void RelicProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    StateSaveOptions options;
    options.modRouting = &routing;
    options.fxSlots = fxStateSection();
    options.exactValues = true;
    options.metadata = &presetMetadata; // nothing written until a preset has been loaded
    options.activeEngine =
        requestedEngine.load(std::memory_order_acquire) > 0 ? currentEngineId() : juce::String{};
    options.engineStates = engineStatesToSave(false);
    StateStore::writeToBlock(StateStore::save(registry, options), destData);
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

    applyLoadedState(result);
}

void RelicProcessor::applyLoadedState(const StateLoadResult& result)
{
    if (!result.unknownIds.isEmpty())
    {
        // Expected when opening a project saved by a build with more engines in it. Worth a note in
        // a debug build, not worth bothering the user about.
        DBG("Relic: ignored " << result.unknownIds.size() << " unknown parameter(s) while restoring state");
    }

    if (!result.unknownModSources.isEmpty())
    {
        DBG("Relic: " << result.unknownModSources.size() << " mod slot(s) use a source this build lacks");
    }

    // The engine it was saved with (none named: the default, the first), and each engine's own
    // state, or its defaults when the state has none for it (ADR-033).
    const auto named = result.activeEngine.isEmpty() ? 0 : engineIndex(result.activeEngine);
    // Not selectEngine(): a load is not a user edit, so the host is not told the project changed.
    if (const auto index = std::max(named, 0); index != requestedEngine.load(std::memory_order_acquire))
    {
        requestedEngine.store(index, std::memory_order_release);
        ++engineChanges;
    }

    for (const auto& each : engines)
    {
        const auto id = juce::String{ std::string{ each->describe().id } };
        const auto found = std::find_if(result.engineStates.begin(),
                                        result.engineStates.end(),
                                        [&id](const auto& entry) { return entry.engineId == id; });

        if (found == result.engineStates.end() || !each->setState(found->state, found->version))
            each->resetState();
    }

    // A state from before the matrix existed has no modulation section: an empty matrix.
    routing = result.modRouting;
    publishModPlan();

    // No `fx` section is the default layout. An id this build lacks leaves its slot empty.
    for (int s = 0; s < kNumFxSlots; ++s)
    {
        auto type = juce::String{ defaultFxSlotType(s).data(), defaultFxSlotType(s).size() };

        if (!result.fxSlots.isEmpty())
            type = s < result.fxSlots.size() ? result.fxSlots[s] : juce::String{};

        const auto id = type.toStdString();
        setFxSlotType(s, EffectFactory::find(id) != nullptr ? std::string_view{ id } : std::string_view{});
    }

    // The preset it came from, found again in the library when it is there, so the browser can
    // show it as current. A state from before presets existed names none.
    presetMetadata = result.metadata;
    presetKey = {};

    if (!presetMetadata.empty() && library != nullptr)
        for (const auto& entry : library->entries())
            if (entry.metadata == presetMetadata)
            {
                presetKey = entry.key;
                break;
            }

    ++presetChanges;

    // Jump straight to the restored values instead of gliding to them from whatever was loaded
    // before; a preset load is not a parameter move.
    globalFrame.snapAll(registry);
    releasePool.drain();
}

// ------------------------------------------------------------------------------------- presets

juce::File RelicProcessor::defaultUserPresetFolder()
{
    // Each platform's usual place for a plugin's user presets: ~/Library/Audio/Presets/<plugin> on
    // macOS (where hosts look for AU presets too), Documents on Windows, the XDG config folder on
    // Linux. Nothing is created until the first save.
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Library/Audio/Presets/Relic");
#elif JUCE_WINDOWS
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Relic/Presets");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Relic/Presets");
#endif
}

PresetLibrary& RelicProcessor::presetLibrary()
{
    if (library == nullptr)
    {
        library = std::make_unique<PresetLibrary>();
        library->setFactory(factoryPresetDocuments());
        library->setUserFolder(defaultUserPresetFolder());

        // The state may have named a preset before the library existed.
        if (!presetMetadata.empty())
            for (const auto& entry : library->entries())
                if (entry.metadata == presetMetadata)
                {
                    presetKey = entry.key;
                    break;
                }
    }

    return *library;
}

void RelicProcessor::setUserPresetFolder(const juce::File& folder)
{
    presetLibrary().setUserFolder(folder);
    ++presetChanges;
}

std::vector<float> RelicProcessor::normalisedSnapshot() const
{
    std::vector<float> values(static_cast<std::size_t>(registry.size()));
    for (int i = 0; i < registry.size(); ++i)
        values[static_cast<std::size_t>(i)] = registry.normalised(i);
    return values;
}

void RelicProcessor::notifyHostOfChanges(const std::vector<float>& before)
{
    // A preset load from the editor changes parameters behind the host's back; each one that moved
    // is reported as a value change, as a knob turn would be, so a host's own parameter display
    // and automation lanes follow. A host state load needs none of this: the host asked for it.
    const auto& hostParameters = getParameters();

    for (int i = 0; i < registry.size() && i < hostParameters.size(); ++i)
    {
        const auto now = registry.normalised(i);
        if (!std::equal_to<float>{}(now, before[static_cast<std::size_t>(i)]))
            hostParameters[i]->sendValueChangedMessageToListeners(now);
    }

    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

bool RelicProcessor::loadPreset(const juce::String& key, juce::String& error)
{
    auto& lib = presetLibrary();
    const auto index = lib.indexOf(key);

    if (index < 0)
    {
        error = "That preset is no longer in the library.";
        return false;
    }

    const auto document = lib.document(index);

    if (document.isEmpty())
    {
        error = "The preset file could not be read.";
        return false;
    }

    const auto before = normalisedSnapshot();
    const auto result = StateStore::load(registry, document);

    if (!result.ok)
    {
        error = "The preset could not be loaded: " + result.error;
        return false;
    }

    applyLoadedState(result);
    presetKey = key; // the library's own entry, even if its metadata matches another's
    notifyHostOfChanges(before);
    return true;
}

void RelicProcessor::loadInitPreset()
{
    // An empty parameter list is every default; no modulation or fx section is an empty matrix and
    // the default effects.
    // It stays on the selected engine: Init resets that engine's sound, not the choice of engine.
    const auto document = juce::String{ "{\"schemaVersion\":" } + juce::String{ kStateSchemaVersion } +
                          ",\"activeEngine\":" + juce::JSON::toString(currentEngineId()) +
                          ",\"parameters\":[]}";
    const auto before = normalisedSnapshot();
    const auto result = StateStore::load(registry, document);
    jassert(result.ok);

    if (result.ok)
    {
        applyLoadedState(result);
        notifyHostOfChanges(before);
    }
}

juce::String RelicProcessor::presetDocument(const PresetMetadata& metadata) const
{
    StateSaveOptions options;
    options.pretty = true;
    options.modRouting = &routing;
    options.metadata = &metadata;
    options.activeEngine =
        requestedEngine.load(std::memory_order_acquire) > 0 ? currentEngineId() : juce::String{};
    options.engineStates = engineStatesToSave(true);

    // Presets always say which effect is in each slot, default layout or not, so a preset sounds
    // the same if a later release changes the defaults.
    for (const auto& type : fxTypes)
        options.fxSlots.add(juce::String{ type });

    return StateStore::save(registry, options);
}

bool RelicProcessor::saveUserPreset(const PresetMetadata& metadata, bool overwrite, juce::String& error)
{
    if (metadata.name.trim().isEmpty())
    {
        error = "A preset needs a name.";
        return false;
    }

    auto named = metadata;
    named.name = metadata.name.trim();

    juce::String key;
    const auto saved = presetLibrary().saveUser(named.name, presetDocument(named), overwrite, key);

    if (saved.failed())
    {
        error = saved.getErrorMessage();
        return false;
    }

    presetMetadata = named;
    presetKey = key;
    ++presetChanges;
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
    return true;
}

bool RelicProcessor::removeUserPreset(const juce::String& key, juce::String& error)
{
    const auto removed = presetLibrary().removeUser(key);

    if (removed.failed())
    {
        error = removed.getErrorMessage();
        return false;
    }

    if (presetKey == key)
        presetKey = {};

    ++presetChanges;
    return true;
}

void RelicProcessor::setPresetFavourite(const juce::String& key, bool favourite)
{
    // The favourite still shows for this session; it is just not remembered. DBG compiles to
    // nothing in release, hence the braces.
    if (presetLibrary().setFavourite(key, favourite).failed())
    {
        DBG("Relic: could not write the favourites file");
    }

    ++presetChanges;
}

} // namespace relic

/** Entry point the plugin wrappers call to construct the processor. */
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new relic::RelicProcessor();
}
