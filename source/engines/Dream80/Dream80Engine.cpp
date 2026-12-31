#include "Dream80Engine.h"

#include "engines/EngineBase/EngineFactory.h"

#include "core/params/GlobalParams.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace relic
{

using dream80::Param;
using dsp::EnvelopeParams;
using dsp::Oscillator;

namespace
{

constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

/** Filter env, LFO and pressure ranges at 100 %, in octaves. Chosen so the full travel of each
    control covers what the original's corresponding sliders could do to the cutoff. */
constexpr float kEnvAmountOctaves = 6.0f;
constexpr float kLfoAmountOctaves = 3.0f;
constexpr float kPressureOctaves = 4.0f;

/** Drive 0..100 % maps to the saturation's drive factor 0.5..16 (five octaves of gain). At the
    default 20 % it is 1, the filters' unity-knee setting.

    The ladder and OTA saturate as tanh(d z) / d, which caps their output at 1/d: driven harder
    they would get quieter. Above 1 their output is therefore scaled back up by d, so drive
    pushes the signal into the saturation and the level stays near the saturation's ceiling, as
    an input-gain control on the hardware does. Below 1 it is left alone: a cleaner, slightly
    quieter filter. The Sallen-Key clips only in its feedback path, so it needs no make-up. */
constexpr float kMinDriveFactor = 0.5f;
constexpr float kDriveOctaves = 5.0f;

/** Output trim per filter model, in dB, so switching models at the default settings changes the
    character and not mainly the loudness. Measured, not derived: a three-note chord at the
    default patch, RMS over the sustain (test "Dream80 filter models play at comparable levels",
    which prints the levels). Before trim the models spanned 8 dB: ladder and OTA -26.5 dBFS,
    Sallen-Key -18.5, state-variable -21.1. Each is trimmed to the state-variable's level. Fixed
    trims leave each circuit's own resonance behaviour alone: the ladders still lose passband as
    resonance rises and the Sallen-Key still gains, as the originals do. */
constexpr std::array<float, 4> kFilterTrimDb{ 5.5f, -2.6f, 0.0f, 5.5f };

/** Layer 2's oscillator drifts as the fourth oscillator of its voice (AgeModel allows four). */
constexpr int kLayer2DriftSlot = 3;

/** Below this the high-pass is out of the signal path (its minimum is 20 Hz). */
constexpr float kHighPassBypassHz = 21.0f;

/** High-pass resonance 0..100 % maps exponentially onto Q 0.7071 (Butterworth, the fixed Q
    before RELIC-029) .. 8. The original's HPF resonance peaks without self-oscillating; Q 8 is a
    24 dB peak, a strong but stable whistle. A design choice, not a measurement: no circuit
    values for the original's high-pass Q range are to hand. */
constexpr float kHighPassMinQ = 0.7071f;
constexpr float kHighPassMaxQ = 8.0f;

/** Pressure to level at 100 % doubles the voice's level at full pressure (+6 dB): a swell
    above the played level, so a note without pressure is never quieter than before. */
constexpr float kPressureLevelGain = 1.0f;

/** Pressure-to-level smoothing time constant: fast enough to follow a swell, slow enough that
    a 7-bit aftertouch step or a sudden press does not click. */
constexpr float kPressureSmoothingSeconds = 0.005f;

/** Highest cutoff a voice is set to, as a fraction of the engine's own rate. */
constexpr float kMaxCutoffFraction = 0.45f;
constexpr float kMinCutoffHz = 16.0f;

/** Glide reaches 98 % of the interval in the set time: the RC time constant is a quarter of it. */
constexpr float kGlideTimeConstants = 4.0f;

/** Synced LFO divisions run from 1/32 note to 4 bars, in powers of two (beats per cycle). */
constexpr float kMinSyncBeats = 0.125f;
constexpr float kMaxSyncBeats = 16.0f;

const EngineDescriptor kDescriptor{
    .id = "dream80",
    .displayName = "Dream80",
    .inspiredBy = "Yamaha CS-80",
    .nativeVoices = 8,
    .maxVoices = 32,
    .stateVersion = 1,
    .params = {},
    .defaultOversamplingLog2 = 1,
    .controlInterval = Dream80Engine::kControlInterval,
};

[[nodiscard]] float midiToHz(float note) noexcept
{
    constexpr float kA4 = 440.0f;
    constexpr float kA4Note = 69.0f;
    return kA4 * std::exp2((note - kA4Note) / 12.0f);
}

[[nodiscard]] float wrap01(float phase) noexcept
{
    return phase - std::floor(phase);
}

} // namespace

const EngineDescriptor& Dream80Engine::descriptor() noexcept
{
    static const EngineDescriptor d = []
    {
        auto copy = kDescriptor;
        copy.params = dream80::params();
        return copy;
    }();
    return d;
}

Dream80Engine::Dream80Engine() = default;

// ------------------------------------------------------------------------------------------- setup

void Dream80Engine::prepare(const EnginePrepare& spec, ParameterRegistry& registry)
{
    sampleRate = spec.sampleRate;
    maxVoices = std::clamp(spec.maxVoices, 1, kDescriptor.maxVoices);
    unitSeed = spec.unitSeed;

    voices.assign(static_cast<std::size_t>(maxVoices), Voice{});

    for (int v = 0; v < maxVoices; ++v)
    {
        auto& voice = voices[static_cast<std::size_t>(v)];

        for (auto& osc : voice.oscillators)
            osc.prepare(sampleRate);

        // Every voice its own noise stream and its own free-running oscillator phases, so voices
        // never start in lock-step.
        voice.noise = Rng{ dsp::unitStreamSeed("dream80.noise", unitSeed, v, 0) };

        for (std::size_t o = 0; o < voice.oscillators.size(); ++o)
            voice.oscillators[o].reset(voice.noise.nextUnipolar());

        voice.highPass.prepare(sampleRate);
        voice.highPass.setQ(0.7071f);
        voice.snarl.prepare(sampleRate);
        voice.morph.prepare(sampleRate);
        voice.ampEnv.prepare(sampleRate);
        voice.filterEnv.prepare(sampleRate);

        // Layer 2 draws its starting phase from a stream of its own, so the noise and layer 1
        // streams are the same whether or not it exists.
        voice.layer2Osc.prepare(sampleRate);
        voice.layer2Osc.reset(Rng{ dsp::unitStreamSeed("dream80.layer2", unitSeed, v, 0) }.nextUnipolar());
        voice.layer2Filter.prepare(sampleRate);
        voice.layer2Env.prepare(sampleRate);
        voice.ringEnv.prepare(sampleRate);
    }

    ladderGroups.assign(static_cast<std::size_t>((maxVoices + dsp::LadderFilterLanes::kNumLanes - 1) /
                                                 dsp::LadderFilterLanes::kNumLanes),
                        dsp::LadderFilterLanes{});

    for (auto& group : ladderGroups)
        group.prepare(sampleRate);

    otaGroups.assign(ladderGroups.size(), dsp::OtaCascadeFilterLanes{});

    for (auto& group : otaGroups)
        group.prepare(sampleRate);

    // The engine's own parameters plus the globals it reads.
    std::vector<int> indices;
    indices.reserve(static_cast<std::size_t>(dream80::kNumParams) + 3);

    for (const auto& spec2 : dream80::params())
        indices.push_back(registry.indexOf(spec2.id));

    for (const auto id : { ids::kAge, ids::kUnitSeed, ids::kGlide })
        indices.push_back(registry.indexOf(id));

    std::erase(indices, -1);
    frame.prepare(registry, indices, sampleRate);

    for (int p = 0; p < dream80::kNumParams; ++p)
    {
        const auto index = registry.indexOf(dream80::params()[static_cast<std::size_t>(p)].id);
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
    noteRandom = Rng{ dsp::unitStreamSeed("dream80.noteRandom", unitSeed, 0, 0) };

    reset();
}

void Dream80Engine::reset() noexcept
{
    for (auto& group : ladderGroups)
        group.reset();

    for (auto& group : otaGroups)
        group.reset();

    for (auto& voice : voices)
    {
        voice.highPass.reset();
        voice.snarl.reset();
        voice.morph.reset();
        voice.ampEnv.reset();
        voice.filterEnv.reset();
        voice.layer2Filter.reset();
        voice.layer2Env.reset();
        voice.ringEnv.reset();
        voice.ringEnvValue = 0.0f;
        voice.ringPhase = 0.0f;
        voice.sounding = false;
        voice.gate = false;
        voice.hasPitch = false;
        voice.killGain = 1.0f;
        voice.killing = false;
        voice.filterEnvValue = 0.0f;
        voice.ampEnvValue = 0.0f;
    }

    drift.reset();
    globalLfoPhase = 0.0f;
    controlCountdown = 0;
}

// ---------------------------------------------------------------------------------------- params

float Dream80Engine::param(Param p) const noexcept
{
    const auto slot = slots[static_cast<std::size_t>(dream80::index(p))];

    if (slot < 0)
        return specs[static_cast<std::size_t>(dream80::index(p))].defaultPlain;

    return frame.base(slot);
}

bool Dream80Engine::modulated(Param p) const noexcept
{
    return paramModulated[static_cast<std::size_t>(dream80::index(p))];
}

float Dream80Engine::modulatedValue(Param p, float offset) const noexcept
{
    // applyModulation's arithmetic, with the base's toNormalised done once per tick instead.
    const auto i = static_cast<std::size_t>(dream80::index(p));
    return specs[i].range.fromNormalised(std::clamp(modBaseNormalised[i] + offset, 0.0f, 1.0f));
}

float Dream80Engine::voiceParam(int v, Param p) const noexcept
{
    return modulatedValue(p, matrix->offset(v, registryIndex[static_cast<std::size_t>(dream80::index(p))]));
}

void Dream80Engine::refreshModulatedBases() noexcept
{
    for (int k = 0; k < numModulated; ++k)
    {
        const auto i = static_cast<std::size_t>(modulatedList[static_cast<std::size_t>(k)]);
        modBaseNormalised[i] = specs[i].range.toNormalised(param(static_cast<Param>(i)));
    }
}

float Dream80Engine::lfoIncrementFor(float rateHz) const noexcept
{
    // Quantised to a power-of-two number of beats when synced.
    if (paramOn(Param::LfoSync) && context.bpm > 0.0)
    {
        const auto beatsPerSecond = static_cast<float>(context.bpm / 60.0);
        const auto beats = std::clamp(
            std::exp2(std::round(std::log2(beatsPerSecond / rateHz))), kMinSyncBeats, kMaxSyncBeats);
        rateHz = beatsPerSecond / beats;
    }

    return rateHz * static_cast<float>(kControlInterval / sampleRate);
}

int Dream80Engine::paramChoice(Param p) const noexcept
{
    return static_cast<int>(std::lround(param(p)));
}

void Dream80Engine::beginBlock(const ParameterRegistry& registry,
                               const ModulationContext& blockContext) noexcept
{
    context = blockContext;
    matrix = blockContext.matrix;
    frame.snapshotTargets(registry);

    // The plan changes only between blocks, so this holds for the whole block.
    numModulated = 0;

    for (std::size_t p = 0; p < paramModulated.size(); ++p)
    {
        paramModulated[p] = matrix != nullptr && matrix->isModulated(registryIndex[p]);

        if (paramModulated[p])
            modulatedList[static_cast<std::size_t>(numModulated++)] = static_cast<int>(p);
    }

    // Age and unit.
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

    // Glide, as a one-pole step per control tick.
    const auto glideSeconds = glideSlot >= 0 ? frame.base(glideSlot) : 0.0f;
    glideCoefficient =
        glideSeconds <= 0.0f ? 1.0f : 1.0f - std::exp(-tickSeconds * kGlideTimeConstants / glideSeconds);

    lfoIncrement = lfoIncrementFor(param(Param::LfoRate));

    lfoAmountOctaves = param(Param::LfoAmount) * 0.01f * kLfoAmountOctaves;
    envAmountOctaves = param(Param::FilterEnvAmount) * 0.01f * kEnvAmountOctaves;
    keyTrack = param(Param::KeyTrack) * 0.01f;
    pressureOctaves = param(Param::PressureToCutoff) * 0.01f * kPressureOctaves;
    velocityAmount = param(Param::VelocityToAmp) * 0.01f;
    wheelVibrato = param(Param::WheelVibrato);
    pressureLevel = param(Param::PressureToLevel) * 0.01f * kPressureLevelGain;
    pressurePitch = param(Param::PressureToPitch);
    pressureGainStep = 1.0f - std::exp(-tickSeconds / kPressureSmoothingSeconds);
    ribbonRange = param(Param::RibbonRange);
    glissando = paramOn(Param::Glissando);

    layer2On = paramOn(Param::Layer2On);
    layer2Octave = dream80::rangeOctaves(paramChoice(Param::Layer2Range));

    switch (static_cast<dream80::OscWave>(paramChoice(Param::Layer2Wave)))
    {
    case dream80::OscWave::Pulse: layer2Shape = Oscillator::Shape::Pulse; break;
    case dream80::OscWave::Sine: layer2Shape = Oscillator::Shape::Sine; break;
    case dream80::OscWave::Saw:
    default: layer2Shape = Oscillator::Shape::Saw; break;
    }

    ringActive = param(Param::RingDepth) > 0.0f || modulated(Param::RingDepth);
    ringSweepSemitones = param(Param::RingSweep);
    killStep = static_cast<float>(1.0 / (kKillSeconds * sampleRate));
    filterModel = static_cast<dream80::FilterModel>(std::clamp(paramChoice(Param::FilterType), 0, 3));
    filterTrim = kVoiceGain * std::pow(10.0f, kFilterTrimDb[static_cast<std::size_t>(filterModel)] / 20.0f);

    // Layer 2's own filter is a state-variable, the model trimmed by 0 dB, so its level is
    // kVoiceGain whichever model layer 1 uses: it is scaled by kVoiceGain / filterTrim before
    // the shared gain is applied.
    layer2Trim = kVoiceGain / filterTrim;

    for (int o = 0; o < dream80::kNumOscillators; ++o)
    {
        const auto i = static_cast<std::size_t>(o);
        oscOn[i] = paramOn(dream80::oscParam(o, Param::Osc1On));
        oscOctave[i] = dream80::rangeOctaves(paramChoice(dream80::oscParam(o, Param::Osc1Range)));

        switch (static_cast<dream80::OscWave>(paramChoice(dream80::oscParam(o, Param::Osc1Wave))))
        {
        case dream80::OscWave::Pulse: oscShape[i] = Oscillator::Shape::Pulse; break;
        case dream80::OscWave::Sine: oscShape[i] = Oscillator::Shape::Sine; break;
        case dream80::OscWave::Saw:
        default: oscShape[i] = Oscillator::Shape::Saw; break;
        }
    }

    envelopesModulated = false;

    for (const auto p : { Param::AmpAttack,
                          Param::AmpDecay,
                          Param::AmpSustain,
                          Param::AmpRelease,
                          Param::FilterAttack,
                          Param::FilterDecay,
                          Param::FilterSustain,
                          Param::FilterRelease })
        envelopesModulated = envelopesModulated || modulated(p);

    refreshModulatedBases();

    for (int v = 0; v < maxVoices; ++v)
        configureVoiceEnvelopes(v, voices[static_cast<std::size_t>(v)]);
}

void Dream80Engine::configureVoiceEnvelopes(int v, Voice& voice) noexcept
{
    // Component tolerance: each voice's envelope capacitors are a little off, by the same factor
    // for every stage, as one timing resistor network would be.
    const auto timeRatio = age.envelopeTimeRatio(v);

    const auto value = [&](Param p) { return modulated(p) ? voiceParam(v, p) : param(p); };

    EnvelopeParams amp;
    amp.attack = value(Param::AmpAttack) * timeRatio;
    amp.decay = value(Param::AmpDecay) * timeRatio;
    amp.sustain = value(Param::AmpSustain) * 0.01f;
    amp.release = value(Param::AmpRelease) * timeRatio;
    voice.ampEnv.setParams(amp);

    EnvelopeParams filter;
    filter.attack = value(Param::FilterAttack) * timeRatio;
    filter.decay = value(Param::FilterDecay) * timeRatio;
    filter.sustain = value(Param::FilterSustain) * 0.01f;
    filter.release = value(Param::FilterRelease) * timeRatio;
    // The original's filter envelope starts from an initial level and rises to an attack level
    // before decaying to the sustain. A voice at rest sits at the initial level (Envelope idles
    // at startLevel); the release still ends at zero.
    filter.startLevel = value(Param::FilterInitialLevel) * 0.01f;
    filter.peakLevel = value(Param::FilterAttackLevel) * 0.01f;
    voice.filterEnv.setParams(filter);

    EnvelopeParams layer2;
    layer2.attack = value(Param::Layer2Attack) * timeRatio;
    layer2.decay = value(Param::Layer2Decay) * timeRatio;
    layer2.sustain = value(Param::Layer2Sustain) * 0.01f;
    layer2.release = value(Param::Layer2Release) * timeRatio;
    voice.layer2Env.setParams(layer2);

    // The ring modulator's sweep: an attack-decay that ignores the end of the gate, as the
    // trapezoid mode does with no hold and no loop.
    EnvelopeParams ring;
    ring.trapezoid = true;
    ring.attack = value(Param::RingAttack) * timeRatio;
    ring.hold = 0.0f;
    ring.decay = value(Param::RingDecay) * timeRatio;
    voice.ringEnv.setParams(ring);
}

// --------------------------------------------------------------------------------------- control

float Dream80Engine::lfoValue(float phase) const noexcept
{
    switch (static_cast<dream80::LfoWave>(std::clamp(paramChoice(Param::LfoWave), 0, 3)))
    {
    case dream80::LfoWave::Sine: return std::sin(kTwoPi * phase);
    case dream80::LfoWave::Saw: return 1.0f - 2.0f * phase; // falling, as the original's
    case dream80::LfoWave::Square: return phase < 0.5f ? 1.0f : -1.0f;
    case dream80::LfoWave::Triangle:
    default: return phase < 0.5f ? 4.0f * phase - 1.0f : 3.0f - 4.0f * phase;
    }
}

Dream80Engine::Tick Dream80Engine::advanceControl() noexcept
{
    // Per-sample smoothers advance by one control interval; block-rate values are read as they are.
    const auto advance = [this](Param p)
    {
        const auto slot = slots[static_cast<std::size_t>(dream80::index(p))];

        if (slot < 0)
            return dream80::params()[static_cast<std::size_t>(dream80::index(p))].defaultPlain;

        frame.skip(slot, kControlInterval);
        return frame.base(slot);
    };

    // Drift moves on in whole control intervals, so its value at every tick is the same whatever
    // the block boundaries were.
    drift.advance(kControlInterval);

    Tick t;

    for (int o = 0; o < dream80::kNumOscillators; ++o)
    {
        const auto i = static_cast<std::size_t>(o);
        t.oscLevel[i] = advance(dream80::oscParam(o, Param::Osc1Level)) * 0.01f;
        t.oscFineCents[i] = advance(dream80::oscParam(o, Param::Osc1Fine));
    }

    t.noiseLevel = advance(Param::NoiseLevel) * 0.01f;
    t.pulseWidth = advance(Param::PulseWidth) * 0.01f;
    t.highPassHz = advance(Param::HighPass);
    t.highPassResonance = advance(Param::HighPassResonance) * 0.01f;
    t.ribbonSemitones = advance(Param::Ribbon) * 0.01f;
    t.layer2Level = advance(Param::Layer2Level) * 0.01f;
    t.layer2FineCents = advance(Param::Layer2Fine);
    t.layer2Brilliance = advance(Param::Layer2Brilliance);
    t.layer2Resonance = advance(Param::Layer2Resonance) * 0.01f;
    t.ringDepth = advance(Param::RingDepth) * 0.01f;
    t.ringSpeedHz = advance(Param::RingSpeed);
    t.cutoffHz = advance(Param::Cutoff);
    t.resonance = advance(Param::Resonance) * 0.01f;
    t.drive = kMinDriveFactor * std::exp2(advance(Param::Drive) * 0.01f * kDriveOctaves);
    refreshModulatedBases();

    if (matrix != nullptr)
        matrix->tick();

    // The free-running LFO is shared, so a slot on its rate moves it by the global share of the
    // modulation, or by the most recent voice's for a per-voice source (ARCHITECTURE.md §5.2).
    auto increment = lfoIncrement;

    if (modulated(Param::LfoRate))
    {
        const auto i = static_cast<std::size_t>(dream80::index(Param::LfoRate));
        increment = lfoIncrementFor(modulatedValue(Param::LfoRate, matrix->globalOffset(registryIndex[i])));
    }

    globalLfoPhase = wrap01(globalLfoPhase + increment);
    t.globalLfo = lfoValue(globalLfoPhase);
    return t;
}

void Dream80Engine::updateVoiceControl(int v, Voice& voice, const Tick& tick) noexcept
{
    voice.pitch += (voice.note - voice.pitch) * glideCoefficient;

    float lfo = tick.globalLfo;

    if (paramOn(Param::LfoRetrigger))
    {
        // A voice's own LFO takes its rate from this voice's modulation, as it stood last tick.
        const auto increment =
            modulated(Param::LfoRate) ? lfoIncrementFor(voiceParam(v, Param::LfoRate)) : lfoIncrement;
        voice.lfoPhase = wrap01(voice.lfoPhase + increment);
        lfo = lfoValue(voice.lfoPhase);
    }

    // The engine's own sources, then this voice's slots (ADR-026). Everything below reads the
    // offsets they produce, so a slot acts within the tick it is evaluated in.
    if (matrix != nullptr)
    {
        voice.mod.set(ModSource::Env1, voice.ampEnvValue);
        voice.mod.set(ModSource::Env2, voice.filterEnvValue);
        voice.mod.set(ModSource::Lfo1, lfo);
        matrix->evaluateVoice(v, voice.mod.all());
    }

    // A per-voice value only where a slot moves it; otherwise the shared value, bit for bit.
    const auto perVoice = [&](Param p, float shared, float scale)
    { return modulated(p) ? voiceParam(v, p) * scale : shared; };

    const auto wheel = perVoice(Param::WheelVibrato, wheelVibrato, 1.0f);
    const auto pressure = std::max(voice.pressure, context.channelPressure);

    // Glissando: the glide moves in semitone steps, counted from the note it is heading for.
    const auto gliding = glissando ? voice.note + std::round(voice.pitch - voice.note) : voice.pitch;

    // Ribbon and pressure to pitch, both off (exactly zero) at their defaults.
    const auto ribbon = perVoice(Param::Ribbon, tick.ribbonSemitones, 0.01f) *
                        perVoice(Param::RibbonRange, ribbonRange, 1.0f);
    const auto touchPitch = perVoice(Param::PressureToPitch, pressurePitch, 1.0f) * pressure;
    // Adding an exact zero leaves the pitch bit for bit as it was.
    const auto basePitch = gliding + voice.bend + wheel * context.modWheel * lfo + ribbon + touchPitch;
    const auto pulseWidth = perVoice(Param::PulseWidth, tick.pulseWidth, 0.01f);

    for (int o = 0; o < dream80::kNumOscillators; ++o)
    {
        const auto i = static_cast<std::size_t>(o);
        voice.oscLevel[i] = perVoice(dream80::oscParam(o, Param::Osc1Level), tick.oscLevel[i], 0.01f);

        if (!oscOn[i])
            continue;

        const auto fine = perVoice(dream80::oscParam(o, Param::Osc1Fine), tick.oscFineCents[i], 1.0f);
        const auto cents = fine + drift.pitchOffsetCents(age, v, o);
        auto& osc = voice.oscillators[i];
        osc.setFrequency(midiToHz(basePitch + 12.0f * static_cast<float>(oscOctave[i]) + 0.01f * cents));
        osc.setShape(oscShape[i]);
        osc.setPulseWidth(pulseWidth);
    }

    voice.noiseLevel = perVoice(Param::NoiseLevel, tick.noiseLevel, 0.01f);
    voice.highPassHz = perVoice(Param::HighPass, tick.highPassHz, 1.0f);
    voice.velocityAmount = perVoice(Param::VelocityToAmp, velocityAmount, 0.01f);
    voice.drive = modulated(Param::Drive)
                      ? kMinDriveFactor * std::exp2(voiceParam(v, Param::Drive) * 0.01f * kDriveOctaves)
                      : tick.drive;

    if (envelopesModulated)
        configureVoiceEnvelopes(v, voice);

    const auto levelAmount = perVoice(Param::PressureToLevel, pressureLevel, 0.01f * kPressureLevelGain);
    voice.pressureGain += (1.0f + levelAmount * pressure - voice.pressureGain) * pressureGainStep;

    const auto octaves =
        perVoice(Param::FilterEnvAmount, envAmountOctaves, 0.01f * kEnvAmountOctaves) * voice.filterEnvValue +
        perVoice(Param::KeyTrack, keyTrack, 0.01f) * (voice.note - 60.0f) / 12.0f +
        perVoice(Param::LfoAmount, lfoAmountOctaves, 0.01f * kLfoAmountOctaves) * lfo +
        perVoice(Param::PressureToCutoff, pressureOctaves, 0.01f * kPressureOctaves) * pressure;
    const auto maxCutoff = kMaxCutoffFraction * static_cast<float>(sampleRate);
    const auto cutoffHz = perVoice(Param::Cutoff, tick.cutoffHz, 1.0f);
    const auto cutoff =
        std::clamp(cutoffHz * age.filterCutoffRatio(v) * std::exp2(octaves), kMinCutoffHz, maxCutoff);
    const auto resonance = std::clamp(
        perVoice(Param::Resonance, tick.resonance, 0.01f) * age.filterResonanceRatio(v), 0.0f, 1.0f);

    if (layer2On)
    {
        voice.layer2Level = perVoice(Param::Layer2Level, tick.layer2Level, 0.01f);
        const auto fine = perVoice(Param::Layer2Fine, tick.layer2FineCents, 1.0f);
        const auto cents = fine + drift.pitchOffsetCents(age, v, kLayer2DriftSlot);
        voice.layer2Osc.setFrequency(
            midiToHz(basePitch + 12.0f * static_cast<float>(layer2Octave) + 0.01f * cents));
        voice.layer2Osc.setShape(layer2Shape);
        voice.layer2Osc.setPulseWidth(pulseWidth);

        const auto brilliance = perVoice(Param::Layer2Brilliance, tick.layer2Brilliance, 1.0f);
        voice.layer2Filter.setCutoff(
            std::clamp(cutoff * std::exp2(brilliance / 12.0f), kMinCutoffHz, maxCutoff));
        voice.layer2Filter.setResonance(std::clamp(
            perVoice(Param::Layer2Resonance, tick.layer2Resonance, 0.01f) * age.filterResonanceRatio(v),
            0.0f,
            1.0f));
    }

    if (ringActive)
    {
        voice.ringDepth = std::clamp(perVoice(Param::RingDepth, tick.ringDepth, 0.01f), 0.0f, 1.0f);
        const auto speed =
            perVoice(Param::RingSpeed, tick.ringSpeedHz, 1.0f) *
            std::exp2(perVoice(Param::RingSweep, ringSweepSemitones, 1.0f) / 12.0f * voice.ringEnvValue);
        voice.ringIncrement = std::min(speed, kMaxCutoffFraction * static_cast<float>(sampleRate)) /
                              static_cast<float>(sampleRate);
    }

    switch (filterModel)
    {
    case dream80::FilterModel::Ladder24:
    {
        auto& group = ladderGroups[static_cast<std::size_t>(v / dsp::LadderFilterLanes::kNumLanes)];
        const auto lane = v % dsp::LadderFilterLanes::kNumLanes;
        group.setCutoff(lane, cutoff);
        group.setResonance(lane, resonance);
        group.setDrive(lane, voice.drive);
        break;
    }
    case dream80::FilterModel::Snarl12:
        voice.snarl.setCutoff(cutoff);
        voice.snarl.setResonance(resonance);
        voice.snarl.setClipDrive(voice.drive);
        break;
    case dream80::FilterModel::Morph12:
        voice.morph.setCutoff(cutoff);
        voice.morph.setResonance(resonance);
        break;
    case dream80::FilterModel::Ota24:
    {
        auto& group = otaGroups[static_cast<std::size_t>(v / dsp::OtaCascadeFilterLanes::kNumLanes)];
        const auto lane = v % dsp::OtaCascadeFilterLanes::kNumLanes;
        group.setCutoff(lane, cutoff);
        group.setResonance(lane, resonance);
        group.setDrive(lane, voice.drive);
        break;
    }
    }

    if (voice.highPassHz > kHighPassBypassHz)
    {
        const auto resonanceHp =
            std::clamp(perVoice(Param::HighPassResonance, tick.highPassResonance, 0.01f), 0.0f, 1.0f);
        const auto q = kHighPassMinQ * std::pow(kHighPassMaxQ / kHighPassMinQ, resonanceHp);

        if (q < voice.highPassQ || q > voice.highPassQ) // changed: set only then
        {
            voice.highPassQ = q;
            voice.highPass.setQ(q);
        }

        voice.highPass.setCutoff(std::min(voice.highPassHz, maxCutoff));
    }
}

// ---------------------------------------------------------------------------------------- render

float Dream80Engine::voiceSource(Voice& voice) noexcept
{
    float mix = 0.0f;

    for (std::size_t o = 0; o < voice.oscillators.size(); ++o)
    {
        if (oscOn[o])
            mix += voice.oscLevel[o] * voice.oscillators[o].nextSample();
    }

    if (voice.noiseLevel > 0.0f)
        mix += voice.noiseLevel * voice.noise.nextBipolar();

    if (voice.highPassHz > kHighPassBypassHz)
        mix = voice.highPass.processSample(mix).highpass;

    return mix;
}

float Dream80Engine::voiceOutput(Voice& voice, float filtered) const noexcept
{
    const auto amp = voice.ampEnv.nextSample();
    voice.ampEnvValue = amp;
    voice.filterEnvValue = voice.filterEnv.nextSample();

    // The fast fade of a kill, or its reversal when a killed voice is restarted.
    if (voice.killing)
        voice.killGain = std::max(0.0f, voice.killGain - killStep);
    else if (voice.killGain < 1.0f)
        voice.killGain = std::min(1.0f, voice.killGain + killStep);

    const auto velocityGain = 1.0f - voice.velocityAmount * (1.0f - voice.velocity);
    auto layers = filtered * amp;

    // Layer 2 runs while its envelope does, so a voice whose layer 2 was switched off mid-note
    // still finishes; it is heard only while switched on.
    if (voice.layer2Env.active())
    {
        const auto amp2 = voice.layer2Env.nextSample();

        if (layer2On)
        {
            const auto source = voice.layer2Level * voice.layer2Osc.nextSample();
            layers += voice.layer2Filter.processSample(source).lowpass * amp2 * layer2Trim;
        }
    }

    // The ring modulator: unity when off, so the output is unchanged bit for bit.
    if (ringActive)
    {
        voice.ringEnvValue = voice.ringEnv.nextSample();
        voice.ringPhase += voice.ringIncrement;
        voice.ringPhase -= std::floor(voice.ringPhase);
        const auto carrier = std::sin(kTwoPi * voice.ringPhase);
        layers *= (1.0f - voice.ringDepth) + voice.ringDepth * carrier;
    }

    const auto out = layers * velocityGain * voice.killGain * filterTrim;

    // Pressure to level: exactly 1 when unused, so the default patch's output is unchanged.
    return out * voice.pressureGain;
}

float Dream80Engine::renderVoiceSample(Voice& voice) noexcept
{
    const auto mix = voiceSource(voice);
    float y = 0.0f;

    switch (filterModel)
    {
    case dream80::FilterModel::Ladder24: break; // rendered by renderFilterGroups()
    case dream80::FilterModel::Snarl12: y = voice.snarl.processSample(mix); break;
    case dream80::FilterModel::Morph12: y = voice.morph.processSample(mix).lowpass; break;
    case dream80::FilterModel::Ota24: break; // rendered by renderFilterGroups()
    }

    return voiceOutput(voice, y);
}

void Dream80Engine::finishVoiceIfDone(Voice& voice) noexcept
{
    // Finished: the release has ended, or a kill has faded out.
    if ((!voice.ampEnv.active() && !voice.layer2Env.active()) || (voice.killing && voice.killGain <= 0.0f))
    {
        voice.sounding = false;
        voice.gate = false;
        voice.ampEnv.reset();
        voice.filterEnv.reset();
        voice.layer2Env.reset();
        voice.ringEnv.reset();
        voice.ringEnvValue = 0.0f;
        voice.killGain = 1.0f;
        voice.killing = false;
    }
}

template<typename Lanes>
void Dream80Engine::renderFilterGroups(std::vector<Lanes>& groups,
                                       std::span<float> left,
                                       std::span<float> right) noexcept
{
    // Sample-major within a group of four, groups in voice order. For any one output sample the
    // voices are still summed in voice order 0, 1, 2, ..., exactly as the one-voice-at-a-time path
    // sums them, so the mix is bit-identical as well as each voice.
    //
    // A group with no sounding voice is skipped, so its ladders hold their state as an idle
    // filter does. A silent voice in a group that is playing is fed zeros: its leftover state
    // decays, where an idle scalar filter's would have frozen. It is inaudible either way
    // (the state is from a finished release) and is the one place the grouping can differ.
    constexpr auto kLanes = Lanes::kNumLanes;
    const auto length = static_cast<int>(left.size());

    for (int g = 0; g * kLanes < maxVoices; ++g)
    {
        std::array<Voice*, kLanes> members{};
        std::array<float, kLanes> gainLeft{};
        std::array<float, kLanes> gainRight{};
        std::array<float, kLanes> makeUp{};
        bool anySounding = false;

        for (int lane = 0; lane < kLanes; ++lane)
        {
            const auto v = g * kLanes + lane;

            if (v >= maxVoices)
                break;

            auto& voice = voices[static_cast<std::size_t>(v)];

            if (!voice.sounding)
                continue;

            const auto gain = age.vcaGainRatio(v);
            members[static_cast<std::size_t>(lane)] = &voice;
            gainLeft[static_cast<std::size_t>(lane)] = gain * voice.panLeft;
            gainRight[static_cast<std::size_t>(lane)] = gain * voice.panRight;
            makeUp[static_cast<std::size_t>(lane)] = std::max(1.0f, voice.drive);
            anySounding = true;
        }

        if (!anySounding)
            continue;

        auto& group = groups[static_cast<std::size_t>(g)];

        for (int i = 0; i < length; ++i)
        {
            alignas(16) std::array<float, kLanes> in{};

            for (std::size_t lane = 0; lane < kLanes; ++lane)
            {
                if (members[lane] != nullptr)
                    in[lane] = voiceSource(*members[lane]);
            }

            alignas(16) std::array<float, kLanes> out{};
            group.processSample(dsp::FloatLanes::load_aligned(in.data())).store_aligned(out.data());

            const auto at = static_cast<std::size_t>(i);

            for (std::size_t lane = 0; lane < kLanes; ++lane)
            {
                if (members[lane] == nullptr)
                    continue;

                const auto y = voiceOutput(*members[lane], out[lane] * makeUp[lane]);
                left[at] += y * gainLeft[lane];
                right[at] += y * gainRight[lane];
            }
        }

        for (auto* member : members)
        {
            if (member != nullptr)
                finishVoiceIfDone(*member);
        }
    }
}

void Dream80Engine::render(std::span<float> left, std::span<float> right) noexcept
{
    const auto n = static_cast<int>(std::min(left.size(), right.size()));

    if (n == 0)
        return;

    int position = 0;

    while (position < n)
    {
        if (controlCountdown == 0)
        {
            currentTick = advanceControl();

            for (int v = 0; v < maxVoices; ++v)
            {
                auto& voice = voices[static_cast<std::size_t>(v)];

                if (voice.sounding)
                    updateVoiceControl(v, voice, currentTick);
            }

            controlCountdown = kControlInterval;
        }

        const auto length = std::min(controlCountdown, n - position);

        if (filterModel == dream80::FilterModel::Ladder24 || filterModel == dream80::FilterModel::Ota24)
        {
            const auto start = static_cast<std::size_t>(position);
            const auto count = static_cast<std::size_t>(length);

            if (filterModel == dream80::FilterModel::Ladder24)
                renderFilterGroups(ladderGroups, left.subspan(start, count), right.subspan(start, count));
            else
                renderFilterGroups(otaGroups, left.subspan(start, count), right.subspan(start, count));
        }
        else
        {
            for (int v = 0; v < maxVoices; ++v)
            {
                auto& voice = voices[static_cast<std::size_t>(v)];

                if (!voice.sounding)
                    continue;

                const auto gain = age.vcaGainRatio(v);
                const auto gainLeft = gain * voice.panLeft;
                const auto gainRight = gain * voice.panRight;

                for (int i = 0; i < length; ++i)
                {
                    const auto y = renderVoiceSample(voice);
                    const auto at = static_cast<std::size_t>(position) + static_cast<std::size_t>(i);
                    left[at] += y * gainLeft;
                    right[at] += y * gainRight;
                }

                finishVoiceIfDone(voice);
            }
        }

        position += length;
        controlCountdown -= length;
    }
}

int Dream80Engine::soundingVoiceCount() const noexcept
{
    return static_cast<int>(
        std::count_if(voices.begin(), voices.end(), [](const Voice& v) { return v.sounding; }));
}

// ---------------------------------------------------------------------------------------- voices

void Dream80Engine::startVoice(int slot, const VoiceStart& start) noexcept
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
    voice.pressure = start.expression.pressure;

    // Note-time sources. The random draw happens for every note, routed or not, so what a seeded
    // render plays never depends on the routing.
    voice.mod.start(voice.note, start.velocity, start.unisonPosition, noteRandom.nextUnipolar());
    voice.mod.setExpression(start.expression.bend, start.expression.pressure, start.expression.slide);

    if (matrix != nullptr)
        matrix->noteStarted(slot);

    // Constant-power pan.
    const auto angle = (std::clamp(start.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * std::numbers::pi_v<float>;
    voice.panLeft = std::cos(angle);
    voice.panRight = std::sin(angle);

    voice.killing = false;

    if (!wasSounding)
    {
        voice.killGain = 1.0f;

        // A voice at rest starts its filter envelope from the current initial level, and its
        // pressure-to-level gain from the note's own pressure rather than the last note's.
        voice.filterEnv.reset();
        voice.pressureGain = 1.0f + pressureLevel * std::max(voice.pressure, context.channelPressure);
    }

    if (!(start.legato && wasSounding))
    {
        // From the current level (EnvelopeParams::retriggerFromStart is false): a stolen voice's
        // envelope continues instead of jumping, so a steal has no step in it.
        voice.ampEnv.gateOn();
        voice.filterEnv.gateOn();

        // Layer 2's envelope runs only when the layer is on at the note, so with it off a voice
        // ends exactly when it did before the layer existed.
        if (layer2On)
            voice.layer2Env.gateOn();

        if (ringActive)
            voice.ringEnv.gateOn();

        if (paramOn(Param::LfoRetrigger))
        {
            // The start phase is read once, at the note: evaluate this voice's slots first, so a
            // note-time source (velocity, key, random) moves it for this note, not the slot's last.
            if (modulated(Param::LfoPhase))
                matrix->evaluateVoice(slot, voice.mod.all());

            const auto phase =
                modulated(Param::LfoPhase) ? voiceParam(slot, Param::LfoPhase) : param(Param::LfoPhase);
            voice.lfoPhase = wrap01(phase / 360.0f);
        }
    }

    voice.gate = true;
    voice.sounding = true;
    updateVoiceControl(slot, voice, currentTick);
}

void Dream80Engine::releaseVoice(int slot, float) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.gate = false;
    voice.ampEnv.gateOff();
    voice.filterEnv.gateOff();
    voice.layer2Env.gateOff();
}

void Dream80Engine::killVoice(int slot) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.gate = false;
    voice.killing = voice.sounding;
}

void Dream80Engine::setVoiceExpression(int slot, const NoteExpression& expression) noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return;

    auto& voice = voices[static_cast<std::size_t>(slot)];
    voice.bend = expression.bendSemitones;
    voice.pressure = expression.pressure;
    voice.mod.setExpression(expression.bend, expression.pressure, expression.slide);
}

bool Dream80Engine::isVoiceSounding(int slot) const noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return false;

    return voices[static_cast<std::size_t>(slot)].sounding;
}

RELIC_REGISTER_ENGINE(Dream80Engine)

} // namespace relic
