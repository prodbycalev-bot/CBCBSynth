#include "SixteenStepsEngine.h"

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

/** Filter drive 0..100 % spans 0.5 .. 16 (five octaves), as Dream80's ladder. */
constexpr float kMinDriveFactor = 0.5f;
constexpr float kDriveOctaves = 5.0f;

/** Noise colour: the corner of the one-pole that darkens (or, subtracted, brightens) it. As
    Matrix VC's. */
constexpr float kNoiseCornerHz = 800.0f;

/** The transistor ladder's passband falls to 1 / (1 + k) as resonance k rises. Its output is made
    up by sqrt (1 + k), half of that loss in dB, as Matrix VC does for its diode ladder: more
    resonance still thins the sound, as on the original, without the level falling 14 dB at the
    point of self-oscillation. A design choice; SixteenStepsTests measures the level it gives. */
[[nodiscard]] float filterMakeup(float k) noexcept
{
    return std::sqrt(1.0f + k);
}

/** Every processor's output and each output channel meets the rails, as on Matrix VC: exactly
    linear up to kRailKnee, then bending smoothly towards kRail, which it never passes. */
constexpr float kRailKnee = 2.0f;
constexpr float kRail = 4.0f;

[[nodiscard]] float rail(float x) noexcept
{
    const auto magnitude = std::abs(x);

    if (magnitude <= kRailKnee)
        return x;

    return std::copysign(kRail - kRailKnee * kRailKnee / magnitude, x);
}

/** The amplifier's gain is AMP GAIN plus what is patched into AMP LEVEL, clamped here: a stacked
    patch can open it to twice its full gain, no further. */
constexpr float kMaxAmpGain = 2.0f;

/** SEQ QUANTIZE rounds row A to this many steps per unit: through a full pin into a pitch
    (kCvOctaves = 4), one semitone each. */
constexpr float kQuantizeSteps = 48.0f;

/** SEQ SLEW at 100 % glides across the whole step: the RC time constant is a quarter of it. */
constexpr float kSlewTimeConstants = 4.0f;

/** The host's tempo is trusted within these bounds; outside them (a host reporting 0) the
    sequencer runs at the nearer bound. */
constexpr double kMinBpm = 20.0;
constexpr double kMaxBpm = 999.0;

/** The most voices any setting gives this engine; kDescriptor.maxVoices says the same. */
constexpr int kMaxEngineVoices = 32;

const EngineDescriptor kDescriptor{
    .id = "sixteensteps",
    .displayName = "Sixteen Steps",
    .inspiredBy = "ARP 2500",
    // The original is a modular whose two keyboards each played one or two voices. Four voices by
    // default, so a held chord can run through the sequencer; more with Extended Voices.
    .nativeVoices = 4,
    .maxVoices = kMaxEngineVoices,
    .stateVersion = 1,
    .params = {},
    .defaultOversamplingLog2 = 1,
    .controlInterval = SixteenStepsEngine::kControlInterval,
};

[[nodiscard]] float midiToHz(float note) noexcept
{
    constexpr float kA4 = 440.0f;
    constexpr float kA4Note = 69.0f;
    return kA4 * std::exp2((note - kA4Note) / 12.0f);
}

[[nodiscard]] bool sameCells(const PinMatrix& a, const PinMatrix& b) noexcept
{
    for (int r = 0; r < a.rows(); ++r)
        for (int c = 0; c < a.columns(); ++c)
            if (a.pin(r, c) > b.pin(r, c) || a.pin(r, c) < b.pin(r, c))
                return false;

    return true;
}

} // namespace

const EngineDescriptor& SixteenStepsEngine::descriptor() noexcept
{
    static const EngineDescriptor d = []
    {
        auto copy = kDescriptor;
        copy.params = sixteensteps::params();
        return copy;
    }();
    return d;
}

SixteenStepsEngine::SixteenStepsEngine()
{
    applyDefaultPatch(pins);
    applyDefaultPattern(pattern);
}

void SixteenStepsEngine::applyDefaultPatch(PinMatrix& matrix) noexcept
{
    const auto set = [&](Row r, Column c, float level)
    { matrix.setPin(static_cast<int>(r), static_cast<int>(c), level); };

    matrix.clear();
    set(Row::Osc1Saw, Column::FilterInput, 1.0f);
    set(Row::Filter, Column::AmpInput, 1.0f);
    set(Row::Env1, Column::AmpLevel, 1.0f);
    set(Row::Amp, Column::OutLeft, 1.0f);
    set(Row::Amp, Column::OutRight, 1.0f);
}

void SixteenStepsEngine::applyDefaultPattern(PinMatrix& steps) noexcept
{
    steps.clear();

    for (int s = 0; s < kNumSteps; ++s)
        steps.setPin(static_cast<int>(Lane::Gate), s, 1.0f);
}

// ------------------------------------------------------------------------------------------ state

juce::var SixteenStepsEngine::getState() const
{
    // The default patch and pattern are no state at all, as on Matrix VC: each is written only
    // when it differs from its default.
    PinMatrix defaultPins{ sixteensteps::rowNames(), sixteensteps::columnNames() };
    applyDefaultPatch(defaultPins);
    PinMatrix defaultSteps{ sixteensteps::laneNames(), sixteensteps::stepNames() };
    applyDefaultPattern(defaultSteps);

    const auto pinsDefault = sameCells(pins, defaultPins);
    const auto stepsDefault = sameCells(pattern, defaultSteps);

    if (pinsDefault && stepsDefault)
        return {};

    auto* object = new juce::DynamicObject(); // NOLINT(cppcoreguidelines-owning-memory): owned by the var

    if (!pinsDefault)
        object->setProperty("pins", pins.toVar());

    if (!stepsDefault)
        object->setProperty("steps", pattern.toVar());

    return { object };
}

bool SixteenStepsEngine::setState(const juce::var& state, int version)
{
    // Version 1 is the only one so far.
    juce::ignoreUnused(version);

    if (state.isVoid())
    {
        resetState();
        return true;
    }

    const auto* object = state.getDynamicObject();

    if (object == nullptr || !(object->hasProperty("pins") || object->hasProperty("steps")))
        return false;

    // Read both into scratch tables first, so a state that fails either changes neither.
    PinMatrix nextPins{ sixteensteps::rowNames(), sixteensteps::columnNames() };
    PinMatrix nextSteps{ sixteensteps::laneNames(), sixteensteps::stepNames() };
    applyDefaultPatch(nextPins);
    applyDefaultPattern(nextSteps);

    if (object->hasProperty("pins") && !nextPins.fromVar(object->getProperty("pins")))
        return false;

    if (object->hasProperty("steps") && !nextSteps.fromVar(object->getProperty("steps")))
        return false;

    if (object->hasProperty("pins"))
        pins.fromVar(object->getProperty("pins"));
    else
        applyDefaultPatch(pins);

    if (object->hasProperty("steps"))
        pattern.fromVar(object->getProperty("steps"));
    else
        applyDefaultPattern(pattern);

    return true;
}

void SixteenStepsEngine::resetState()
{
    applyDefaultPatch(pins);
    applyDefaultPattern(pattern);
}

// ------------------------------------------------------------------------------------------- setup

void SixteenStepsEngine::prepare(const EnginePrepare& spec, ParameterRegistry& registry)
{
    sampleRate = spec.sampleRate;
    maxVoices = std::clamp(spec.maxVoices, 1, kDescriptor.maxVoices);
    unitSeed = spec.unitSeed;

    voices.assign(static_cast<std::size_t>(maxVoices), Voice{});

    for (int v = 0; v < maxVoices; ++v)
    {
        auto& voice = voices[static_cast<std::size_t>(v)];
        voice.noise = Rng{ dsp::unitStreamSeed("sixteensteps.noise", unitSeed, v, 0) };

        // Every voice its own starting phases, so voices never start in lock-step. The two outputs
        // of one oscillator share a phase: they are one core's two waveforms.
        const auto phase1 = voice.noise.nextUnipolar();
        const auto phase2 = voice.noise.nextUnipolar();
        const auto phase3 = voice.noise.nextUnipolar();

        const auto setUp = [this](Oscillator& osc, Oscillator::Shape shape, float phase)
        {
            osc.prepare(sampleRate);
            osc.setShape(shape);
            osc.reset(phase);
        };

        setUp(voice.osc1Saw, Oscillator::Shape::Saw, phase1);
        setUp(voice.osc1Pulse, Oscillator::Shape::Pulse, phase1);
        setUp(voice.osc2Saw, Oscillator::Shape::Saw, phase2);
        setUp(voice.osc2Pulse, Oscillator::Shape::Pulse, phase2);
        setUp(voice.osc3Triangle, Oscillator::Shape::Triangle, phase3);
        setUp(voice.osc3Sine, Oscillator::Shape::Sine, phase3);

        voice.env1.prepare(sampleRate);
        voice.env2.prepare(sampleRate);
    }

    filterGroups.assign(static_cast<std::size_t>((maxVoices + kFilterLanes - 1) / kFilterLanes),
                        dsp::LadderFilterLanes{});
    for (auto& group : filterGroups)
        group.prepare(sampleRate);

    std::vector<int> indices;
    indices.reserve(static_cast<std::size_t>(sixteensteps::kNumParams) + 3);

    for (const auto& p : sixteensteps::params())
        indices.push_back(registry.indexOf(p.id));

    for (const auto id : { ids::kAge, ids::kUnitSeed, ids::kGlide })
        indices.push_back(registry.indexOf(id));

    std::erase(indices, -1);
    frame.prepare(registry, indices, sampleRate);

    for (int p = 0; p < sixteensteps::kNumParams; ++p)
    {
        const auto index = registry.indexOf(sixteensteps::params()[static_cast<std::size_t>(p)].id);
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
    noteRandom = Rng{ dsp::unitStreamSeed("sixteensteps.noteRandom", unitSeed, 0, 0) };
    sequencerRandom = Rng{ dsp::unitStreamSeed("sixteensteps.sequencer", unitSeed, 0, 0) };

    noiseCoefficient = 1.0f - std::exp(-kTwoPi * kNoiseCornerHz / static_cast<float>(sampleRate));
    // A one-pole low-pass of white noise keeps sqrt (a / (2 - a)) of its RMS; this restores it.
    darkNoiseGain = std::sqrt((2.0f - noiseCoefficient) / noiseCoefficient);
    killStep = static_cast<float>(1.0 / (kKillSeconds * sampleRate));

    for (std::size_t p = 0; p < tickValue.size(); ++p)
        tickValue[p] = sixteensteps::params()[p].defaultPlain;

    pinsCompiled = false;
    patternCompiled = false;
    readSwitches();
    compilePattern();
    reset();
}

void SixteenStepsEngine::reset() noexcept
{
    for (auto& group : filterGroups)
        group.reset();

    for (auto& voice : voices)
    {
        voice.env1.reset();
        voice.env2.reset();
        voice.envelopesOpen = false;
        voice.noiseLowpass = 0.0f;
        voice.holdPhase = 0.0f;
        voice.holdValue = 0.0f;
        voice.sources = {};
        voice.sounding = false;
        voice.gate = false;
        voice.hasPitch = false;
        voice.killGain = 1.0f;
        voice.killing = false;
    }

    sequencer = Sequencer{};
    drift.reset();
    controlCountdown = 0;
}

// ---------------------------------------------------------------------------------------- params

float SixteenStepsEngine::param(Param p) const noexcept
{
    const auto i = static_cast<std::size_t>(sixteensteps::index(p));
    const auto slot = slots[i];
    return slot < 0 ? sixteensteps::params()[i].defaultPlain : frame.base(slot);
}

int SixteenStepsEngine::paramChoice(Param p, int maxIndex) const noexcept
{
    return std::clamp(static_cast<int>(std::lround(param(p))), 0, maxIndex);
}

bool SixteenStepsEngine::modulated(Param p) const noexcept
{
    return paramModulated[static_cast<std::size_t>(sixteensteps::index(p))];
}

float SixteenStepsEngine::modulatedValue(Param p, float offset) const noexcept
{
    const auto i = static_cast<std::size_t>(sixteensteps::index(p));
    return sixteensteps::params()[i].range.fromNormalised(
        std::clamp(modBaseNormalised[i] + offset, 0.0f, 1.0f));
}

float SixteenStepsEngine::voiceValue(int v, Param p, float shared) const noexcept
{
    if (!modulated(p))
        return shared;

    const auto i = static_cast<std::size_t>(sixteensteps::index(p));
    return modulatedValue(p, matrix->offset(v, registryIndex[i]));
}

float SixteenStepsEngine::globalValue(Param p, float shared) const noexcept
{
    if (!modulated(p))
        return shared;

    const auto i = static_cast<std::size_t>(sixteensteps::index(p));
    return modulatedValue(p, matrix->globalOffset(registryIndex[i]));
}

void SixteenStepsEngine::beginBlock(const ParameterRegistry& registry,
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

    readSwitches();

    // The pins and the pattern change only between blocks, as the plan does.
    if (!pinsCompiled || pins.version() != compiledVersion)
        compilePins();

    if (!patternCompiled || pattern.version() != compiledPatternVersion)
        compilePattern();
}

void SixteenStepsEngine::readSwitches() noexcept
{
    // The sequencer's switches, read once a block, and at prepare() so a note that arrives before
    // the first block restarts the sequence as the parameters say.
    sequencerRunning = paramOn(Param::SeqRun);
    sequencerGatesEnvelopes = paramOn(Param::SeqGatesEnvelopes);
    quantizeRowA = paramOn(Param::SeqQuantize);
    keyReset = paramOn(Param::SeqKeyReset);
    sequenceLength = paramChoice(Param::SeqLength, kNumSteps);
    sequenceLength = std::max(sequenceLength, 1);
    direction = static_cast<sixteensteps::Direction>(paramChoice(Param::SeqDirection, 3));
    holdFollowsSequencer =
        paramChoice(Param::HoldClock, 1) == static_cast<int>(sixteensteps::HoldClock::Sequencer);
}

void SixteenStepsEngine::compilePins() noexcept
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

void SixteenStepsEngine::compilePattern() noexcept
{
    compiledPatternVersion = pattern.version();
    patternCompiled = true;

    for (int s = 0; s < kNumSteps; ++s)
    {
        const auto i = static_cast<std::size_t>(s);

        for (std::size_t lane = 0; lane < compiledRows.size(); ++lane)
            compiledRows[lane][i] = pattern.pin(static_cast<int>(lane), s);

        compiledGate[i] = pattern.pin(static_cast<int>(Lane::Gate), s) > 0.5f;
    }
}

// --------------------------------------------------------------------------------------- control

void SixteenStepsEngine::advanceControl() noexcept
{
    // Per-sample smoothers advance by one control interval; block-rate values are read as they are.
    for (int p = 0; p < sixteensteps::kNumParams; ++p)
    {
        const auto i = static_cast<std::size_t>(p);

        if (slots[i] < 0)
            continue;

        frame.skip(slots[i], kControlInterval);
        tickValue[i] = frame.base(slots[i]);

        if (paramModulated[i])
            modBaseNormalised[i] = sixteensteps::params()[i].range.toNormalised(tickValue[i]);
    }

    drift.advance(kControlInterval);

    if (matrix != nullptr)
        matrix->tick();

    // The sequencer's clock, gate and slew: global, so from the global modulation.
    if (paramOn(Param::SeqSync))
    {
        const auto bpm = std::clamp(context.bpm, kMinBpm, kMaxBpm);
        const auto division = static_cast<sixteensteps::Division>(
            paramChoice(Param::SeqDivision, static_cast<int>(sixteensteps::Division::Count) - 1));
        stepsPerSecond = bpm / 60.0 * static_cast<double>(sixteensteps::stepsPerBeat(division));
    }
    else
    {
        stepsPerSecond = static_cast<double>(globalValue(Param::SeqRate, tick(Param::SeqRate)));
    }

    gateLength = static_cast<double>(globalValue(Param::SeqGateLength, tick(Param::SeqGateLength))) * 0.01;

    const auto slew = globalValue(Param::SeqSlew, tick(Param::SeqSlew)) * 0.01f;
    const auto stepSeconds = static_cast<float>(1.0 / std::max(stepsPerSecond, 1.0e-3));
    const auto timeConstant = slew * stepSeconds / kSlewTimeConstants;
    slewCoefficient = timeConstant <= 0.0f
                          ? 1.0f
                          : 1.0f - std::exp(-1.0f / (timeConstant * static_cast<float>(sampleRate)));

    for (auto& out : sequencer.output)
        out = flushDenormal(out);
}

void SixteenStepsEngine::updateVoiceControl(int v, Voice& voice) noexcept
{
    voice.pitch += (voice.note - voice.pitch) * glideCoefficient;

    if (matrix != nullptr)
    {
        voice.mod.set(ModSource::Env1, voice.env1.value());
        voice.mod.set(ModSource::Env2, voice.env2.value());
        voice.mod.set(ModSource::Lfo1, voice.sources[static_cast<std::size_t>(Row::Osc3Triangle)]);
        matrix->evaluateVoice(v, voice.mod.all());
    }

    const auto value = [&](Param p) { return voiceValue(v, p, tick(p)); };
    auto& c = voice.controls;

    constexpr std::array<Param, 3> kPitch{ Param::Osc1Pitch, Param::Osc2Pitch, Param::Osc3Pitch };
    constexpr std::array<Param, 3> kKeyTrack{ Param::Osc1KeyTrack, Param::Osc2KeyTrack, Param::Osc3KeyTrack };

    for (int o = 0; o < 3; ++o)
    {
        const auto i = static_cast<std::size_t>(o);
        auto semitones = value(kPitch[i]);

        if (paramOn(kKeyTrack[i]))
            semitones += voice.pitch - kReferenceNote + voice.bend;

        const auto cents = age.oscTuningCents(v, o) + drift.pitchOffsetCents(age, v, o);
        c.baseHz[i] = midiToHz(kReferenceNote + semitones + 0.01f * cents);
    }

    c.width[0] = value(Param::Osc1Width) * 0.01f;
    c.width[1] = value(Param::Osc2Width) * 0.01f;

    constexpr std::array<Param, 6> kLevels{ Param::Osc1SawLevel,      Param::Osc1PulseLevel,
                                            Param::Osc2SawLevel,      Param::Osc2PulseLevel,
                                            Param::Osc3TriangleLevel, Param::Osc3SineLevel };
    for (std::size_t i = 0; i < kLevels.size(); ++i)
        c.level[i] = value(kLevels[i]) * 0.01f;

    c.noiseLevel = value(Param::NoiseLevel) * 0.01f;
    c.noiseColour = value(Param::NoiseColour) * 0.01f;
    c.ringLevel = value(Param::RingLevel) * 0.01f;
    c.cutoffHz = value(Param::FilterCutoff) * age.filterCutoffRatio(v) *
                 std::exp2(value(Param::FilterKeyTrack) * 0.01f * (voice.pitch - kReferenceNote) / 12.0f);
    c.resonance = std::clamp(value(Param::FilterResonance) * 0.01f * age.filterResonanceRatio(v), 0.0f, 1.0f);
    c.filterLevel = value(Param::FilterLevel) * 0.01f;
    c.ampGain = value(Param::AmpGain) * 0.01f;
    c.holdIncrement = value(Param::HoldRate) / static_cast<float>(sampleRate);

    filterGroup(v).setDrive(filterLane(v),
                            kMinDriveFactor * std::exp2(value(Param::FilterDrive) * 0.01f * kDriveOctaves));
    voice.velocityGain = 1.0f - value(Param::AmpVelocity) * 0.01f * (1.0f - voice.velocity);

    // Settings a pin does not move are set here, once a tick; those a pin moves, every sample.
    if (!patched(Column::Osc1Pitch))
    {
        voice.osc1Saw.setFrequency(c.baseHz[0]);
        voice.osc1Pulse.setFrequency(c.baseHz[0]);
    }

    if (!patched(Column::Osc2Pitch))
    {
        voice.osc2Saw.setFrequency(c.baseHz[1]);
        voice.osc2Pulse.setFrequency(c.baseHz[1]);
    }

    if (!patched(Column::Osc3Pitch))
    {
        voice.osc3Triangle.setFrequency(c.baseHz[2]);
        voice.osc3Sine.setFrequency(c.baseHz[2]);
    }

    if (!patched(Column::Osc1Width))
        voice.osc1Pulse.setPulseWidth(c.width[0]);

    if (!patched(Column::Osc2Width))
        voice.osc2Pulse.setPulseWidth(c.width[1]);

    if (!patched(Column::FilterCutoff))
        filterGroup(v).setCutoff(filterLane(v), std::clamp(c.cutoffHz, kMinCutoffHz, maxCutoffHz()));

    if (!patched(Column::FilterResonance))
        filterGroup(v).setResonance(filterLane(v), c.resonance);

    configureEnvelopes(v, voice);
    voice.noiseLowpass = flushDenormal(voice.noiseLowpass);
}

void SixteenStepsEngine::configureEnvelopes(int v, Voice& voice) noexcept
{
    const auto value = [&](Param p) { return voiceValue(v, p, tick(p)); };
    const auto timeRatio = age.envelopeTimeRatio(v);

    EnvelopeParams env;
    env.attack = value(Param::Env1Attack) * timeRatio;
    env.decay = value(Param::Env1Decay) * timeRatio;
    env.sustain = value(Param::Env1Sustain) * 0.01f;
    env.release = value(Param::Env1Release) * timeRatio;
    voice.env1.setParams(env);

    env.attack = value(Param::Env2Attack) * timeRatio;
    env.decay = value(Param::Env2Decay) * timeRatio;
    env.sustain = value(Param::Env2Sustain) * 0.01f;
    env.release = value(Param::Env2Release) * timeRatio;
    voice.env2.setParams(env);
}

float SixteenStepsEngine::maxCutoffHz() const noexcept
{
    return kMaxCutoffFraction * static_cast<float>(sampleRate);
}

// ------------------------------------------------------------------------------------- sequencer

float SixteenStepsEngine::stepTarget(int lane, int step) const noexcept
{
    const auto value = compiledRows[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];

    if (lane == static_cast<int>(Lane::A) && quantizeRowA)
        return std::round(value * kQuantizeSteps) / kQuantizeSteps;

    return value;
}

void SixteenStepsEngine::restartSequencer() noexcept
{
    sequencer.phase = 0.0;
    sequencer.pingPongDirection = 1;
    sequencer.step = direction == sixteensteps::Direction::Backward ? sequenceLength - 1 : 0;
    sequencer.gateHigh = stepPlays(sequencer.step);
}

void SixteenStepsEngine::moveToNextStep() noexcept
{
    auto& s = sequencer;
    const auto length = sequenceLength;

    switch (direction)
    {
    case sixteensteps::Direction::Backward:
        s.step = s.step <= 0 || s.step >= length ? length - 1 : s.step - 1;
        break;

    case sixteensteps::Direction::PingPong:
        if (length <= 1)
        {
            s.step = 0;
            break;
        }

        if (s.step + s.pingPongDirection >= length || s.step + s.pingPongDirection < 0)
            s.pingPongDirection = -s.pingPongDirection;

        s.step = std::clamp(s.step + s.pingPongDirection, 0, length - 1);
        break;

    case sixteensteps::Direction::Random:
        s.step = std::min(static_cast<int>(sequencerRandom.nextUnipolar() * static_cast<float>(length)),
                          length - 1);
        break;

    case sixteensteps::Direction::Forward:
    default: s.step = s.step + 1 >= length ? 0 : s.step + 1; break;
    }
}

void SixteenStepsEngine::advanceSequencer() noexcept
{
    auto& s = sequencer;
    s.stepped = false;
    s.gateFell = false;

    if (!sequencerRunning)
        return;

    s.phase += stepsPerSecond / sampleRate;

    if (s.phase >= 1.0)
    {
        s.phase = std::min(s.phase - 1.0, 0.999999);
        moveToNextStep();
        s.stepped = true;
    }

    const auto wasHigh = s.gateHigh;
    s.gateHigh = stepPlays(s.step) && (gateLength >= 1.0 || s.phase < gateLength);
    s.gateFell = wasHigh && !s.gateHigh;

    for (std::size_t lane = 0; lane < s.output.size(); ++lane)
        s.output[lane] += slewCoefficient * (stepTarget(static_cast<int>(lane), s.step) - s.output[lane]);
}

void SixteenStepsEngine::gateEnvelopes(Voice& voice) const noexcept
{
    // Only a held key follows the sequencer's gate; a released voice runs out its release.
    if (!voice.gate || !sequencerRunning || !sequencerGatesEnvelopes)
        return;

    if (sequencer.stepped && sequencer.gateHigh)
    {
        voice.env1.gateOn();
        voice.env2.gateOn();
        voice.envelopesOpen = true;
    }
    else if (sequencer.gateFell && voice.envelopesOpen)
    {
        voice.env1.gateOff();
        voice.env2.gateOff();
        voice.envelopesOpen = false;
    }
}

// ----------------------------------------------------------------------------------------- audio

float SixteenStepsEngine::renderVoiceToFilter(int v, Voice& voice) noexcept
{
    auto& s = voice.sources;
    const auto& c = voice.controls;
    const auto at = [](Row r) { return static_cast<std::size_t>(r); };

    // Control voltages patched into the oscillators: read from the previous sample's sources.
    if (patched(Column::Osc1Pitch))
    {
        const auto hz = c.baseHz[0] * std::exp2(kCvOctaves * column(voice, Column::Osc1Pitch));
        voice.osc1Saw.setFrequency(hz);
        voice.osc1Pulse.setFrequency(hz);
    }

    if (patched(Column::Osc2Pitch))
    {
        const auto hz = c.baseHz[1] * std::exp2(kCvOctaves * column(voice, Column::Osc2Pitch));
        voice.osc2Saw.setFrequency(hz);
        voice.osc2Pulse.setFrequency(hz);
    }

    if (patched(Column::Osc3Pitch))
    {
        const auto hz = c.baseHz[2] * std::exp2(kCvOctaves * column(voice, Column::Osc3Pitch));
        voice.osc3Triangle.setFrequency(hz);
        voice.osc3Sine.setFrequency(hz);
    }

    if (patched(Column::Osc1Width))
        voice.osc1Pulse.setPulseWidth(c.width[0] + kWidthPerCv * column(voice, Column::Osc1Width));

    if (patched(Column::Osc2Width))
        voice.osc2Pulse.setPulseWidth(c.width[1] + kWidthPerCv * column(voice, Column::Osc2Width));

    // Oscillators. A core runs when either of its outputs is patched, or, for oscillator 1, when
    // oscillator 2 is synced to it; oscillator 3's triangle always runs, as the LFO 1 source.
    const auto osc2Runs = used(Row::Osc2Saw) || used(Row::Osc2Pulse);
    const auto sync = osc2Runs && paramOn(Param::Osc2Sync);

    if (used(Row::Osc1Saw) || used(Row::Osc1Pulse) || sync)
    {
        s[at(Row::Osc1Saw)] = voice.osc1Saw.nextSample() * c.level[0];
        s[at(Row::Osc1Pulse)] = voice.osc1Pulse.nextSample() * c.level[1];
    }

    if (osc2Runs)
    {
        if (sync && voice.osc1Saw.wrapped())
        {
            const auto since = voice.osc1Saw.samplesSinceWrap();
            voice.osc2Saw.sync(Oscillator::SyncMode::Hard, since);
            voice.osc2Pulse.sync(Oscillator::SyncMode::Hard, since);
        }

        s[at(Row::Osc2Saw)] = voice.osc2Saw.nextSample() * c.level[2];
        s[at(Row::Osc2Pulse)] = voice.osc2Pulse.nextSample() * c.level[3];
    }

    s[at(Row::Osc3Triangle)] = voice.osc3Triangle.nextSample() * c.level[4];

    if (used(Row::Osc3Sine))
        s[at(Row::Osc3Sine)] = voice.osc3Sine.nextSample() * c.level[5];

    if (used(Row::Noise))
    {
        const auto white = voice.noise.nextBipolar();
        voice.noiseLowpass += noiseCoefficient * (white - voice.noiseLowpass);
        const auto colour = c.noiseColour;
        const auto coloured = colour < 0.0f ? white + (-colour) * (voice.noiseLowpass * darkNoiseGain - white)
                                            : white + colour * (-voice.noiseLowpass);
        s[at(Row::Noise)] = coloured * c.noiseLevel;
    }

    s[at(Row::Env1)] = voice.env1.nextSample();
    s[at(Row::Env2)] = voice.env2.nextSample();
    s[at(Row::SeqA)] = sequencer.output[0];
    s[at(Row::SeqB)] = sequencer.output[1];
    s[at(Row::SeqC)] = sequencer.output[2];

    // The sample-and-hold: with nothing patched into it, it samples its own noise, as the
    // original's was wired to its noise source until something was patched in.
    if (used(Row::SampleHold))
    {
        auto sample = false;

        if (holdFollowsSequencer)
        {
            sample = sequencer.stepped;
        }
        else
        {
            voice.holdPhase += c.holdIncrement;

            if (voice.holdPhase >= 1.0f)
            {
                voice.holdPhase -= std::floor(voice.holdPhase);
                sample = true;
            }
        }

        if (sample)
            voice.holdValue =
                patched(Column::HoldInput) ? column(voice, Column::HoldInput) : voice.noise.nextBipolar();

        s[at(Row::SampleHold)] = voice.holdValue;
    }

    // Then the processors, each from what is patched into it now.
    if (used(Row::Ring))
        s[at(Row::Ring)] = rail(column(voice, Column::RingA) * column(voice, Column::RingB) * c.ringLevel);

    if (!used(Row::Filter))
        return 0.0f;

    auto& filter = filterGroup(v);
    const auto lane = filterLane(v);

    if (patched(Column::FilterCutoff))
        filter.setCutoff(lane,
                         std::clamp(c.cutoffHz * std::exp2(kCvOctaves * column(voice, Column::FilterCutoff)),
                                    kMinCutoffHz,
                                    maxCutoffHz()));

    if (patched(Column::FilterResonance))
        filter.setResonance(lane,
                            std::clamp(c.resonance + column(voice, Column::FilterResonance), 0.0f, 1.0f));

    return column(voice, Column::FilterInput);
}

void SixteenStepsEngine::renderVoiceFromFilter(
    int v, Voice& voice, float filterOutput, float& left, float& right) noexcept
{
    auto& s = voice.sources;
    const auto& c = voice.controls;
    const auto at = [](Row r) { return static_cast<std::size_t>(r); };

    if (used(Row::Filter))
        s[at(Row::Filter)] =
            rail(filterOutput * filterMakeup(filterGroup(v).resonanceRaw(filterLane(v))) * c.filterLevel);

    const auto gain =
        std::clamp((c.ampGain + column(voice, Column::AmpLevel)) * voice.velocityGain, 0.0f, kMaxAmpGain);
    s[at(Row::Amp)] = rail(column(voice, Column::AmpInput) * gain);

    left = rail(column(voice, Column::OutLeft));
    right = rail(column(voice, Column::OutRight));
}

void SixteenStepsEngine::render(std::span<float> left, std::span<float> right) noexcept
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

        const auto filterUsed = used(Row::Filter);
        const auto groups = static_cast<int>(filterGroups.size());

        for (int i = 0; i < length; ++i)
        {
            const auto at = static_cast<std::size_t>(position) + static_cast<std::size_t>(i);

            // The sequencer first: it runs whether or not anything sounds, so its timing never
            // depends on the notes, and every voice this sample reads the same step.
            advanceSequencer();

            if (sequencer.stepped || sequencer.gateFell)
                for (int v = 0; v < maxVoices; ++v)
                    if (active[static_cast<std::size_t>(v)])
                        gateEnvelopes(voices[static_cast<std::size_t>(v)]);

            for (int g = 0; g < groups; ++g)
            {
                const auto first = g * kFilterLanes;
                const auto last = std::min(first + kFilterLanes, maxVoices);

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

void SixteenStepsEngine::finishVoiceIfDone(Voice& voice) noexcept
{
    // A voice lasts while its key is down or envelope 1 runs; then it fades in kKillSeconds, so a
    // patch that bypasses the envelope does not end with a click.
    if (!voice.killing && !voice.gate && !voice.env1.active())
        voice.killing = true;

    if (voice.killing && voice.killGain <= 0.0f)
    {
        voice.sounding = false;
        voice.killing = false;
        voice.killGain = 1.0f;
    }
}

int SixteenStepsEngine::soundingVoiceCount() const noexcept
{
    return static_cast<int>(
        std::count_if(voices.begin(), voices.end(), [](const Voice& v) { return v.sounding; }));
}

// ---------------------------------------------------------------------------------------- voices

void SixteenStepsEngine::startVoice(int slot, const VoiceStart& start) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    const bool wasSounding = voice.sounding;

    // SEQ KEY RESET: the first key down, with no other held, starts the sequence from its first
    // step, so a phrase played from a key always begins in the same place.
    const auto anotherKeyHeld = std::any_of(
        voices.begin(), voices.end(), [&](const Voice& other) { return &other != &voice && other.gate; });

    if (keyReset && sequencerRunning && !anotherKeyHeld)
        restartSequencer();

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
        voice.env1.reset();
        voice.env2.reset();
        voice.holdValue = 0.0f;
    }

    // The sample-and-hold takes its first sample on the note's first sample.
    voice.holdPhase = 1.0f;

    voice.gate = true;
    voice.sounding = true;
    updateVoiceControl(slot, voice);

    // With the sequencer gating the envelopes, a key pressed on a rest waits for the next step
    // that plays; otherwise the envelopes open now.
    const auto waitForStep = sequencerRunning && sequencerGatesEnvelopes && !sequencer.gateHigh;

    if (!(start.legato && wasSounding) && !waitForStep)
    {
        voice.env1.gateOn();
        voice.env2.gateOn();
        voice.envelopesOpen = true;
    }
}

void SixteenStepsEngine::releaseVoice(int slot, float) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.gate = false;
    voice.envelopesOpen = false;
    voice.env1.gateOff();
    voice.env2.gateOff();
}

void SixteenStepsEngine::killVoice(int slot) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.gate = false;
    voice.killing = voice.sounding;
}

void SixteenStepsEngine::setVoiceExpression(int slot, const NoteExpression& expression) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.bend = expression.bendSemitones;
    voice.mod.setExpression(expression.bend, expression.pressure, expression.slide);
}

bool SixteenStepsEngine::isVoiceSounding(int slot) const noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return false;

    return voices[static_cast<std::size_t>(slot)].sounding;
}

RELIC_REGISTER_ENGINE(SixteenStepsEngine)

} // namespace relic
