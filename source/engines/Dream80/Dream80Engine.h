#pragma once

#include "Dream80Params.h"
#include "engines/EngineBase/Engine.h"

#include "core/dsp/AgeModel.h"
#include "core/dsp/AnalogDrift.h"
#include "core/dsp/Envelope.h"
#include "core/dsp/LadderFilterLanes.h"
#include "core/dsp/Oscillator.h"
#include "core/dsp/OtaCascadeFilterLanes.h"
#include "core/dsp/SallenKeyFilter.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/params/ParamFrame.h"
#include "core/util/Rng.h"

#include <array>
#include <span>
#include <vector>

namespace relic
{

/** Dream80: a polyphonic subtractive voice in the manner of the large late-70s polysynths
    (docs/DSP_NOTES/Dream80.md).

    Per voice: three oscillators and noise into a series high-pass, then one of four low-pass
    models, an amplitude envelope and a filter envelope, an LFO, analog drift and per-voice
    component tolerances from the Age model. Pressure (polyphonic or channel) opens the filter, as
    the original's aftertouch "brilliance" did.

    Rates: oscillators, filters and envelopes run every sample at the engine's own (oversampled)
    rate. Pitch, filter coefficients and the LFO are updated every kControlInterval samples, which
    at 2x oversampling and 48 kHz is a 12 kHz control rate.
*/
class Dream80Engine final : public Engine
{
public:
    /** Samples between control-rate updates, at the engine's own rate. */
    static constexpr int kControlInterval = 8;

    /** Fade length for killVoice(), the click-free fast stop (ARCHITECTURE.md §6: 2-5 ms). */
    static constexpr float kKillSeconds = 0.003f;

    /** Per-voice output level before the pan: three full-level oscillators sum to about 2.4, so
        this keeps one voice near -6 dBFS and an eight-note chord short of clipping at the default
        master level. */
    static constexpr float kVoiceGain = 0.2f;

    Dream80Engine();

    [[nodiscard]] static const EngineDescriptor& descriptor() noexcept;

    [[nodiscard]] const EngineDescriptor& describe() const noexcept override { return descriptor(); }

    void prepare(const EnginePrepare& spec, ParameterRegistry& registry) override;
    void reset() noexcept override;
    void beginBlock(const ParameterRegistry& registry, const ModulationContext& context) noexcept override;
    void render(std::span<float> left, std::span<float> right) noexcept override;
    [[nodiscard]] int soundingVoiceCount() const noexcept override;

    void startVoice(int slot, const VoiceStart& start) noexcept override;
    void releaseVoice(int slot, float releaseVelocity) noexcept override;
    void killVoice(int slot) noexcept override;
    void setVoiceExpression(int slot, const NoteExpression& expression) noexcept override;
    [[nodiscard]] bool isVoiceSounding(int slot) const noexcept override;

private:
    struct Voice
    {
        std::array<dsp::Oscillator, dream80::kNumOscillators> oscillators{};
        Rng noise{ 1 };

        dsp::StateVariableFilter highPass;
        dsp::SallenKeyFilter snarl;
        dsp::StateVariableFilter morph;

        dsp::Envelope ampEnv;
        dsp::Envelope filterEnv;

        bool sounding = false;
        bool gate = false;

        float note = 60.0f;  ///< target pitch in semitones (MIDI note + unison detune)
        float pitch = 60.0f; ///< current pitch, gliding towards `note`
        bool hasPitch = false;
        float velocity = 0.0f;
        float panLeft = 0.70710678f;
        float panRight = 0.70710678f;

        float bend = 0.0f;
        float pressure = 0.0f;

        float lfoPhase = 0.0f;
        float filterEnvValue = 0.0f;
        float ampEnvValue = 0.0f;

        float killGain = 1.0f;
        bool killing = false;

        // This voice's copies of the values a mod slot can move (ADR-026), set each control tick.
        // Unmodulated they equal the tick's shared values exactly.
        VoiceModSources mod;
        std::array<float, dream80::kNumOscillators> oscLevel{};
        float noiseLevel = 0.0f;
        float highPassHz = 20.0f;
        float highPassQ = 0.7071f;
        float drive = 1.0f;
        float velocityAmount = 0.0f;

        /** Pressure to level, smoothed per control tick so a jump in pressure does not click. */
        float pressureGain = 1.0f;

        // The second layer and the ring modulator (ADR-032).
        dsp::Oscillator layer2Osc;
        dsp::StateVariableFilter layer2Filter;
        dsp::Envelope layer2Env;
        float layer2Level = 0.0f;

        dsp::Envelope ringEnv;
        float ringEnvValue = 0.0f;
        float ringPhase = 0.0f;
        float ringIncrement = 0.0f;
        float ringDepth = 0.0f;
    };

    /** Values for one control tick, shared by every voice. */
    struct Tick
    {
        std::array<float, dream80::kNumOscillators> oscLevel{};
        std::array<float, dream80::kNumOscillators> oscFineCents{};
        float noiseLevel = 0.0f;
        float pulseWidth = 0.5f;
        float highPassHz = 20.0f;
        float highPassResonance = 0.0f;
        float ribbonSemitones = 0.0f;
        float layer2Level = 0.0f;
        float layer2FineCents = 0.0f;
        float layer2Brilliance = 0.0f;
        float layer2Resonance = 0.0f;
        float ringDepth = 0.0f;
        float ringSpeedHz = 100.0f;
        float cutoffHz = 1000.0f;
        float resonance = 0.0f;
        float drive = 1.0f;
        float globalLfo = 0.0f;
    };

    [[nodiscard]] float param(dream80::Param p) const noexcept;

    /** True when a mod slot moves @p p: only then is a per-voice value worked out for it. */
    [[nodiscard]] bool modulated(dream80::Param p) const noexcept;

    /** @p p's value for voice @p v: its base value with this voice's modulation applied. Call
        only for a modulated parameter. */
    [[nodiscard]] float voiceParam(int v, dream80::Param p) const noexcept;

    /** A modulated parameter's base value moved by @p offset in normalised units: the base's
        normalised form is cached (refreshModulatedBases), so this is one conversion, not two. */
    [[nodiscard]] float modulatedValue(dream80::Param p, float offset) const noexcept;

    /** Caches each modulated parameter's base value in normalised form. Called wherever the base
        can change (block start, each control tick), so every voice reuses one conversion. */
    void refreshModulatedBases() noexcept;

    /** LFO phase per control tick for a rate in Hz, quantised to the tempo when synced. */
    [[nodiscard]] float lfoIncrementFor(float rateHz) const noexcept;

    [[nodiscard]] bool paramOn(dream80::Param p) const noexcept { return param(p) >= 0.5f; }

    [[nodiscard]] int paramChoice(dream80::Param p) const noexcept;

    [[nodiscard]] Tick advanceControl() noexcept;
    void updateVoiceControl(int v, Voice& voice, const Tick& tick) noexcept;
    void configureVoiceEnvelopes(int v, Voice& voice) noexcept;
    [[nodiscard]] float lfoValue(float phase) const noexcept;
    [[nodiscard]] float renderVoiceSample(Voice& voice) noexcept;
    [[nodiscard]] float voiceSource(Voice& voice) noexcept;
    [[nodiscard]] float voiceOutput(Voice& voice, float filtered) const noexcept;
    /** Renders every voice through @p groups, four voices to a register (the ladder's or the OTA
        cascade's lanes). */
    template<typename Lanes>
    void
    renderFilterGroups(std::vector<Lanes>& groups, std::span<float> left, std::span<float> right) noexcept;
    static void finishVoiceIfDone(Voice& voice) noexcept;

    double sampleRate = 96000.0;
    int maxVoices = 32;
    std::uint32_t unitSeed = 0;

    std::vector<Voice> voices;

    /** The transistor ladders, four voices to a register (ADR-008, RELIC-030): voice v is lane
        v % 4 of group v / 4. Per voice the arithmetic is LadderFilter's, bit for bit (tested in
        LadderFilterLanesTests), so grouping changes the cost and not the sound. */
    std::vector<dsp::LadderFilterLanes> ladderGroups;

    /** The OTA cascades, grouped the same way (RELIC-024). Per voice, OtaCascadeFilter's four-pole
        arithmetic bit for bit (OtaCascadeFilterLanesTests). */
    std::vector<dsp::OtaCascadeFilterLanes> otaGroups;

    ParamFrame frame;
    std::array<int, dream80::kNumParams> slots{};
    std::array<int, dream80::kNumParams> registryIndex{};

    /** This block's matrix, or null (ModulationContext). Not owned. */
    ModMatrix* matrix = nullptr;

    /** Which parameters a slot moves, looked up once per block: modulated() is then one read. */
    std::array<bool, dream80::kNumParams> paramModulated{};
    bool envelopesModulated = false;

    /** The modulated parameters' indices, and their bases in normalised form (refreshModulatedBases). */
    std::array<int, dream80::kNumParams> modulatedList{};
    int numModulated = 0;
    std::array<float, dream80::kNumParams> modBaseNormalised{};

    /** dream80::params(), fetched once: the accessor is a function-local static, whose guard would
        otherwise be checked on every per-voice conversion. */
    std::span<const ParamSpec> specs = dream80::params();
    Rng noteRandom{ 1 }; ///< the `noteRandom` source, from the unit's seeded stream
    int ageSlot = -1;
    int unitSlot = -1;
    int glideSlot = -1;

    dsp::AgeModel age;
    dsp::AnalogDrift drift;

    ModulationContext context{};

    // Per-block derived values.
    float glideCoefficient = 1.0f; ///< per control tick, 1 = no glide
    float lfoIncrement = 0.0f;     ///< phase per control tick
    float lfoAmountOctaves = 0.0f;
    float envAmountOctaves = 0.0f;
    float keyTrack = 0.0f;
    float pressureOctaves = 0.0f;
    float velocityAmount = 0.0f;
    float wheelVibrato = 0.0f;
    float pressureLevel = 0.0f;    ///< pressure to level, 0..1 (+6 dB at full)
    float pressurePitch = 0.0f;    ///< pressure to pitch, semitones at full pressure
    float pressureGainStep = 1.0f; ///< one-pole coefficient per control tick
    float ribbonRange = 2.0f;      ///< semitones at full ribbon travel
    bool glissando = false;
    bool layer2On = false;
    int layer2Octave = 0;
    dsp::Oscillator::Shape layer2Shape = dsp::Oscillator::Shape::Saw;
    float layer2Trim = 1.0f; ///< undoes layer 1's filter-model trim for layer 2 (one SVF)
    bool ringActive = false; ///< depth above zero, or modulated
    float ringSweepSemitones = 0.0f;
    float killStep = 0.01f;
    float filterTrim = kVoiceGain; // kVoiceGain times the active filter model's output trim
    dream80::FilterModel filterModel = dream80::FilterModel::Ladder24;
    std::array<bool, dream80::kNumOscillators> oscOn{};
    std::array<int, dream80::kNumOscillators> oscOctave{};
    std::array<dsp::Oscillator::Shape, dream80::kNumOscillators> oscShape{};

    float globalLfoPhase = 0.0f;
    int controlCountdown = 0;
    Tick currentTick{};
};

} // namespace relic
