#include "MatrixVCEngine.h"

#include "engines/EngineBase/EngineFactory.h"

#include "core/params/GlobalParams.h"
#include "core/util/Denormals.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace relic
{

using dsp::EnvelopeParams;
using dsp::Oscillator;

namespace
{

constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

/** The pitch every oscillator's PITCH is measured from: middle C. */
constexpr float kReferenceNote = 60.0f;

/** Highest cutoff a voice is set to, as a fraction of the engine's own rate, and the lowest. */
constexpr float kMaxCutoffFraction = 0.45f;
constexpr float kMinCutoffHz = 16.0f;

/** Glide reaches 98 % of the interval in the set time: the RC time constant is a quarter of it. */
constexpr float kGlideTimeConstants = 4.0f;

/** Filter drive 0..100 % spans 0.5 .. 16 (five octaves), as Dream80's: low is clean, high is the
    diode ladder's own grind. */
constexpr float kMinDriveFactor = 0.5f;
constexpr float kDriveOctaves = 5.0f;

/** Oscillator 1's SHAPE bends its sine by moving the point between its two half cycles: at
    +-100 % one half takes 95 % of the period. The original's control morphs the sine through a
    lopsided shape to something near a sawtooth in either direction; this is the same idea with a
    waveform that stays continuous, so it needs no band-limiting. */
constexpr float kMaxSineSkew = 0.9f;

/** Pulse width at SHAPE +-100 %: 5 % or 95 %, the oscillator's own limits. */
constexpr float kMaxPulseSkew = 0.9f;

/** Instability at 100 % multiplies Age's drift and tolerance by this. Default 50 % is 2x: the
    original's oscillators are known for wandering further than a later polysynth's. */
constexpr float kMaxInstability = 4.0f;

/** Noise colour: the corner of the one-pole that darkens (or, subtracted, brightens) it. */
constexpr float kNoiseCornerHz = 800.0f;

/** The diode ladder loses 1 / (1 + k) of its passband as resonance k rises (DiodeLadderFilter).
    The filter's output is made up by sqrt (1 + k), half of that loss in dB, so turning resonance
    up still thins the sound, as on the original, without the level falling 25 dB at the top.
    A design choice; MatrixVCEngineTests measures the levels it gives. */
[[nodiscard]] float filterMakeup(float k) noexcept
{
    return std::sqrt(1.0f + k);
}

/** Every processor's output and each output channel meets the rails: exactly linear up to
    kRailKnee, then bending smoothly (value and slope continuous) towards kRail, which it never
    passes. In units where an oscillator at full level swings +-1. The original's amplifiers clip
    at their supply; these numbers are a design choice that leaves every normal patch untouched
    and stops a feedback patch (the ring modulator into itself, say) from growing without bound. */
constexpr float kRailKnee = 2.0f;
constexpr float kRail = 4.0f;

[[nodiscard]] float rail(float x) noexcept
{
    const auto magnitude = std::abs(x);

    if (magnitude <= kRailKnee)
        return x;

    // kRail - kRailKnee^2 / |x| meets the line at the knee with slope 1 (kRail = 2 kRailKnee).
    return std::copysign(kRail - kRailKnee * kRailKnee / magnitude, x);
}

/** The amplifier's gain is the trapezoid plus whatever is patched into its level, clamped here:
    a stacked patch can open it to twice its full gain, no further. */
constexpr float kMaxVcaGain = 2.0f;

/** The most voices any setting gives this engine; kDescriptor.maxVoices says the same. */
constexpr int kMaxEngineVoices = 32;

const EngineDescriptor kDescriptor{
    .id = "matrixvc",
    .displayName = "Matrix VC",
    .inspiredBy = "EMS VCS3 / Synthi A",
    // The original is monophonic; its later keyboard was duophonic. Two voices by default, more
    // with Extended Voices.
    .nativeVoices = 2,
    .maxVoices = kMaxEngineVoices,
    .stateVersion = 1,
    .params = {},
    .defaultOversamplingLog2 = 1,
    .controlInterval = MatrixVCEngine::kControlInterval,
};

[[nodiscard]] float midiToHz(float note) noexcept
{
    constexpr float kA4 = 440.0f;
    constexpr float kA4Note = 69.0f;
    return kA4 * std::exp2((note - kA4Note) / 12.0f);
}

[[nodiscard]] float skewedSine(float phase, float skew) noexcept
{
    const auto split = 0.5f * (1.0f + skew * kMaxSineSkew);

    if (phase < split)
        return std::sin(std::numbers::pi_v<float> * phase / split);

    return -std::sin(std::numbers::pi_v<float> * (phase - split) / (1.0f - split));
}

} // namespace

const EngineDescriptor& MatrixVCEngine::descriptor() noexcept
{
    static const EngineDescriptor d = []
    {
        auto copy = kDescriptor;
        copy.params = matrixvc::params();
        return copy;
    }();
    return d;
}

MatrixVCEngine::MatrixVCEngine()
{
    applyDefaultPatch(pins);
}

void MatrixVCEngine::applyDefaultPatch(PinMatrix& matrix) noexcept
{
    const auto set = [&](Row r, Column c, float level)
    { matrix.setPin(static_cast<int>(r), static_cast<int>(c), level); };

    matrix.clear();
    set(Row::Osc1Ramp, Column::FilterInput, 1.0f);
    set(Row::Filter, Column::EnvInput, 1.0f);
    set(Row::EnvSignal, Column::OutLeft, 1.0f);
    set(Row::EnvSignal, Column::OutRight, 1.0f);
}

// ------------------------------------------------------------------------------------------ state

juce::var MatrixVCEngine::getState() const
{
    // The default patch is no state at all: a project that never touched the pins saves exactly
    // what it did before this engine existed, and loading nothing restores the default.
    PinMatrix defaults{ matrixvc::rowNames(), matrixvc::columnNames() };
    applyDefaultPatch(defaults);
    bool isDefault = true;

    for (int r = 0; r < kNumRows && isDefault; ++r)
        for (int c = 0; c < kNumColumns && isDefault; ++c)
            isDefault = !(pins.pin(r, c) > defaults.pin(r, c)) && !(pins.pin(r, c) < defaults.pin(r, c));

    if (isDefault)
        return {};

    auto* object = new juce::DynamicObject(); // NOLINT(cppcoreguidelines-owning-memory): owned by the var
    object->setProperty("pins", pins.toVar());
    return { object };
}

bool MatrixVCEngine::setState(const juce::var& state, int version)
{
    // Version 1 is the only one so far; a later version still carries "pins" in this form.
    juce::ignoreUnused(version);

    if (state.isVoid())
    {
        applyDefaultPatch(pins);
        return true;
    }

    if (const auto* object = state.getDynamicObject(); object != nullptr && object->hasProperty("pins"))
        return pins.fromVar(object->getProperty("pins"));

    return false;
}

void MatrixVCEngine::resetState()
{
    applyDefaultPatch(pins);
}

// ------------------------------------------------------------------------------------------- setup

void MatrixVCEngine::prepare(const EnginePrepare& spec, ParameterRegistry& registry)
{
    sampleRate = spec.sampleRate;
    maxVoices = std::clamp(spec.maxVoices, 1, kDescriptor.maxVoices);
    unitSeed = spec.unitSeed;

    voices.assign(static_cast<std::size_t>(maxVoices), Voice{});

    for (int v = 0; v < maxVoices; ++v)
    {
        auto& voice = voices[static_cast<std::size_t>(v)];
        voice.noise = Rng{ dsp::unitStreamSeed("matrixvc.noise", unitSeed, v, 0) };

        // Every voice its own starting phases, so voices never start in lock-step. The pulse and
        // triangle of one oscillator share a phase: they are one oscillator's two outputs.
        const auto phase1 = voice.noise.nextUnipolar();
        const auto phase2 = voice.noise.nextUnipolar();
        const auto phase3 = voice.noise.nextUnipolar();

        voice.osc1Ramp.prepare(sampleRate);
        voice.osc1Ramp.setShape(Oscillator::Shape::Saw);
        voice.osc1Ramp.reset(phase1);

        voice.osc2Pulse.prepare(sampleRate);
        voice.osc2Pulse.setShape(Oscillator::Shape::Pulse);
        voice.osc2Pulse.reset(phase2);
        voice.osc2Triangle.prepare(sampleRate);
        voice.osc2Triangle.setShape(Oscillator::Shape::Triangle);
        voice.osc2Triangle.reset(phase2);

        voice.osc3Pulse.prepare(sampleRate);
        voice.osc3Pulse.setShape(Oscillator::Shape::Pulse);
        voice.osc3Pulse.reset(phase3);
        voice.osc3Triangle.prepare(sampleRate);
        voice.osc3Triangle.setShape(Oscillator::Shape::Triangle);
        voice.osc3Triangle.reset(phase3);

        voice.trapezoid.prepare(sampleRate);
    }

    filterGroups.assign(static_cast<std::size_t>((maxVoices + kFilterLanes - 1) / kFilterLanes),
                        dsp::DiodeLadderFilterLanes{});
    for (auto& group : filterGroups)
        group.prepare(sampleRate);

    std::vector<int> indices;
    indices.reserve(static_cast<std::size_t>(matrixvc::kNumParams) + 3);

    for (const auto& p : matrixvc::params())
        indices.push_back(registry.indexOf(p.id));

    for (const auto id : { ids::kAge, ids::kUnitSeed, ids::kGlide })
        indices.push_back(registry.indexOf(id));

    std::erase(indices, -1);
    frame.prepare(registry, indices, sampleRate);

    for (int p = 0; p < matrixvc::kNumParams; ++p)
    {
        const auto index = registry.indexOf(matrixvc::params()[static_cast<std::size_t>(p)].id);
        registryIndex[static_cast<std::size_t>(p)] = index;
        slots[static_cast<std::size_t>(p)] = index >= 0 ? frame.slotFor(index) : -1;
    }

    const auto slotOf = [&](std::string_view id)
    {
        const auto i = registry.indexOf(id);
        return i >= 0 ? frame.slotFor(i) : -1;
    };

    ageSlot = slotOf(ids::kAge);
    unitSlot = slotOf(ids::kUnitSeed);
    glideSlot = slotOf(ids::kGlide);

    age.prepare(maxVoices, unitSeed);
    drift.prepare(sampleRate, maxVoices, unitSeed);
    noteRandom = Rng{ dsp::unitStreamSeed("matrixvc.noteRandom", unitSeed, 0, 0) };

    noiseCoefficient = 1.0f - std::exp(-kTwoPi * kNoiseCornerHz / static_cast<float>(sampleRate));
    // A one-pole low-pass of white noise keeps sqrt (a / (2 - a)) of its RMS; this restores it.
    darkNoiseGain = std::sqrt((2.0f - noiseCoefficient) / noiseCoefficient);
    killStep = static_cast<float>(1.0 / (kKillSeconds * sampleRate));

    for (std::size_t p = 0; p < tickValue.size(); ++p)
        tickValue[p] = matrixvc::params()[p].defaultPlain;

    pinsCompiled = false;
    reset();
}

void MatrixVCEngine::reset() noexcept
{
    for (auto& group : filterGroups)
        group.reset();

    for (auto& voice : voices)
    {
        voice.trapezoid.reset();
        voice.noiseLowpass = 0.0f;
        voice.sources = {};
        voice.sounding = false;
        voice.gate = false;
        voice.hasPitch = false;
        voice.killGain = 1.0f;
        voice.killing = false;
    }

    drift.reset();
    controlCountdown = 0;
}

// ---------------------------------------------------------------------------------------- params

float MatrixVCEngine::param(Param p) const noexcept
{
    const auto i = static_cast<std::size_t>(matrixvc::index(p));
    const auto slot = slots[i];
    return slot < 0 ? matrixvc::params()[i].defaultPlain : frame.base(slot);
}

bool MatrixVCEngine::modulated(Param p) const noexcept
{
    return paramModulated[static_cast<std::size_t>(matrixvc::index(p))];
}

float MatrixVCEngine::modulatedValue(Param p, float offset) const noexcept
{
    const auto i = static_cast<std::size_t>(matrixvc::index(p));
    return matrixvc::params()[i].range.fromNormalised(std::clamp(modBaseNormalised[i] + offset, 0.0f, 1.0f));
}

float MatrixVCEngine::voiceValue(int v, Param p, float shared) const noexcept
{
    if (!modulated(p))
        return shared;

    const auto i = static_cast<std::size_t>(matrixvc::index(p));
    return modulatedValue(p, matrix->offset(v, registryIndex[i]));
}

float MatrixVCEngine::globalValue(Param p, float shared) const noexcept
{
    if (!modulated(p))
        return shared;

    const auto i = static_cast<std::size_t>(matrixvc::index(p));
    return modulatedValue(p, matrix->globalOffset(registryIndex[i]));
}

void MatrixVCEngine::beginBlock(const ParameterRegistry& registry,
                                const ModulationContext& blockContext) noexcept
{
    context = blockContext;
    matrix = blockContext.matrix;
    frame.snapshotTargets(registry);

    for (std::size_t p = 0; p < paramModulated.size(); ++p)
        paramModulated[p] = matrix != nullptr && matrix->isModulated(registryIndex[p]);

    if (unitSlot >= 0)
    {
        const auto seed = static_cast<std::uint32_t>(std::lround(frame.base(unitSlot)));

        if (seed != unitSeed)
        {
            unitSeed = seed;
            age.reseed(unitSeed);
            drift.reseed(unitSeed);
        }
    }

    if (ageSlot >= 0)
        age.setAgePercent(frame.base(ageSlot));

    const auto tickSeconds = static_cast<float>(kControlInterval / sampleRate);
    const auto glideSeconds = glideSlot >= 0 ? frame.base(glideSlot) : 0.0f;
    glideCoefficient =
        glideSeconds <= 0.0f ? 1.0f : 1.0f - std::exp(-tickSeconds * kGlideTimeConstants / glideSeconds);

    instabilityScale = param(Param::Instability) * 0.01f * kMaxInstability;
    filterKeyTrack = param(Param::FilterKeyTrack) * 0.01f;
    envMode = static_cast<matrixvc::EnvMode>(
        std::clamp(static_cast<int>(std::lround(param(Param::EnvMode))), 0, 2));

    // The pins change only between blocks, as the plan does.
    if (!pinsCompiled || pins.version() != compiledVersion)
        compilePins();
}

void MatrixVCEngine::compilePins() noexcept
{
    compiledVersion = pins.version();
    pinsCompiled = true;
    rowUsed = {};

    for (int c = 0; c < kNumColumns; ++c)
    {
        auto& list = pinsByColumn[static_cast<std::size_t>(c)];
        int count = 0;

        for (int r = 0; r < kNumRows; ++r)
        {
            const auto level = pins.pin(r, c);

            if (level > 0.0f || level < 0.0f)
            {
                list[static_cast<std::size_t>(count++)] = Pin{ r, level };
                rowUsed[static_cast<std::size_t>(r)] = true;
            }
        }

        pinCount[static_cast<std::size_t>(c)] = count;
    }
}

// --------------------------------------------------------------------------------------- control

void MatrixVCEngine::advanceControl() noexcept
{
    // Per-sample smoothers advance by one control interval; block-rate values are read as they are.
    for (int p = 0; p < matrixvc::kNumParams; ++p)
    {
        const auto i = static_cast<std::size_t>(p);

        if (slots[i] < 0)
            continue;

        frame.skip(slots[i], kControlInterval);
        tickValue[i] = frame.base(slots[i]);

        if (paramModulated[i])
            modBaseNormalised[i] = matrixvc::params()[i].range.toNormalised(tickValue[i]);
    }

    drift.advance(kControlInterval);

    if (matrix != nullptr)
        matrix->tick();

    stickX = globalValue(Param::StickX, tickValue[static_cast<std::size_t>(matrixvc::index(Param::StickX))]) *
             0.01f;
    stickY = globalValue(Param::StickY, tickValue[static_cast<std::size_t>(matrixvc::index(Param::StickY))]) *
             0.01f;
}

void MatrixVCEngine::updateVoiceControl(int v, Voice& voice) noexcept
{
    voice.pitch += (voice.note - voice.pitch) * glideCoefficient;

    if (matrix != nullptr)
    {
        voice.mod.set(ModSource::Env1, voice.trapezoid.value());
        voice.mod.set(ModSource::Lfo1, voice.sources[static_cast<std::size_t>(Row::Osc3Triangle)]);
        matrix->evaluateVoice(v, voice.mod.all());
    }

    const auto value = [&](Param p)
    { return voiceValue(v, p, tickValue[static_cast<std::size_t>(matrixvc::index(p))]); };

    auto& c = voice.controls;

    for (int o = 0; o < matrixvc::kNumOscillators; ++o)
    {
        const auto i = static_cast<std::size_t>(o);
        auto semitones = value(matrixvc::oscParam(o, Param::Osc1Pitch));

        if (paramOn(matrixvc::oscParam(o, Param::Osc1KeyTrack)))
            semitones += voice.pitch - kReferenceNote + voice.bend;

        const auto cents = (age.oscTuningCents(v, o) + drift.pitchOffsetCents(age, v, o)) * instabilityScale;
        c.baseHz[i] = midiToHz(kReferenceNote + semitones + 0.01f * cents);
        c.shape[i] = value(matrixvc::oscParam(o, Param::Osc1Shape)) * 0.01f;
        c.level[2 * i] = value(matrixvc::oscParam(o, Param::Osc1SineLevel)) * 0.01f;
        c.level[2 * i + 1] = value(matrixvc::oscParam(o, Param::Osc1RampLevel)) * 0.01f;
    }

    c.noiseLevel = value(Param::NoiseLevel) * 0.01f;
    c.noiseColour = value(Param::NoiseColour) * 0.01f;
    c.ringLevel = value(Param::RingLevel) * 0.01f;
    c.cutoffHz = value(Param::FilterCutoff) * age.filterCutoffRatio(v) *
                 std::exp2(filterKeyTrack * (voice.pitch - kReferenceNote) / 12.0f);
    c.resonance = std::clamp(value(Param::FilterResonance) * 0.01f * age.filterResonanceRatio(v), 0.0f, 1.0f);
    c.filterLevel = value(Param::FilterLevel) * 0.01f;
    c.signalLevel = value(Param::EnvSignalLevel) * 0.01f;
    c.trapezoidLevel = value(Param::EnvTrapezoidLevel) * 0.01f;

    filterGroup(v).setDrive(filterLane(v),
                            kMinDriveFactor * std::exp2(value(Param::FilterDrive) * 0.01f * kDriveOctaves));
    voice.velocityGain = 1.0f - value(Param::EnvVelocity) * 0.01f * (1.0f - voice.velocity);

    // Settings a pin does not move are set here, once a tick; those a pin moves, every sample.
    for (int o = 0; o < matrixvc::kNumOscillators; ++o)
    {
        const auto i = static_cast<std::size_t>(o);
        const auto pitchColumn = static_cast<std::size_t>(Column::Osc1Pitch) + i;
        const auto shapeColumn = static_cast<std::size_t>(Column::Osc1Shape) + i;

        if (pinCount[pitchColumn] == 0)
            setOscillatorFrequency(voice, o, c.baseHz[i]);

        if (pinCount[shapeColumn] == 0)
            setOscillatorShape(voice, o, c.shape[i]);
    }

    if (pinCount[static_cast<std::size_t>(Column::FilterCutoff)] == 0)
        filterGroup(v).setCutoff(filterLane(v), std::clamp(c.cutoffHz, kMinCutoffHz, maxCutoffHz()));

    if (pinCount[static_cast<std::size_t>(Column::FilterResonance)] == 0)
        filterGroup(v).setResonance(filterLane(v), c.resonance);

    configureEnvelope(v, voice);
    voice.noiseLowpass = flushDenormal(voice.noiseLowpass);
}

void MatrixVCEngine::configureEnvelope(int v, Voice& voice) noexcept
{
    const auto value = [&](Param p)
    { return voiceValue(v, p, tickValue[static_cast<std::size_t>(matrixvc::index(p))]); };

    const auto timeRatio = age.envelopeTimeRatio(v);

    // A pin into DECAY TIME scales it by up to kDecayCvOctaves either way, read once a tick from
    // the previous sample's sources.
    const auto decayCv = std::clamp(column(voice, Column::Decay), -1.0f, 1.0f);

    EnvelopeParams env;
    env.attack = value(Param::EnvAttack) * timeRatio;
    env.decay = value(Param::EnvDecay) * timeRatio * std::exp2(kDecayCvOctaves * decayCv);
    env.attackCurve = 0.0f; // the original's attack is close to linear (DSP notes)
    env.decayCurve = 1.0f;

    switch (envMode)
    {
    case matrixvc::EnvMode::Gated:
        env.sustain = 1.0f;
        env.release = env.decay;
        env.releaseCurve = 1.0f;
        break;

    case matrixvc::EnvMode::Repeat:
    case matrixvc::EnvMode::Single:
    default:
        env.trapezoid = true;
        env.hold = value(Param::EnvOn) * timeRatio;
        env.off = value(Param::EnvOff) * timeRatio;
        // Repeat cycles while the key is down; at its release the cycle in progress finishes.
        env.loop = envMode == matrixvc::EnvMode::Repeat && voice.gate;
        break;
    }

    voice.trapezoid.setParams(env);
}

float MatrixVCEngine::maxCutoffHz() const noexcept
{
    return kMaxCutoffFraction * static_cast<float>(sampleRate);
}

void MatrixVCEngine::setOscillatorFrequency(Voice& voice, int oscillator, float hz) noexcept
{
    switch (oscillator)
    {
    case 0: voice.osc1Ramp.setFrequency(hz); break;
    case 1:
        voice.osc2Pulse.setFrequency(hz);
        voice.osc2Triangle.setFrequency(hz);
        break;
    default:
        voice.osc3Pulse.setFrequency(hz);
        voice.osc3Triangle.setFrequency(hz);
        break;
    }
}

void MatrixVCEngine::setOscillatorShape(Voice& voice, int oscillator, float shape) noexcept
{
    // Oscillator 1's shape bends its sine, read per sample in render; 2 and 3 set pulse width.
    const auto width = 0.5f * (1.0f + std::clamp(shape, -1.0f, 1.0f) * kMaxPulseSkew);

    if (oscillator == 1)
        voice.osc2Pulse.setPulseWidth(width);
    else if (oscillator == 2)
        voice.osc3Pulse.setPulseWidth(width);
}

// ----------------------------------------------------------------------------------------- audio

float MatrixVCEngine::renderVoiceToFilter(int v, Voice& voice) noexcept
{
    auto& s = voice.sources;
    const auto& c = voice.controls;
    const auto at = [](Row r) { return static_cast<std::size_t>(r); };
    const auto used = [this](Row r) { return rowUsed[static_cast<std::size_t>(r)]; };

    // Control voltages patched into the oscillators: read from the previous sample's sources.
    for (int o = 0; o < matrixvc::kNumOscillators; ++o)
    {
        const auto pitchColumn = static_cast<Column>(static_cast<int>(Column::Osc1Pitch) + o);
        const auto shapeColumn = static_cast<Column>(static_cast<int>(Column::Osc1Shape) + o);

        if (pinCount[static_cast<std::size_t>(pitchColumn)] > 0)
            setOscillatorFrequency(voice,
                                   o,
                                   c.baseHz[static_cast<std::size_t>(o)] *
                                       std::exp2(kCvOctaves * column(voice, pitchColumn)));

        if (pinCount[static_cast<std::size_t>(shapeColumn)] > 0)
            setOscillatorShape(voice, o, c.shape[static_cast<std::size_t>(o)] + column(voice, shapeColumn));
    }

    // Oscillators. An output nothing is patched from is not computed, but its oscillator still
    // runs if its other output is used; oscillator 3's triangle always runs, as the LFO 1 source.
    if (used(Row::Osc1Sine) || used(Row::Osc1Ramp))
    {
        const auto phase = voice.osc1Ramp.phasePosition();
        const auto ramp = voice.osc1Ramp.nextSample();
        const auto sineShape = pinCount[static_cast<std::size_t>(Column::Osc1Shape)] > 0
                                   ? std::clamp(c.shape[0] + column(voice, Column::Osc1Shape), -1.0f, 1.0f)
                                   : c.shape[0];
        s[at(Row::Osc1Sine)] = skewedSine(phase, sineShape) * c.level[0];
        s[at(Row::Osc1Ramp)] = ramp * c.level[1];
    }

    if (used(Row::Osc2Pulse) || used(Row::Osc2Triangle))
    {
        s[at(Row::Osc2Pulse)] = voice.osc2Pulse.nextSample() * c.level[2];
        s[at(Row::Osc2Triangle)] = voice.osc2Triangle.nextSample() * c.level[3];
    }

    if (used(Row::Osc3Pulse))
        s[at(Row::Osc3Pulse)] = voice.osc3Pulse.nextSample() * c.level[4];

    s[at(Row::Osc3Triangle)] = voice.osc3Triangle.nextSample() * c.level[5];

    if (used(Row::Noise))
    {
        const auto white = voice.noise.nextBipolar();
        voice.noiseLowpass += noiseCoefficient * (white - voice.noiseLowpass);
        const auto colour = c.noiseColour;
        const auto coloured = colour < 0.0f ? white + (-colour) * (voice.noiseLowpass * darkNoiseGain - white)
                                            : white + colour * (-voice.noiseLowpass);
        s[at(Row::Noise)] = coloured * c.noiseLevel;
    }

    voice.trapezoidNow = voice.trapezoid.nextSample();
    s[at(Row::Trapezoid)] = voice.trapezoidNow * c.trapezoidLevel;
    s[at(Row::StickX)] = stickX;
    s[at(Row::StickY)] = stickY;
    s[at(Row::Keyboard)] = (voice.pitch - kReferenceNote) / (12.0f * kCvOctaves);
    s[at(Row::Velocity)] = voice.velocity;
    s[at(Row::Gate)] = voice.gate ? 1.0f : 0.0f;

    // Then the processors, each from what is patched into it now.
    if (used(Row::Ring))
        s[at(Row::Ring)] = rail(column(voice, Column::RingA) * column(voice, Column::RingB) * c.ringLevel);

    // The filter's settings and input: it runs in renderVoiceFromFilter's caller, four voices at
    // once, and its output comes back there.
    if (!used(Row::Filter))
        return 0.0f;

    auto& filter = filterGroup(v);
    const auto lane = filterLane(v);

    if (pinCount[static_cast<std::size_t>(Column::FilterCutoff)] > 0)
        filter.setCutoff(lane,
                         std::clamp(c.cutoffHz * std::exp2(kCvOctaves * column(voice, Column::FilterCutoff)),
                                    kMinCutoffHz,
                                    maxCutoffHz()));

    if (pinCount[static_cast<std::size_t>(Column::FilterResonance)] > 0)
        filter.setResonance(lane,
                            std::clamp(c.resonance + column(voice, Column::FilterResonance), 0.0f, 1.0f));

    return column(voice, Column::FilterInput);
}

void MatrixVCEngine::renderVoiceFromFilter(
    int v, Voice& voice, float filterOutput, float& left, float& right) noexcept
{
    auto& s = voice.sources;
    const auto& c = voice.controls;
    const auto at = [](Row r) { return static_cast<std::size_t>(r); };

    if (rowUsed[at(Row::Filter)])
        s[at(Row::Filter)] =
            rail(filterOutput * filterMakeup(filterGroup(v).resonanceRaw(filterLane(v))) * c.filterLevel);

    const auto vca = std::clamp(
        voice.trapezoidNow * voice.velocityGain + column(voice, Column::EnvLevel), 0.0f, kMaxVcaGain);
    s[at(Row::EnvSignal)] = rail(column(voice, Column::EnvInput) * vca * c.signalLevel);

    left = rail(column(voice, Column::OutLeft));
    right = rail(column(voice, Column::OutRight));
}

void MatrixVCEngine::render(std::span<float> left, std::span<float> right) noexcept
{
    const auto n = static_cast<int>(std::min(left.size(), right.size()));
    int position = 0;

    while (position < n)
    {
        if (controlCountdown == 0)
        {
            advanceControl();

            for (int v = 0; v < maxVoices; ++v)
                if (auto& voice = voices[static_cast<std::size_t>(v)]; voice.sounding)
                    updateVoiceControl(v, voice);

            controlCountdown = kControlInterval;
        }

        const auto length = std::min(controlCountdown, n - position);

        // Sample by sample, and in each sample voice by voice in voice order, as before the filters
        // were grouped: every voice's output adds into the block in the same order, so the
        // grouping cannot change the sum's rounding.
        std::array<bool, kMaxEngineVoices> active{};
        std::array<float, kMaxEngineVoices> gainLeft{};
        std::array<float, kMaxEngineVoices> gainRight{};

        for (int v = 0; v < maxVoices; ++v)
        {
            const auto& voice = voices[static_cast<std::size_t>(v)];
            const auto i = static_cast<std::size_t>(v);
            active[i] = voice.sounding;

            const auto gain = kVoiceGain * age.vcaGainRatio(v);
            gainLeft[i] = gain * voice.panLeft;
            gainRight[i] = gain * voice.panRight;
        }

        const auto filterUsed = rowUsed[static_cast<std::size_t>(Row::Filter)];
        const auto groups = static_cast<int>(filterGroups.size());

        for (int i = 0; i < length; ++i)
        {
            const auto at = static_cast<std::size_t>(position) + static_cast<std::size_t>(i);

            for (int g = 0; g < groups; ++g)
            {
                const auto first = g * kFilterLanes;
                const auto last = std::min(first + kFilterLanes, maxVoices);

                // A lane with no voice sounding gets silence; its filter is cleared when a voice
                // starts on it (startVoice), so what it does meanwhile is never heard.
                std::array<float, kFilterLanes> filterInput{};
                auto anyActive = false;

                for (int v = first; v < last; ++v)
                {
                    if (!active[static_cast<std::size_t>(v)])
                        continue;

                    anyActive = true;
                    filterInput[static_cast<std::size_t>(v - first)] =
                        renderVoiceToFilter(v, voices[static_cast<std::size_t>(v)]);
                }

                if (!anyActive)
                    continue;

                std::array<float, kFilterLanes> filterOutput{};
                if (filterUsed)
                    filterGroups[static_cast<std::size_t>(g)]
                        .processSample(dsp::FloatLanes::load_unaligned(filterInput.data()))
                        .store_unaligned(filterOutput.data());

                for (int v = first; v < last; ++v)
                {
                    const auto vi = static_cast<std::size_t>(v);
                    if (!active[vi])
                        continue;

                    auto& voice = voices[vi];
                    float l = 0.0f;
                    float r = 0.0f;
                    renderVoiceFromFilter(v, voice, filterOutput[static_cast<std::size_t>(v - first)], l, r);

                    if (voice.killing)
                    {
                        voice.killGain = std::max(0.0f, voice.killGain - killStep);
                        l *= voice.killGain;
                        r *= voice.killGain;
                    }

                    left[at] += l * gainLeft[vi];
                    right[at] += r * gainRight[vi];
                }
            }
        }

        for (int v = 0; v < maxVoices; ++v)
            if (active[static_cast<std::size_t>(v)])
                finishVoiceIfDone(voices[static_cast<std::size_t>(v)]);

        position += length;
        controlCountdown -= length;
    }
}

void MatrixVCEngine::finishVoiceIfDone(Voice& voice) noexcept
{
    // A voice lasts while its key is down or its trapezoid runs; then it fades in kKillSeconds,
    // so a patch that bypasses the envelope does not end with a click.
    if (!voice.killing && !voice.gate && !voice.trapezoid.active())
        voice.killing = true;

    if (voice.killing && voice.killGain <= 0.0f)
    {
        voice.sounding = false;
        voice.killing = false;
        voice.killGain = 1.0f;
    }
}

int MatrixVCEngine::soundingVoiceCount() const noexcept
{
    return static_cast<int>(
        std::count_if(voices.begin(), voices.end(), [](const Voice& v) { return v.sounding; }));
}

// ---------------------------------------------------------------------------------------- voices

void MatrixVCEngine::startVoice(int slot, const VoiceStart& start) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    const bool wasSounding = voice.sounding;

    voice.note = static_cast<float>(start.note) + 0.01f * start.detuneCents;

    if (!start.glide || !voice.hasPitch || glideCoefficient >= 1.0f)
        voice.pitch = voice.note;

    voice.hasPitch = true;
    voice.velocity = start.velocity;
    voice.bend = start.expression.bendSemitones;

    voice.mod.start(voice.note, start.velocity, start.unisonPosition, noteRandom.nextUnipolar());
    voice.mod.setExpression(start.expression.bend, start.expression.pressure, start.expression.slide);

    if (matrix != nullptr)
        matrix->noteStarted(slot);

    // Constant-power pan scaled so the centre is unity: the outputs are patched, not panned.
    const auto angle = (std::clamp(start.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * std::numbers::pi_v<float>;
    voice.panLeft = std::numbers::sqrt2_v<float> * std::cos(angle);
    voice.panRight = std::numbers::sqrt2_v<float> * std::sin(angle);

    voice.killing = false;
    voice.killGain = 1.0f;

    if (!wasSounding)
    {
        // A voice at rest starts clean: no ringing filter or stale feedback from its last note.
        filterGroup(slot).resetLane(filterLane(slot));
        voice.sources = {};
        voice.noiseLowpass = 0.0f;
        voice.trapezoid.reset();
    }

    voice.gate = true;
    voice.sounding = true;
    updateVoiceControl(slot, voice);

    if (!(start.legato && wasSounding))
        voice.trapezoid.gateOn();
}

void MatrixVCEngine::releaseVoice(int slot, float) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.gate = false;

    // Single and Repeat ignore the key's release (Envelope's trapezoid mode); Repeat stops
    // looping at the next tick. Gated releases into its decay now.
    voice.trapezoid.gateOff();
}

void MatrixVCEngine::killVoice(int slot) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.gate = false;
    voice.killing = voice.sounding;
}

void MatrixVCEngine::setVoiceExpression(int slot, const NoteExpression& expression) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.bend = expression.bendSemitones;
    voice.mod.setExpression(expression.bend, expression.pressure, expression.slide);
}

bool MatrixVCEngine::isVoiceSounding(int slot) const noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return false;

    return voices[static_cast<std::size_t>(slot)].sounding;
}

RELIC_REGISTER_ENGINE(MatrixVCEngine)

} // namespace relic
