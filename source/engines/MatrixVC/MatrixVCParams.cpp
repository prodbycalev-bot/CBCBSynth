#include "MatrixVCParams.h"

#include <array>

namespace relic::matrixvc
{

namespace
{

constexpr std::array<std::string_view, 3> kEnvModeChoices{ "Single", "Repeat", "Gated" };

constexpr std::array<std::string_view, kNumRows> kRowNames{
    "Osc 1 sine", "Osc 1 ramp", "Osc 2 pulse", "Osc 2 triangle", "Osc 3 pulse", "Osc 3 triangle",
    "Noise",      "Ring mod",   "Filter",      "Envelope",       "Trapezoid",   "Stick X",
    "Stick Y",    "Keyboard",   "Velocity",    "Gate",
};

constexpr std::array<std::string_view, kNumColumns> kColumnNames{
    "Out left",    "Out right",   "Envelope in", "Ring in A",  "Ring in B", "Filter in",
    "Osc 1 pitch", "Osc 2 pitch", "Osc 3 pitch", "Cutoff",     "Resonance", "Osc 1 shape",
    "Osc 2 shape", "Osc 3 shape", "Env level",   "Decay time",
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

/** The joystick: one for the instrument, so a global destination. */
ParamSpec stick(std::string_view id, std::string_view name)
{
    return ParamSpec{
        .id = id,
        .name = name,
        .range = ParamRange::linear(-100.0f, 100.0f),
        .defaultPlain = 0.0f,
        .type = ParamType::Float,
        .unit = ParamUnit::Percent,
        .smoothing = SmoothMode::SampleLinear,
        .smoothingMs = 20.0f,
        .isModDestination = true,
        .modScope = ModScope::Global,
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

// Pitch is in semitones from middle C (C4, 261.6 Hz), which with key tracking on is the key
// played. -96 is about 1 Hz and +48 about 4.2 kHz, so any oscillator reaches down to the
// sub-audio rates the original's oscillators were used at as modulators.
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

/** Built on first use, so it never depends on static-initialisation order. */
const std::array<ParamSpec, kNumParams>& table()
{
    static const std::array<ParamSpec, kNumParams> t{
        // Oscillator 1: a sine with a shape control, and a ramp. Init: the ramp, tracking the key.
        continuous("engine.matrixvc.osc1.pitch", "Osc 1 Pitch", pitchRange(), 0.0f, ParamUnit::Semitones),
        continuous("engine.matrixvc.osc1.shape", "Osc 1 Shape", bipolarPercent(), 0.0f, ParamUnit::Percent),
        continuous("engine.matrixvc.osc1.sineLevel", "Osc 1 Sine", percent(), 0.0f, ParamUnit::Percent),
        continuous("engine.matrixvc.osc1.rampLevel", "Osc 1 Ramp", percent(), 80.0f, ParamUnit::Percent),
        toggle("engine.matrixvc.osc1.keyTrack", "Osc 1 Key Track", true),

        // Oscillator 2: a pulse whose width is the shape, and a triangle.
        continuous("engine.matrixvc.osc2.pitch", "Osc 2 Pitch", pitchRange(), -12.0f, ParamUnit::Semitones),
        continuous("engine.matrixvc.osc2.shape", "Osc 2 Shape", bipolarPercent(), 0.0f, ParamUnit::Percent),
        continuous("engine.matrixvc.osc2.pulseLevel", "Osc 2 Pulse", percent(), 80.0f, ParamUnit::Percent),
        continuous(
            "engine.matrixvc.osc2.triangleLevel", "Osc 2 Triangle", percent(), 80.0f, ParamUnit::Percent),
        toggle("engine.matrixvc.osc2.keyTrack", "Osc 2 Key Track", true),

        // Oscillator 3: as 2, and by default a slow modulator that ignores the keyboard.
        continuous("engine.matrixvc.osc3.pitch", "Osc 3 Pitch", pitchRange(), -72.0f, ParamUnit::Semitones),
        continuous("engine.matrixvc.osc3.shape", "Osc 3 Shape", bipolarPercent(), 0.0f, ParamUnit::Percent),
        continuous("engine.matrixvc.osc3.pulseLevel", "Osc 3 Pulse", percent(), 80.0f, ParamUnit::Percent),
        continuous(
            "engine.matrixvc.osc3.triangleLevel", "Osc 3 Triangle", percent(), 80.0f, ParamUnit::Percent),
        toggle("engine.matrixvc.osc3.keyTrack", "Osc 3 Key Track", false),

        // How far the oscillators wander, on top of what Age gives every engine.
        control("engine.matrixvc.osc.instability", "Instability", percent(), 50.0f, ParamUnit::Percent),

        continuous("engine.matrixvc.noise.level", "Noise", percent(), 80.0f, ParamUnit::Percent),
        continuous(
            "engine.matrixvc.noise.colour", "Noise Colour", bipolarPercent(), 0.0f, ParamUnit::Percent),

        continuous("engine.matrixvc.ring.level", "Ring Mod", percent(), 80.0f, ParamUnit::Percent),

        continuous("engine.matrixvc.filter.cutoff",
                   "Cutoff",
                   ParamRange::centred(20.0f, 18000.0f, 1000.0f),
                   2000.0f,
                   ParamUnit::Hertz,
                   SmoothMode::SampleGeometric),
        continuous("engine.matrixvc.filter.resonance", "Resonance", percent(), 20.0f, ParamUnit::Percent),
        continuous("engine.matrixvc.filter.drive", "Filter Drive", percent(), 30.0f, ParamUnit::Percent),
        continuous("engine.matrixvc.filter.level", "Filter Level", percent(), 100.0f, ParamUnit::Percent),
        control("engine.matrixvc.filter.keyTrack", "Filter Key Track", percent(), 50.0f, ParamUnit::Percent),

        // The trapezoid: attack, on, decay, off.
        control("engine.matrixvc.env.attack",
                "Attack",
                ParamRange::centred(0.002f, 1.0f, 0.05f),
                0.005f,
                ParamUnit::Seconds),
        control("engine.matrixvc.env.on",
                "On Time",
                ParamRange::centred(0.0f, 2.5f, 0.3f),
                0.3f,
                ParamUnit::Seconds),
        control("engine.matrixvc.env.decay",
                "Decay",
                ParamRange::centred(0.003f, 15.0f, 0.5f),
                0.4f,
                ParamUnit::Seconds),
        control("engine.matrixvc.env.off",
                "Off Time",
                ParamRange::centred(0.01f, 5.0f, 0.5f),
                0.5f,
                ParamUnit::Seconds),
        choice("engine.matrixvc.env.mode", "Envelope Mode", kEnvModeChoices, 0),
        continuous(
            "engine.matrixvc.env.signalLevel", "Envelope Level", percent(), 100.0f, ParamUnit::Percent),
        continuous(
            "engine.matrixvc.env.trapezoidLevel", "Trapezoid Level", percent(), 100.0f, ParamUnit::Percent),
        control("engine.matrixvc.env.velocity", "Velocity", percent(), 0.0f, ParamUnit::Percent),

        stick("engine.matrixvc.stick.x", "Stick X"),
        stick("engine.matrixvc.stick.y", "Stick Y"),
    };
    return t;
}

} // namespace

std::span<const std::string_view> rowNames() noexcept
{
    return kRowNames;
}

std::span<const std::string_view> columnNames() noexcept
{
    return kColumnNames;
}

std::span<const ParamSpec> params() noexcept
{
    return table();
}

} // namespace relic::matrixvc
