#include "Dream80Params.h"

#include <array>

namespace relic::dream80
{

namespace
{

constexpr std::array<std::string_view, 6> kRangeChoices{ "32'", "16'", "8'", "4'", "2'", "1'" };
constexpr std::array<int, 6> kRangeOctaves{ -2, -1, 0, 1, 2, 3 };
constexpr std::array<std::string_view, 3> kWaveChoices{ "Saw", "Pulse", "Sine" };
constexpr std::array<std::string_view, 4> kFilterChoices{ "Ladder 24", "Snarl 12", "Morph 12", "OTA 24" };
constexpr std::array<std::string_view, 4> kLfoChoices{ "Sine", "Triangle", "Saw", "Square" };

/** Continuous, smoothed per sample, modulatable per voice: the signal-path controls. */
ParamSpec continuous(std::string_view id,
                     std::string_view name,
                     ParamRange range,
                     float defaultPlain,
                     ParamUnit unit,
                     SmoothMode smoothing = SmoothMode::SampleLinear)
{
    return ParamSpec{
        .id = id,
        .name = name,
        .range = range,
        .defaultPlain = defaultPlain,
        .type = ParamType::Float,
        .unit = unit,
        .smoothing = smoothing,
        .smoothingMs = 20.0f,
        .isModDestination = true,
        .modScope = ModScope::PerVoice,
        .modRate = ModRate::Audio,
    };
}

/** Continuous, read once per block: envelope times, rates, amounts. */
ParamSpec
control(std::string_view id, std::string_view name, ParamRange range, float defaultPlain, ParamUnit unit)
{
    return ParamSpec{
        .id = id,
        .name = name,
        .range = range,
        .defaultPlain = defaultPlain,
        .type = ParamType::Float,
        .unit = unit,
        .smoothing = SmoothMode::Block,
        .smoothingMs = 0.0f,
        .isModDestination = true,
        .modScope = ModScope::PerVoice,
        .modRate = ModRate::Control,
    };
}

ParamSpec choice(std::string_view id,
                 std::string_view name,
                 std::span<const std::string_view> choices,
                 int defaultIndex)
{
    return ParamSpec{
        .id = id,
        .name = name,
        .range = ParamRange::integral(0, static_cast<int>(choices.size()) - 1),
        .defaultPlain = static_cast<float>(defaultIndex),
        .type = ParamType::Choice,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
        .choices = choices,
    };
}

ParamSpec toggle(std::string_view id, std::string_view name, bool defaultOn)
{
    return ParamSpec{
        .id = id,
        .name = name,
        .range = ParamRange::integral(0, 1),
        .defaultPlain = defaultOn ? 1.0f : 0.0f,
        .type = ParamType::Bool,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
    };
}

ParamRange seconds(float minSeconds, float maxSeconds, float centre)
{
    return ParamRange::centred(minSeconds, maxSeconds, centre);
}

/** Built on first use, so it never depends on static-initialisation order (ParamRange::skewed is
    not constexpr). */
const std::array<ParamSpec, kNumParams>& table()
{
    static const std::array<ParamSpec, kNumParams> t{
        // Oscillators. Init sound: oscillator 1, a saw at 8'; 2 and 3 are off, ready as a detuned
        // second saw and a 16' sub.
        toggle("engine.dream80.osc1.on", "Osc 1", true),
        choice("engine.dream80.osc1.range", "Osc 1 Range", kRangeChoices, 2),
        choice("engine.dream80.osc1.wave", "Osc 1 Wave", kWaveChoices, 0),
        continuous("engine.dream80.osc1.fine",
                   "Osc 1 Fine",
                   ParamRange::linear(-100.0f, 100.0f),
                   0.0f,
                   ParamUnit::Cents),
        continuous("engine.dream80.osc1.level",
                   "Osc 1 Level",
                   ParamRange::linear(0.0f, 100.0f),
                   80.0f,
                   ParamUnit::Percent),
        toggle("engine.dream80.osc2.on", "Osc 2", false),
        choice("engine.dream80.osc2.range", "Osc 2 Range", kRangeChoices, 2),
        choice("engine.dream80.osc2.wave", "Osc 2 Wave", kWaveChoices, 0),
        continuous("engine.dream80.osc2.fine",
                   "Osc 2 Fine",
                   ParamRange::linear(-100.0f, 100.0f),
                   7.0f,
                   ParamUnit::Cents),
        continuous("engine.dream80.osc2.level",
                   "Osc 2 Level",
                   ParamRange::linear(0.0f, 100.0f),
                   80.0f,
                   ParamUnit::Percent),
        toggle("engine.dream80.osc3.on", "Osc 3", false),
        choice("engine.dream80.osc3.range", "Osc 3 Range", kRangeChoices, 1),
        choice("engine.dream80.osc3.wave", "Osc 3 Wave", kWaveChoices, 1),
        continuous("engine.dream80.osc3.fine",
                   "Osc 3 Fine",
                   ParamRange::linear(-100.0f, 100.0f),
                   0.0f,
                   ParamUnit::Cents),
        continuous("engine.dream80.osc3.level",
                   "Osc 3 Level",
                   ParamRange::linear(0.0f, 100.0f),
                   60.0f,
                   ParamUnit::Percent),
        continuous("engine.dream80.pulseWidth",
                   "Pulse Width",
                   ParamRange::linear(5.0f, 50.0f),
                   50.0f,
                   ParamUnit::Percent),
        continuous("engine.dream80.noise.level",
                   "Noise",
                   ParamRange::linear(0.0f, 100.0f),
                   0.0f,
                   ParamUnit::Percent),

        // The series high-pass ahead of the low-pass is the original's voice filter (DSP notes);
        // at its minimum it is out of the path.
        continuous("engine.dream80.hpf.cutoff",
                   "High-Pass",
                   ParamRange::centred(20.0f, 4000.0f, 200.0f),
                   20.0f,
                   ParamUnit::Hertz,
                   SmoothMode::SampleGeometric),

        choice("engine.dream80.filter.type", "Filter Type", kFilterChoices, 0),
        continuous("engine.dream80.filter.cutoff",
                   "Cutoff",
                   ParamRange::centred(20.0f, 20000.0f, 1000.0f),
                   3000.0f,
                   ParamUnit::Hertz,
                   SmoothMode::SampleGeometric),
        continuous("engine.dream80.filter.resonance",
                   "Resonance",
                   ParamRange::linear(0.0f, 100.0f),
                   15.0f,
                   ParamUnit::Percent),
        continuous("engine.dream80.filter.drive",
                   "Drive",
                   ParamRange::linear(0.0f, 100.0f),
                   20.0f,
                   ParamUnit::Percent),
        control("engine.dream80.filter.keyTrack",
                "Key Track",
                ParamRange::linear(0.0f, 100.0f),
                50.0f,
                ParamUnit::Percent),
        control("engine.dream80.filter.envAmount",
                "Filter Env",
                ParamRange::linear(-100.0f, 100.0f),
                40.0f,
                ParamUnit::Percent),
        control("engine.dream80.filter.pressure",
                "Pressure to Cutoff",
                ParamRange::linear(0.0f, 100.0f),
                50.0f,
                ParamUnit::Percent),

        control("engine.dream80.amp.attack",
                "Amp Attack",
                seconds(0.001f, 10.0f, 0.3f),
                0.005f,
                ParamUnit::Seconds),
        control(
            "engine.dream80.amp.decay", "Amp Decay", seconds(0.005f, 20.0f, 0.6f), 0.4f, ParamUnit::Seconds),
        control("engine.dream80.amp.sustain",
                "Amp Sustain",
                ParamRange::linear(0.0f, 100.0f),
                80.0f,
                ParamUnit::Percent),
        control("engine.dream80.amp.release",
                "Amp Release",
                seconds(0.005f, 20.0f, 0.6f),
                0.3f,
                ParamUnit::Seconds),
        control("engine.dream80.fenv.attack",
                "Filter Attack",
                seconds(0.001f, 10.0f, 0.3f),
                0.005f,
                ParamUnit::Seconds),
        control("engine.dream80.fenv.decay",
                "Filter Decay",
                seconds(0.005f, 20.0f, 0.6f),
                0.5f,
                ParamUnit::Seconds),
        control("engine.dream80.fenv.sustain",
                "Filter Sustain",
                ParamRange::linear(0.0f, 100.0f),
                30.0f,
                ParamUnit::Percent),
        control("engine.dream80.fenv.release",
                "Filter Release",
                seconds(0.005f, 20.0f, 0.6f),
                0.4f,
                ParamUnit::Seconds),
        control("engine.dream80.amp.velocity",
                "Velocity",
                ParamRange::linear(0.0f, 100.0f),
                50.0f,
                ParamUnit::Percent),

        choice("engine.dream80.lfo.wave", "LFO Wave", kLfoChoices, 1),
        control("engine.dream80.lfo.rate",
                "LFO Rate",
                ParamRange::centred(0.02f, 40.0f, 3.0f),
                4.0f,
                ParamUnit::Hertz),
        control("engine.dream80.lfo.amount",
                "LFO to Cutoff",
                ParamRange::linear(0.0f, 100.0f),
                0.0f,
                ParamUnit::Percent),
        toggle("engine.dream80.lfo.sync", "LFO Sync", false),
        toggle("engine.dream80.lfo.retrigger", "LFO Retrigger", false),
        control(
            "engine.dream80.lfo.phase", "LFO Phase", ParamRange::linear(0.0f, 360.0f), 0.0f, ParamUnit::None),
        control("engine.dream80.lfo.wheelVibrato",
                "Wheel Vibrato",
                ParamRange::linear(0.0f, 2.0f),
                0.5f,
                ParamUnit::Semitones),

        // RELIC-029. The original's high-pass has its own resonance; its filter envelope starts
        // from an initial level and rises to an attack level before decaying; its touch response
        // sends pressure to level and pitch as well as brightness; its portamento can step in
        // semitones (glissando); its ribbon bends pitch.
        continuous("engine.dream80.hpf.resonance",
                   "HPF Resonance",
                   ParamRange::linear(0.0f, 100.0f),
                   0.0f,
                   ParamUnit::Percent),
        control("engine.dream80.fenv.initial",
                "Filter Initial Level",
                ParamRange::linear(0.0f, 100.0f),
                0.0f,
                ParamUnit::Percent),
        control("engine.dream80.fenv.attackLevel",
                "Filter Attack Level",
                ParamRange::linear(0.0f, 100.0f),
                100.0f,
                ParamUnit::Percent),
        control("engine.dream80.pressure.level",
                "Pressure to Level",
                ParamRange::linear(0.0f, 100.0f),
                0.0f,
                ParamUnit::Percent),
        control("engine.dream80.pressure.pitch",
                "Pressure to Pitch",
                ParamRange::linear(-2.0f, 2.0f),
                0.0f,
                ParamUnit::Semitones),
        toggle("engine.dream80.glissando", "Glissando", false),
        continuous(
            "engine.dream80.ribbon", "Ribbon", ParamRange::linear(-100.0f, 100.0f), 0.0f, ParamUnit::Percent),
        control("engine.dream80.ribbon.range",
                "Ribbon Range",
                ParamRange::linear(0.0f, 12.0f),
                2.0f,
                ParamUnit::Semitones),

        // The second layer (ADR-032): one oscillator through its own 12 dB low-pass, which follows
        // the main cutoff offset by its brilliance, and its own amplitude envelope.
        toggle("engine.dream80.layer2.on", "Layer 2", false),
        choice("engine.dream80.layer2.range", "Layer 2 Range", kRangeChoices, 2),
        choice("engine.dream80.layer2.wave", "Layer 2 Wave", kWaveChoices, 0),
        continuous("engine.dream80.layer2.fine",
                   "Layer 2 Fine",
                   ParamRange::linear(-100.0f, 100.0f),
                   0.0f,
                   ParamUnit::Cents),
        continuous("engine.dream80.layer2.level",
                   "Layer 2 Level",
                   ParamRange::linear(0.0f, 100.0f),
                   80.0f,
                   ParamUnit::Percent),
        continuous("engine.dream80.layer2.brilliance",
                   "Layer 2 Brilliance",
                   ParamRange::linear(-48.0f, 48.0f),
                   0.0f,
                   ParamUnit::Semitones),
        continuous("engine.dream80.layer2.resonance",
                   "Layer 2 Resonance",
                   ParamRange::linear(0.0f, 100.0f),
                   0.0f,
                   ParamUnit::Percent),
        control("engine.dream80.layer2.attack",
                "Layer 2 Attack",
                seconds(0.001f, 10.0f, 0.3f),
                0.005f,
                ParamUnit::Seconds),
        control("engine.dream80.layer2.decay",
                "Layer 2 Decay",
                seconds(0.005f, 20.0f, 0.6f),
                0.4f,
                ParamUnit::Seconds),
        control("engine.dream80.layer2.sustain",
                "Layer 2 Sustain",
                ParamRange::linear(0.0f, 100.0f),
                80.0f,
                ParamUnit::Percent),
        control("engine.dream80.layer2.release",
                "Layer 2 Release",
                seconds(0.005f, 20.0f, 0.6f),
                0.3f,
                ParamUnit::Seconds),

        // The ring modulator: the voice times a sine, with an attack-decay envelope that sweeps
        // the sine's speed.
        continuous("engine.dream80.ring.depth",
                   "Ring Depth",
                   ParamRange::linear(0.0f, 100.0f),
                   0.0f,
                   ParamUnit::Percent),
        continuous("engine.dream80.ring.speed",
                   "Ring Speed",
                   ParamRange::centred(1.0f, 2000.0f, 100.0f),
                   100.0f,
                   ParamUnit::Hertz,
                   SmoothMode::SampleGeometric),
        control("engine.dream80.ring.sweep",
                "Ring Sweep",
                ParamRange::linear(-48.0f, 48.0f),
                0.0f,
                ParamUnit::Semitones),
        control("engine.dream80.ring.attack",
                "Ring Attack",
                seconds(0.001f, 10.0f, 0.3f),
                0.001f,
                ParamUnit::Seconds),
        control("engine.dream80.ring.decay",
                "Ring Decay",
                seconds(0.005f, 20.0f, 0.6f),
                1.0f,
                ParamUnit::Seconds),
    };

    return t;
}

} // namespace

int rangeOctaves(int choice) noexcept
{
    if (choice < 0 || choice >= static_cast<int>(kRangeOctaves.size()))
        return 0;

    return kRangeOctaves[static_cast<std::size_t>(choice)];
}

std::span<const ParamSpec> params() noexcept
{
    const auto& t = table();
    return { t.data(), t.size() };
}

} // namespace relic::dream80
