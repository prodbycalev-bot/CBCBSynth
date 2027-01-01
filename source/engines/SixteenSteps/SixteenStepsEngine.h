#pragma once

#include "SixteenStepsParams.h"
#include "engines/EngineBase/Engine.h"
#include "engines/EngineBase/PinMatrix.h"

#include "core/dsp/AgeModel.h"
#include "core/dsp/AnalogDrift.h"
#include "core/dsp/Envelope.h"
#include "core/dsp/LadderFilterLanes.h"
#include "core/dsp/Oscillator.h"
#include "core/params/ParamFrame.h"
#include "core/util/Rng.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace relic
{

/** Sixteen Steps: a studio modular of the early 70s, its modules connected by a matrix of switches,
    with a step sequencer (docs/DSP_NOTES/SixteenSteps.md).

    Per voice: three oscillators (two saw-and-pulse cores, one triangle-and-sine core; oscillator 2
    can sync to 1), noise with a colour control, a ring modulator, a four-pole transistor ladder
    filter that self-oscillates, an amplifier, two ADSR envelopes and a sample-and-hold. What
    connects to what is the pin matrix (sixteensteps::Row sources, sixteensteps::Column
    destinations), as on Matrix VC.

    For the instrument: one step sequencer, up to 16 steps of three control-voltage rows and a gate
    row (the pattern, sixteensteps::Lane), clocked at its own rate or from the host's tempo. Its
    rows are pin sources in every voice, so a sequence patched into a pitch transposes whatever
    key is held; with SEQ GATES ENVELOPES on, its gate opens and closes the envelopes of every
    held voice, so holding one key plays the sequence.

    Patching order, each sample: the sequencer, then in each voice the oscillators, noise,
    envelopes and sample-and-hold, then the ring modulator, the filter and the amplifier, each from
    what is patched into it. A connection into an earlier module sees the previous sample's value,
    as on Matrix VC (MatrixVCEngine.h).

    The pins and the pattern are engine state (ADR-033, ADR-035): atomics the editor writes,
    compiled at a block start whenever they changed.
*/
class SixteenStepsEngine final : public Engine
{
public:
    /** Samples between control-rate updates, at the engine's own rate. Equal to every other
        engine's (ADR-033). */
    static constexpr int kControlInterval = 8;

    /** Fade for killVoice() and for the end of a voice whose envelope 1 has finished. */
    static constexpr float kKillSeconds = 0.003f;

    /** Per-voice output level: the default patch plays one note at about the level of a single
        Dream80 or Matrix VC note (SixteenStepsTests prints it). */
    static constexpr float kVoiceGain = 0.25f;

    /** Octaves a full pin (level 1) of a full-scale source moves pitch or cutoff. With SEQ QUANTIZE
        on, a row A step moves in 1/48ths, so through a full pin each is one semitone. */
    static constexpr float kCvOctaves = 4.0f;

    /** Pulse width moved by a full pin into a WIDTH column: from 50 % to 5 % or 95 %. */
    static constexpr float kWidthPerCv = 0.45f;

    SixteenStepsEngine();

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

    [[nodiscard]] juce::var getState() const override;
    bool setState(const juce::var& state, int version) override;
    void resetState() override;

    [[nodiscard]] PinMatrix* pinMatrix() noexcept override { return &pins; }

    [[nodiscard]] PinMatrix* stepPattern() noexcept override { return &pattern; }

    /** The patch a new instance and Init start from: oscillator 1's saw into the filter, the filter
        into the amplifier, envelope 1 into the amplifier's level, the amplifier to both outputs. */
    static void applyDefaultPatch(PinMatrix& matrix) noexcept;

    /** The pattern a new instance and Init start from: every row at 0, every step's gate open. */
    static void applyDefaultPattern(PinMatrix& steps) noexcept;

    /** The step the sequencer is on, 0-based, for the editor and tests. Audio thread only. */
    [[nodiscard]] int currentStep() const noexcept { return sequencer.step; }

private:
    using Param = sixteensteps::Param;
    using Row = sixteensteps::Row;
    using Column = sixteensteps::Column;
    using Lane = sixteensteps::Lane;

    static constexpr int kNumRows = sixteensteps::kNumRows;
    static constexpr int kNumColumns = sixteensteps::kNumColumns;
    static constexpr int kNumSteps = sixteensteps::kNumSteps;

    /** One pin, compiled: which source feeds a column, and how much. */
    struct Pin
    {
        int row = 0;
        float gain = 0.0f;
    };

    /** Values set each control tick, per voice: the parameters after this voice's modulation. */
    struct Controls
    {
        std::array<float, 3> baseHz{};
        std::array<float, 2> width{}; ///< oscillators 1 and 2, 0..1
        std::array<float, 6> level{}; ///< by Row, Osc1Saw .. Osc3Sine
        float noiseLevel = 0.0f;
        float noiseColour = 0.0f;
        float ringLevel = 0.0f;
        float cutoffHz = 1000.0f;
        float resonance = 0.0f;
        float filterLevel = 1.0f;
        float ampGain = 0.0f;
        float holdIncrement = 0.0f; ///< sample-and-hold clock, cycles per sample
    };

    struct Voice
    {
        dsp::Oscillator osc1Saw;
        dsp::Oscillator osc1Pulse;
        dsp::Oscillator osc2Saw;
        dsp::Oscillator osc2Pulse;
        dsp::Oscillator osc3Triangle;
        dsp::Oscillator osc3Sine;
        Rng noise{ 1 };
        float noiseLowpass = 0.0f;
        dsp::Envelope env1;
        dsp::Envelope env2;
        bool envelopesOpen = false; ///< the envelopes' gate: the key, and the sequencer's when it gates them

        float holdPhase = 0.0f;
        float holdValue = 0.0f;

        /** Every source's latest value, by Row: what a pin into an earlier module reads. */
        std::array<float, kNumRows> sources{};

        Controls controls;
        float velocityGain = 1.0f;
        float panLeft = 1.0f;
        float panRight = 1.0f;

        bool sounding = false;
        bool gate = false;   ///< the key is down
        float note = 60.0f;  ///< target pitch in semitones (MIDI note + unison detune)
        float pitch = 60.0f; ///< current pitch, gliding towards `note`
        bool hasPitch = false;
        float velocity = 0.0f;
        float bend = 0.0f;

        float killGain = 1.0f;
        bool killing = false;

        VoiceModSources mod;
    };

    /** The step sequencer: one for the instrument. */
    struct Sequencer
    {
        double phase = 0.0; ///< through the current step, 0..1
        int step = 0;
        int pingPongDirection = 1;
        std::array<float, 3> output{}; ///< rows A, B and C, slewed
        bool gateHigh = false;         ///< this step plays and is within its gate length
        bool stepped = false;          ///< a new step began on this sample
        bool gateFell = false;         ///< the gate closed on this sample
    };

    // ---- parameters
    [[nodiscard]] float param(Param p) const noexcept;

    [[nodiscard]] bool paramOn(Param p) const noexcept { return param(p) >= 0.5f; }

    [[nodiscard]] int paramChoice(Param p, int maxIndex) const noexcept;
    [[nodiscard]] bool modulated(Param p) const noexcept;
    [[nodiscard]] float modulatedValue(Param p, float offset) const noexcept;
    [[nodiscard]] float voiceValue(int v, Param p, float shared) const noexcept;
    [[nodiscard]] float globalValue(Param p, float shared) const noexcept;

    [[nodiscard]] float tick(Param p) const noexcept
    {
        return tickValue[static_cast<std::size_t>(sixteensteps::index(p))];
    }

    // ---- control rate
    void advanceControl() noexcept;
    void updateVoiceControl(int v, Voice& voice) noexcept;
    void configureEnvelopes(int v, Voice& voice) noexcept;
    void compilePins() noexcept;
    void compilePattern() noexcept;
    void readSwitches() noexcept;
    [[nodiscard]] float maxCutoffHz() const noexcept;

    // ---- the sequencer
    void advanceSequencer() noexcept;
    void moveToNextStep() noexcept;
    void restartSequencer() noexcept;

    [[nodiscard]] bool stepPlays(int step) const noexcept
    {
        return compiledGate[static_cast<std::size_t>(step)];
    }

    [[nodiscard]] float stepTarget(int lane, int step) const noexcept;

    // ---- audio rate
    /** What is patched into a column: the sum of its pins' sources. */
    [[nodiscard]] float column(const Voice& voice, Column c) const noexcept
    {
        const auto ci = static_cast<std::size_t>(c);
        float sum = 0.0f;

        for (int k = 0; k < pinCount[ci]; ++k)
        {
            const auto& pin = pinsByColumn[ci][static_cast<std::size_t>(k)];
            sum += pin.gain * voice.sources[static_cast<std::size_t>(pin.row)];
        }

        return sum;
    }

    [[nodiscard]] bool patched(Column c) const noexcept { return pinCount[static_cast<std::size_t>(c)] > 0; }

    [[nodiscard]] bool used(Row r) const noexcept { return rowUsed[static_cast<std::size_t>(r)]; }

    /** One sample of a voice in two halves around its filter, so the filters of four voices run
        as one call, as Matrix VC's do (RELIC-026). */
    [[nodiscard]] float renderVoiceToFilter(int v, Voice& voice) noexcept;
    void renderVoiceFromFilter(int v, Voice& voice, float filterOutput, float& left, float& right) noexcept;

    /** The sequencer's gate reaching one voice's envelopes, for this sample. */
    void gateEnvelopes(Voice& voice) const noexcept;

    [[nodiscard]] dsp::LadderFilterLanes& filterGroup(int v) noexcept
    {
        return filterGroups[static_cast<std::size_t>(v / kFilterLanes)];
    }

    [[nodiscard]] static int filterLane(int v) noexcept { return v % kFilterLanes; }

    static void finishVoiceIfDone(Voice& voice) noexcept;

    double sampleRate = 96000.0;
    int maxVoices = 32;
    std::uint32_t unitSeed = 0;

    std::vector<Voice> voices;

    /** Every voice's ladder, four voices to a group: voice v is lane v % 4 of group v / 4. */
    static constexpr int kFilterLanes = dsp::LadderFilterLanes::kNumLanes;
    std::vector<dsp::LadderFilterLanes> filterGroups;

    PinMatrix pins{ sixteensteps::rowNames(), sixteensteps::columnNames() };
    std::uint32_t compiledVersion = 0;
    bool pinsCompiled = false;
    std::array<std::array<Pin, kNumRows>, kNumColumns> pinsByColumn{};
    std::array<int, kNumColumns> pinCount{};
    std::array<bool, kNumRows> rowUsed{}; ///< a row with no pin out of it is not computed

    PinMatrix pattern{ sixteensteps::laneNames(), sixteensteps::stepNames() };
    std::uint32_t compiledPatternVersion = 0;
    bool patternCompiled = false;
    std::array<std::array<float, kNumSteps>, 3> compiledRows{};
    std::array<bool, kNumSteps> compiledGate{};

    Sequencer sequencer;
    Rng sequencerRandom{ 1 };
    double stepsPerSecond = 4.0;
    double gateLength = 0.5;
    float slewCoefficient = 1.0f;
    int sequenceLength = kNumSteps;
    sixteensteps::Direction direction = sixteensteps::Direction::Forward;
    bool sequencerRunning = true;
    bool sequencerGatesEnvelopes = false;
    bool quantizeRowA = true;
    bool keyReset = true;
    bool holdFollowsSequencer = false;

    ParamFrame frame;
    std::array<int, sixteensteps::kNumParams> slots{};
    std::array<int, sixteensteps::kNumParams> registryIndex{};
    std::array<bool, sixteensteps::kNumParams> paramModulated{};
    std::array<float, sixteensteps::kNumParams> tickValue{};         ///< shared values this control tick
    std::array<float, sixteensteps::kNumParams> modBaseNormalised{}; ///< for the modulated ones
    int ageSlot = -1;
    int unitSlot = -1;
    int glideSlot = -1;

    ModMatrix* matrix = nullptr;
    ModulationContext context;

    dsp::AgeModel age;
    dsp::AnalogDrift drift;
    Rng noteRandom{ 1 };

    int controlCountdown = 0;
    float glideCoefficient = 1.0f;
    float noiseCoefficient = 0.0f;
    float darkNoiseGain = 1.0f;
    float killStep = 0.0f;
};

} // namespace relic
