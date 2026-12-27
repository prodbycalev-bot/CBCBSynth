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
using dsp::OtaCascadeFilter;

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

/** Below this the high-pass is out of the signal path (its minimum is 20 Hz). */
constexpr float kHighPassBypassHz = 21.0f;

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
        voice.ota.prepare(sampleRate);
        voice.ota.setSlope(OtaCascadeFilter::Slope::FourPole);
        voice.ampEnv.prepare(sampleRate);
        voice.filterEnv.prepare(sampleRate);
    }

    ladderGroups.assign(static_cast<std::size_t>((maxVoices + dsp::LadderFilterLanes::kNumLanes - 1) /
                                                 dsp::LadderFilterLanes::kNumLanes),
                        dsp::LadderFilterLanes{});

    for (auto& group : ladderGroups)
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
        const auto registryIndex = registry.indexOf(dream80::params()[static_cast<std::size_t>(p)].id);
        slots[static_cast<std::size_t>(p)] = registryIndex >= 0 ? frame.slotFor(registryIndex) : -1;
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

    reset();
}

void Dream80Engine::reset() noexcept
{
    for (auto& group : ladderGroups)
        group.reset();

    for (auto& voice : voices)
    {
        voice.highPass.reset();
        voice.snarl.reset();
        voice.morph.reset();
        voice.ota.reset();
        voice.ampEnv.reset();
        voice.filterEnv.reset();
        voice.sounding = false;
        voice.gate = false;
        voice.hasPitch = false;
        voice.killGain = 1.0f;
        voice.killing = false;
        voice.filterEnvValue = 0.0f;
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
        return dream80::params()[static_cast<std::size_t>(dream80::index(p))].defaultPlain;

    return frame.base(slot);
}

int Dream80Engine::paramChoice(Param p) const noexcept
{
    return static_cast<int>(std::lround(param(p)));
}

void Dream80Engine::beginBlock(const ParameterRegistry& registry,
                               const EngineBlockContext& blockContext) noexcept
{
    context = blockContext;
    frame.snapshotTargets(registry);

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

    // LFO rate, quantised to a power-of-two number of beats when synced.
    auto rateHz = param(Param::LfoRate);

    if (paramOn(Param::LfoSync) && context.bpm > 0.0)
    {
        const auto beatsPerSecond = static_cast<float>(context.bpm / 60.0);
        const auto beats = std::clamp(
            std::exp2(std::round(std::log2(beatsPerSecond / rateHz))), kMinSyncBeats, kMaxSyncBeats);
        rateHz = beatsPerSecond / beats;
    }

    lfoIncrement = rateHz * tickSeconds;

    lfoAmountOctaves = param(Param::LfoAmount) * 0.01f * kLfoAmountOctaves;
    envAmountOctaves = param(Param::FilterEnvAmount) * 0.01f * kEnvAmountOctaves;
    keyTrack = param(Param::KeyTrack) * 0.01f;
    pressureOctaves = param(Param::PressureToCutoff) * 0.01f * kPressureOctaves;
    velocityAmount = param(Param::VelocityToAmp) * 0.01f;
    wheelVibrato = param(Param::WheelVibrato);
    killStep = static_cast<float>(1.0 / (kKillSeconds * sampleRate));
    filterModel = static_cast<dream80::FilterModel>(std::clamp(paramChoice(Param::FilterType), 0, 3));
    filterTrim = kVoiceGain * std::pow(10.0f, kFilterTrimDb[static_cast<std::size_t>(filterModel)] / 20.0f);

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

    for (int v = 0; v < maxVoices; ++v)
        configureVoiceEnvelopes(v, voices[static_cast<std::size_t>(v)]);
}

void Dream80Engine::configureVoiceEnvelopes(int v, Voice& voice) noexcept
{
    // Component tolerance: each voice's envelope capacitors are a little off, by the same factor
    // for every stage, as one timing resistor network would be.
    const auto timeRatio = age.envelopeTimeRatio(v);

    EnvelopeParams amp;
    amp.attack = param(Param::AmpAttack) * timeRatio;
    amp.decay = param(Param::AmpDecay) * timeRatio;
    amp.sustain = param(Param::AmpSustain) * 0.01f;
    amp.release = param(Param::AmpRelease) * timeRatio;
    voice.ampEnv.setParams(amp);

    EnvelopeParams filter;
    filter.attack = param(Param::FilterAttack) * timeRatio;
    filter.decay = param(Param::FilterDecay) * timeRatio;
    filter.sustain = param(Param::FilterSustain) * 0.01f;
    filter.release = param(Param::FilterRelease) * timeRatio;
    voice.filterEnv.setParams(filter);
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
    t.cutoffHz = advance(Param::Cutoff);
    t.resonance = advance(Param::Resonance) * 0.01f;
    t.drive = kMinDriveFactor * std::exp2(advance(Param::Drive) * 0.01f * kDriveOctaves);

    globalLfoPhase = wrap01(globalLfoPhase + lfoIncrement);
    t.globalLfo = lfoValue(globalLfoPhase);
    return t;
}

void Dream80Engine::updateVoiceControl(int v, Voice& voice, const Tick& tick) noexcept
{
    voice.pitch += (voice.note - voice.pitch) * glideCoefficient;

    float lfo = tick.globalLfo;

    if (paramOn(Param::LfoRetrigger))
    {
        voice.lfoPhase = wrap01(voice.lfoPhase + lfoIncrement);
        lfo = lfoValue(voice.lfoPhase);
    }

    const auto basePitch = voice.pitch + voice.bend + wheelVibrato * context.modWheel * lfo;

    for (int o = 0; o < dream80::kNumOscillators; ++o)
    {
        const auto i = static_cast<std::size_t>(o);

        if (!oscOn[i])
            continue;

        const auto cents = tick.oscFineCents[i] + drift.pitchOffsetCents(age, v, o);
        auto& osc = voice.oscillators[i];
        osc.setFrequency(midiToHz(basePitch + 12.0f * static_cast<float>(oscOctave[i]) + 0.01f * cents));
        osc.setShape(oscShape[i]);
        osc.setPulseWidth(tick.pulseWidth);
    }

    const auto pressure = std::max(voice.pressure, context.channelPressure);
    const auto octaves = envAmountOctaves * voice.filterEnvValue + keyTrack * (voice.note - 60.0f) / 12.0f +
                         lfoAmountOctaves * lfo + pressureOctaves * pressure;
    const auto maxCutoff = kMaxCutoffFraction * static_cast<float>(sampleRate);
    const auto cutoff =
        std::clamp(tick.cutoffHz * age.filterCutoffRatio(v) * std::exp2(octaves), kMinCutoffHz, maxCutoff);
    const auto resonance = std::clamp(tick.resonance * age.filterResonanceRatio(v), 0.0f, 1.0f);

    switch (filterModel)
    {
    case dream80::FilterModel::Ladder24:
    {
        auto& group = ladderGroups[static_cast<std::size_t>(v / dsp::LadderFilterLanes::kNumLanes)];
        const auto lane = v % dsp::LadderFilterLanes::kNumLanes;
        group.setCutoff(lane, cutoff);
        group.setResonance(lane, resonance);
        group.setDrive(lane, tick.drive);
        break;
    }
    case dream80::FilterModel::Snarl12:
        voice.snarl.setCutoff(cutoff);
        voice.snarl.setResonance(resonance);
        voice.snarl.setClipDrive(tick.drive);
        break;
    case dream80::FilterModel::Morph12:
        voice.morph.setCutoff(cutoff);
        voice.morph.setResonance(resonance);
        break;
    case dream80::FilterModel::Ota24:
        voice.ota.setCutoff(cutoff);
        voice.ota.setResonance(resonance);
        voice.ota.setDrive(tick.drive);
        break;
    }

    if (tick.highPassHz > kHighPassBypassHz)
        voice.highPass.setCutoff(std::min(tick.highPassHz, maxCutoff));
}

// ---------------------------------------------------------------------------------------- render

float Dream80Engine::voiceSource(Voice& voice, const Tick& tick) noexcept
{
    float mix = 0.0f;

    for (std::size_t o = 0; o < voice.oscillators.size(); ++o)
    {
        if (oscOn[o])
            mix += tick.oscLevel[o] * voice.oscillators[o].nextSample();
    }

    if (tick.noiseLevel > 0.0f)
        mix += tick.noiseLevel * voice.noise.nextBipolar();

    if (tick.highPassHz > kHighPassBypassHz)
        mix = voice.highPass.processSample(mix).highpass;

    return mix;
}

float Dream80Engine::voiceOutput(Voice& voice, float filtered) const noexcept
{
    const auto amp = voice.ampEnv.nextSample();
    voice.filterEnvValue = voice.filterEnv.nextSample();

    // The fast fade of a kill, or its reversal when a killed voice is restarted.
    if (voice.killing)
        voice.killGain = std::max(0.0f, voice.killGain - killStep);
    else if (voice.killGain < 1.0f)
        voice.killGain = std::min(1.0f, voice.killGain + killStep);

    const auto velocityGain = 1.0f - velocityAmount * (1.0f - voice.velocity);
    return filtered * amp * velocityGain * voice.killGain * filterTrim;
}

float Dream80Engine::renderVoiceSample(Voice& voice, const Tick& tick) noexcept
{
    const auto mix = voiceSource(voice, tick);
    float y = 0.0f;

    switch (filterModel)
    {
    case dream80::FilterModel::Ladder24: break; // rendered by renderLadderGroups()
    case dream80::FilterModel::Snarl12: y = voice.snarl.processSample(mix); break;
    case dream80::FilterModel::Morph12: y = voice.morph.processSample(mix).lowpass; break;
    case dream80::FilterModel::Ota24: y = voice.ota.processSample(mix) * std::max(1.0f, tick.drive); break;
    }

    return voiceOutput(voice, y);
}

void Dream80Engine::finishVoiceIfDone(Voice& voice) noexcept
{
    // Finished: the release has ended, or a kill has faded out.
    if (!voice.ampEnv.active() || (voice.killing && voice.killGain <= 0.0f))
    {
        voice.sounding = false;
        voice.gate = false;
        voice.ampEnv.reset();
        voice.filterEnv.reset();
        voice.killGain = 1.0f;
        voice.killing = false;
    }
}

void Dream80Engine::renderLadderGroups(std::span<float> left, std::span<float> right) noexcept
{
    // Sample-major within a group of four, groups in voice order. For any one output sample the
    // voices are still summed in voice order 0, 1, 2, ..., exactly as the one-voice-at-a-time path
    // sums them, so the mix is bit-identical as well as each voice.
    //
    // A group with no sounding voice is skipped, so its ladders hold their state as an idle
    // LadderFilter does. A silent voice in a group that is playing is fed zeros: its leftover
    // state decays, where an idle LadderFilter's would have frozen. It is inaudible either way
    // (the state is from a finished release) and is the one place the grouping can differ.
    constexpr auto kLanes = dsp::LadderFilterLanes::kNumLanes;
    const auto length = static_cast<int>(left.size());
    const auto makeUp = std::max(1.0f, currentTick.drive);

    for (int g = 0; g * kLanes < maxVoices; ++g)
    {
        std::array<Voice*, kLanes> members{};
        std::array<float, kLanes> gainLeft{};
        std::array<float, kLanes> gainRight{};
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
            anySounding = true;
        }

        if (!anySounding)
            continue;

        auto& group = ladderGroups[static_cast<std::size_t>(g)];

        for (int i = 0; i < length; ++i)
        {
            alignas(16) std::array<float, kLanes> in{};

            for (std::size_t lane = 0; lane < kLanes; ++lane)
            {
                if (members[lane] != nullptr)
                    in[lane] = voiceSource(*members[lane], currentTick);
            }

            alignas(16) std::array<float, kLanes> out{};
            group.processSample(dsp::FloatLanes::load_aligned(in.data())).store_aligned(out.data());

            const auto at = static_cast<std::size_t>(i);

            for (std::size_t lane = 0; lane < kLanes; ++lane)
            {
                if (members[lane] == nullptr)
                    continue;

                const auto y = voiceOutput(*members[lane], out[lane] * makeUp);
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

        if (filterModel == dream80::FilterModel::Ladder24)
        {
            const auto start = static_cast<std::size_t>(position);
            const auto count = static_cast<std::size_t>(length);
            renderLadderGroups(left.subspan(start, count), right.subspan(start, count));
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
                    const auto y = renderVoiceSample(voice, currentTick);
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

    // Constant-power pan.
    const auto angle = (std::clamp(start.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * std::numbers::pi_v<float>;
    voice.panLeft = std::cos(angle);
    voice.panRight = std::sin(angle);

    voice.killing = false;

    if (!wasSounding)
        voice.killGain = 1.0f;

    if (!(start.legato && wasSounding))
    {
        // From the current level (EnvelopeParams::retriggerFromStart is false): a stolen voice's
        // envelope continues instead of jumping, so a steal has no step in it.
        voice.ampEnv.gateOn();
        voice.filterEnv.gateOn();

        if (paramOn(Param::LfoRetrigger))
            voice.lfoPhase = wrap01(param(Param::LfoPhase) / 360.0f);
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
}

bool Dream80Engine::isVoiceSounding(int slot) const noexcept
{
    if (slot < 0 || slot >= maxVoices)
        return false;

    return voices[static_cast<std::size_t>(slot)].sounding;
}

RELIC_REGISTER_ENGINE(Dream80Engine)

} // namespace relic
