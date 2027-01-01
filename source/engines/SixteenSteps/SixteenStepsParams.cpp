#include "SixteenStepsParams.h"

#include <array>

namespace relic::sixteensteps
{

namespace
{

constexpr std::array<std::string_view, 2> kHoldClockChoices{ "Own", "Sequencer" };
constexpr std::array<std::string_view, 6> kDivisionChoices{ "1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32" };
constexpr std::array<float, 6> kStepsPerBeat{ 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f };
constexpr std::array<std::string_view, 4> kDirectionChoices{ "Forward", "Backward", "Ping-pong", "Random" };

constexpr std::array<std::string_view, kNumRows> kRowNames{
    "Osc 1 saw", "Osc 1 pulse", "Osc 2 saw", "Osc 2 pulse", "Osc 3 triangle", "Osc 3 sine",
    "Noise",     "Ring mod",    "Filter",    "Amp",         "Env 1",          "Env 2",
    "Seq A",     "Seq B",       "Seq C",     "Sample hold",
};

constexpr std::array<std::string_view, kNumColumns> kColumnNames{
    "Out left",    "Out right",   "Ring in A",   "Ring in B",   "Filter in",
    "Amp in",      "Osc 1 pitch", "Osc 2 pitch", "Osc 3 pitch", "Osc 1 width",
    "Osc 2 width", "Cutoff",      "Resonance",   "Amp level",   "Hold in",
};

constexpr std::array<std::string_view, kNumLanes> kLaneNames{ "Row A", "Row B", "Row C", "Gate" };

constexpr std::array<std::string_view, kNumSteps> kStepNames{
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16",
};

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

/** Continuous, read once per block: envelope times and amounts. */
ParamSpec control(std::string_view id,
                  std::string_view name,
                  ParamRange range,
                  float defaultPlain,
                  ParamUnit unit,
                  ModScope scope = ModScope::PerVoice)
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
        .modScope = scope,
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

ParamSpec integer(std::string_view id, std::string_view name, int minValue, int maxValue, int defaultValue)
{
    return ParamSpec{
        .id = id,
        .name = name,
        .range = ParamRange::integral(minValue, maxValue),
        .defaultPlain = static_cast<float>(defaultValue),
        .type = ParamType::Int,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
    };
}

// Pitch is in semitones from middle C (C4, 261.6 Hz), which with key tracking on is the key
// played. -96 is about 1 Hz and +48 about 4.2 kHz: the original's oscillators reached from
// sub-audio rates, where they were used as modulators, to the top of the audio range.
ParamRange pitchRange()
{
    return ParamRange::linear(-96.0f, 48.0f);
}

ParamRange percent()
{
    return ParamRange::linear(0.0f, 100.0f);
}

ParamRange bipolarPercent()
{
    return ParamRange::linear(-100.0f, 100.0f);
}

/** Pulse width, kept inside the oscillator's own limits. */
ParamRange widthRange()
{
    return ParamRange::linear(5.0f, 95.0f);
}

ParamRange attackRange()
{
    return ParamRange::centred(0.001f, 10.0f, 0.2f);
}

ParamRange decayRange()
{
    return ParamRange::centred(0.002f, 15.0f, 0.5f);
}

/** Built on first use, so it never depends on static-initialisation order. */
const std::array<ParamSpec, kNumParams>& table()
{
    static const std::array<ParamSpec, kNumParams> t{
        // Oscillator 1: a sawtooth and a pulse from one core. Init: the saw, tracking the key.
        continuous("engine.sixteensteps.osc1.pitch", "Osc 1 Pitch", pitchRange(), 0.0f, ParamUnit::Semitones),
        continuous("engine.sixteensteps.osc1.sawLevel", "Osc 1 Saw", percent(), 80.0f, ParamUnit::Percent),
        continuous(
            "engine.sixteensteps.osc1.pulseLevel", "Osc 1 Pulse", percent(), 80.0f, ParamUnit::Percent),
        continuous("engine.sixteensteps.osc1.width", "Osc 1 Width", widthRange(), 50.0f, ParamUnit::Percent),
        toggle("engine.sixteensteps.osc1.keyTrack", "Osc 1 Key Track", true),

        // Oscillator 2: as 1, and it can be synced to oscillator 1.
        continuous("engine.sixteensteps.osc2.pitch", "Osc 2 Pitch", pitchRange(), 0.0f, ParamUnit::Semitones),
        continuous("engine.sixteensteps.osc2.sawLevel", "Osc 2 Saw", percent(), 80.0f, ParamUnit::Percent),
        continuous(
            "engine.sixteensteps.osc2.pulseLevel", "Osc 2 Pulse", percent(), 80.0f, ParamUnit::Percent),
        continuous("engine.sixteensteps.osc2.width", "Osc 2 Width", widthRange(), 50.0f, ParamUnit::Percent),
        toggle("engine.sixteensteps.osc2.keyTrack", "Osc 2 Key Track", true),
        toggle("engine.sixteensteps.osc2.sync", "Osc 2 Sync", false),

        // Oscillator 3: a triangle and a sine; by default a slow modulator that ignores the keyboard.
        continuous(
            "engine.sixteensteps.osc3.pitch", "Osc 3 Pitch", pitchRange(), -72.0f, ParamUnit::Semitones),
        continuous(
            "engine.sixteensteps.osc3.triangleLevel", "Osc 3 Triangle", percent(), 80.0f, ParamUnit::Percent),
        continuous("engine.sixteensteps.osc3.sineLevel", "Osc 3 Sine", percent(), 80.0f, ParamUnit::Percent),
        toggle("engine.sixteensteps.osc3.keyTrack", "Osc 3 Key Track", false),

        continuous("engine.sixteensteps.noise.level", "Noise", percent(), 80.0f, ParamUnit::Percent),
        continuous(
            "engine.sixteensteps.noise.colour", "Noise Colour", bipolarPercent(), 0.0f, ParamUnit::Percent),

        continuous("engine.sixteensteps.ring.level", "Ring Mod", percent(), 80.0f, ParamUnit::Percent),

        continuous("engine.sixteensteps.filter.cutoff",
                   "Cutoff",
                   ParamRange::centred(20.0f, 18000.0f, 1000.0f),
                   2000.0f,
                   ParamUnit::Hertz,
                   SmoothMode::SampleGeometric),
        continuous("engine.sixteensteps.filter.resonance", "Resonance", percent(), 20.0f, ParamUnit::Percent),
        continuous("engine.sixteensteps.filter.drive", "Filter Drive", percent(), 30.0f, ParamUnit::Percent),
        continuous("engine.sixteensteps.filter.level", "Filter Level", percent(), 100.0f, ParamUnit::Percent),
        control(
            "engine.sixteensteps.filter.keyTrack", "Filter Key Track", percent(), 50.0f, ParamUnit::Percent),

        // The amplifier: its gain is AMP GAIN plus what is patched into AMP LEVEL.
        continuous("engine.sixteensteps.amp.gain", "Amp Gain", percent(), 0.0f, ParamUnit::Percent),
        control("engine.sixteensteps.amp.velocity", "Amp Velocity", percent(), 0.0f, ParamUnit::Percent),

        control("engine.sixteensteps.env1.attack", "Env 1 Attack", attackRange(), 0.005f, ParamUnit::Seconds),
        control("engine.sixteensteps.env1.decay", "Env 1 Decay", decayRange(), 0.3f, ParamUnit::Seconds),
        control("engine.sixteensteps.env1.sustain", "Env 1 Sustain", percent(), 80.0f, ParamUnit::Percent),
        control("engine.sixteensteps.env1.release", "Env 1 Release", decayRange(), 0.3f, ParamUnit::Seconds),
        control("engine.sixteensteps.env2.attack", "Env 2 Attack", attackRange(), 0.005f, ParamUnit::Seconds),
        control("engine.sixteensteps.env2.decay", "Env 2 Decay", decayRange(), 0.5f, ParamUnit::Seconds),
        control("engine.sixteensteps.env2.sustain", "Env 2 Sustain", percent(), 0.0f, ParamUnit::Percent),
        control("engine.sixteensteps.env2.release", "Env 2 Release", decayRange(), 0.5f, ParamUnit::Seconds),

        control("engine.sixteensteps.hold.rate",
                "Hold Rate",
                ParamRange::centred(0.1f, 50.0f, 5.0f),
                5.0f,
                ParamUnit::Hertz),
        choice("engine.sixteensteps.hold.clock", "Hold Clock", kHoldClockChoices, 0),

        // The sequencer: one for the instrument, so its controls are global.
        toggle("engine.sixteensteps.seq.run", "Seq Run", true),
        toggle("engine.sixteensteps.seq.sync", "Seq Sync", true),
        control("engine.sixteensteps.seq.rate",
                "Seq Rate",
                ParamRange::centred(0.1f, 50.0f, 4.0f),
                4.0f,
                ParamUnit::Hertz,
                ModScope::Global),
        choice("engine.sixteensteps.seq.division", "Seq Division", kDivisionChoices, 3),
        integer("engine.sixteensteps.seq.length", "Seq Length", 1, kNumSteps, kNumSteps),
        choice("engine.sixteensteps.seq.direction", "Seq Direction", kDirectionChoices, 0),
        control("engine.sixteensteps.seq.gateLength",
                "Seq Gate Length",
                ParamRange::linear(5.0f, 100.0f),
                50.0f,
                ParamUnit::Percent,
                ModScope::Global),
        control("engine.sixteensteps.seq.slew",
                "Seq Slew",
                percent(),
                0.0f,
                ParamUnit::Percent,
                ModScope::Global),
        toggle("engine.sixteensteps.seq.quantize", "Seq Quantize", true),
        toggle("engine.sixteensteps.seq.gatesEnvelopes", "Seq Gates Envelopes", false),
        toggle("engine.sixteensteps.seq.keyReset", "Seq Key Reset", true),
    };
    return t;
}

} // namespace

float stepsPerBeat(Division d) noexcept
{
    const auto i = static_cast<std::size_t>(static_cast<int>(d));
    return i < kStepsPerBeat.size() ? kStepsPerBeat[i] : 4.0f;
}

std::span<const std::string_view> rowNames() noexcept
{
    return kRowNames;
}

std::span<const std::string_view> columnNames() noexcept
{
    return kColumnNames;
}

std::span<const std::string_view> laneNames() noexcept
{
    return kLaneNames;
}

std::span<const std::string_view> stepNames() noexcept
{
    return kStepNames;
}

std::span<const ParamSpec> params() noexcept
{
    return table();
}

} // namespace relic::sixteensteps
