#pragma once

#include "MatrixVCParams.h"
#include "engines/EngineBase/Engine.h"
#include "engines/EngineBase/PinMatrix.h"

#include "core/dsp/AgeModel.h"
#include "core/dsp/AnalogDrift.h"
#include "core/dsp/DiodeLadderFilterLanes.h"
#include "core/dsp/Envelope.h"
#include "core/dsp/Oscillator.h"
#include "core/params/ParamFrame.h"
#include "core/util/Rng.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace relic
{

/** Matrix VC: a small modular voice patched on a pin matrix, in the manner of the late-60s British
    portable modulars (docs/DSP_NOTES/MatrixVC.md).

    Per voice: three oscillators (a shaped sine and a ramp; two pulse-and-triangle pairs), noise
    with a colour control, a ring modulator, a diode ladder filter that self-oscillates, and a
    trapezoid envelope that drives its own amplifier. What connects to what is the pin matrix
    (matrixvc::Row sources, matrixvc::Column destinations): audio into the ring modulator, filter,
    amplifier and outputs, and control voltages into pitch, cutoff, resonance, shape, amplifier
    level and decay time. The joystick's two axes are sources on the matrix.

    Patching order: each sample, the oscillators, noise, trapezoid and fixed sources are computed
    first, then the ring modulator, the filter and the amplifier, each from what is patched into
    it. A connection into a module later in that order is immediate; one into an earlier module
    (the filter's output into an oscillator's pitch, say) sees the previous sample's value. At the
    engine's oversampled rate that is a 10 µs delay, and it is what makes such feedback patches
    computable at all.

    The pins are engine state (ADR-033): atomics the editor writes, compiled into per-column lists
    at a block start whenever they changed.
*/
class MatrixVCEngine final : public Engine
{
public:
    /** Samples between control-rate updates, at the engine's own rate. Equal to every other
        engine's (ADR-033). */
    static constexpr int kControlInterval = 8;

    /** Fade for killVoice() and for the end of a voice whose trapezoid has finished. */
    static constexpr float kKillSeconds = 0.003f;

    /** Per-voice output level. The default patch plays one note at about -26 dBFS RMS
        (MatrixVCTests prints it), as a single Dream80 note does, so switching engines does not
        jump in level. A voice's outputs are railed at 4 (MatrixVCEngine.cpp), so one voice never
        passes 1.0 however it is patched. */
    static constexpr float kVoiceGain = 0.25f;

    /** Octaves a full pin (level 1) of a full-scale source moves pitch or cutoff. The keyboard
        source is scaled so that a full pin from it tracks the keyboard exactly. */
    static constexpr float kCvOctaves = 4.0f;

    /** Octaves a full pin moves the decay time, up or down. */
    static constexpr float kDecayCvOctaves = 3.0f;

    MatrixVCEngine();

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

    /** The patch a new instance and Init start from: oscillator 1's ramp into the filter, the
        filter into the envelope's amplifier, the amplifier to both outputs. */
    static void applyDefaultPatch(PinMatrix& matrix) noexcept;

private:
    using Param = matrixvc::Param;
    using Row = matrixvc::Row;
    using Column = matrixvc::Column;

    static constexpr int kNumRows = matrixvc::kNumRows;
    static constexpr int kNumColumns = matrixvc::kNumColumns;

    /** One pin, compiled: which source feeds a column, and how much. */
    struct Pin
    {
        int row = 0;
        float gain = 0.0f;
    };

    /** Values set each control tick, per voice: the parameters after this voice's modulation. */
    struct Controls
    {
        std::array<float, matrixvc::kNumOscillators> baseHz{};
        std::array<float, matrixvc::kNumOscillators> shape{};
        std::array<float, 6> level{}; ///< by Row, Osc1Sine .. Osc3Triangle
        float noiseLevel = 0.0f;
        float noiseColour = 0.0f;
        float ringLevel = 0.0f;
        float cutoffHz = 1000.0f;
        float resonance = 0.0f;
        float filterLevel = 1.0f;
        float signalLevel = 1.0f;
        float trapezoidLevel = 1.0f;
    };

    struct Voice
    {
        dsp::Oscillator osc1Ramp; ///< oscillator 1's sine is computed from this one's phase
        dsp::Oscillator osc2Pulse;
        dsp::Oscillator osc2Triangle;
        dsp::Oscillator osc3Pulse;
        dsp::Oscillator osc3Triangle;
        Rng noise{ 1 };
        float noiseLowpass = 0.0f;
        dsp::Envelope trapezoid;
        float trapezoidNow = 0.0f; ///< this sample's trapezoid, read again after the filter

        /** Every source's latest value, by Row: what a pin into an earlier module reads. */
        std::array<float, kNumRows> sources{};

        Controls controls;
        float velocityGain = 1.0f;
        float panLeft = 1.0f;
        float panRight = 1.0f;

        bool sounding = false;
        bool gate = false;
        float note = 60.0f;  ///< target pitch in semitones (MIDI note + unison detune)
        float pitch = 60.0f; ///< current pitch, gliding towards `note`
        bool hasPitch = false;
        float velocity = 0.0f;
        float bend = 0.0f;

        float killGain = 1.0f;
        bool killing = false;

        VoiceModSources mod;
    };

    // ---- parameters
    [[nodiscard]] float param(Param p) const noexcept;

    [[nodiscard]] bool paramOn(Param p) const noexcept { return param(p) >= 0.5f; }

    [[nodiscard]] bool modulated(Param p) const noexcept;
    [[nodiscard]] float modulatedValue(Param p, float offset) const noexcept;
    [[nodiscard]] float voiceValue(int v, Param p, float shared) const noexcept;
    [[nodiscard]] float globalValue(Param p, float shared) const noexcept;

    // ---- control rate
    void advanceControl() noexcept;
    void updateVoiceControl(int v, Voice& voice) noexcept;
    void configureEnvelope(int v, Voice& voice) noexcept;
    void compilePins() noexcept;
    [[nodiscard]] float maxCutoffHz() const noexcept;
    static void setOscillatorFrequency(Voice& voice, int oscillator, float hz) noexcept;
    static void setOscillatorShape(Voice& voice, int oscillator, float shape) noexcept;

    // ---- audio rate
    /** What is patched into a column: the sum of its pins' sources. Defined here so it inlines into
        the per-sample code, which calls it for every patched input of every voice. */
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

    /** One sample of a voice in two halves around its filter, so the filters of four voices run
        as one call (RELIC-026): first every source and processor up to the filter's input, which
        it returns, then, given the filter's output, the rest. */
    [[nodiscard]] float renderVoiceToFilter(int v, Voice& voice) noexcept;
    void renderVoiceFromFilter(int v, Voice& voice, float filterOutput, float& left, float& right) noexcept;

    [[nodiscard]] dsp::DiodeLadderFilterLanes& filterGroup(int v) noexcept
    {
        return filterGroups[static_cast<std::size_t>(v / kFilterLanes)];
    }

    [[nodiscard]] static int filterLane(int v) noexcept { return v % kFilterLanes; }

    static void finishVoiceIfDone(Voice& voice) noexcept;

    double sampleRate = 96000.0;
    int maxVoices = 32;
    std::uint32_t unitSeed = 0;

    std::vector<Voice> voices;

    /** Every voice's diode ladder, four voices to a group: voice v is lane v % 4 of group v / 4.
        Each lane is the scalar DiodeLadderFilter bit for bit (DiodeLadderFilterLanesTests), so the
        grouping changes the cost and not the sound. */
    static constexpr int kFilterLanes = dsp::DiodeLadderFilterLanes::kNumLanes;
    std::vector<dsp::DiodeLadderFilterLanes> filterGroups;

    PinMatrix pins{ matrixvc::rowNames(), matrixvc::columnNames() };
    std::uint32_t compiledVersion = 0;
    bool pinsCompiled = false;
    std::array<std::array<Pin, kNumRows>, kNumColumns> pinsByColumn{};
    std::array<int, kNumColumns> pinCount{};
    std::array<bool, kNumRows> rowUsed{}; ///< a row with no pin out of it is not computed

    ParamFrame frame;
    std::array<int, matrixvc::kNumParams> slots{};
    std::array<int, matrixvc::kNumParams> registryIndex{};
    std::array<bool, matrixvc::kNumParams> paramModulated{};
    std::array<float, matrixvc::kNumParams> tickValue{};         ///< shared values this control tick
    std::array<float, matrixvc::kNumParams> modBaseNormalised{}; ///< for the modulated ones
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
    float instabilityScale = 1.0f;
    float filterKeyTrack = 0.0f;
    float noiseCoefficient = 0.0f;
    float darkNoiseGain = 1.0f;
    float killStep = 0.0f;
    matrixvc::EnvMode envMode = matrixvc::EnvMode::Single;
    float stickX = 0.0f;
    float stickY = 0.0f;
};

} // namespace relic
