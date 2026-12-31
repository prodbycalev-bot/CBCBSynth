#pragma once

// Every parameter-shaped control in the editor, in one place.
//
// `key` names the control; `paramId` is the parameter it binds to. The synth panels bind to the
// globals and to the Dream80 engine, the only engine so far (docs/DSP_NOTES/Dream80.md); the
// engine IDs are spelled out here rather than included, so the GUI never depends on engine code
// (ADR-018), and a test checks that every ID named here exists in the plugin's registry. A
// control with no ID yet (the effects, the mod panels, the engine selector) is drawn, disabled
// and faded until its parameter is registered. The handoff asks for exactly this: "If a control
// in the mockup has no parameter yet, list it for review rather than adding one silently." The
// list, with what each control needs, is docs/GUI_PARAMETER_REVIEW.md.
//
// `designValue` / `designSteps` reproduce the positions shown in the reference image, so an
// unbound control sits where the design puts it. They are never reported as values: an unbound
// control's value text is an em dash.

#include "binding/ParamBinding.h"
#include "core/params/GlobalParams.h"

namespace relic::gui::catalogue
{

// --------------------------------------------------------------------------------------- Voice

inline constexpr ControlDef kVoiceMode{ "voice.mode", "VOICE", ids::kVoiceMode, 0.0f, 4 };
inline constexpr ControlDef kVoiceAge{ "voice.age", "AGE", ids::kAge, 0.25f, 0 };
inline constexpr ControlDef kVoiceCount{ "voice.voices", "VOICES", ids::kVoices, 0.25f, 0 };
inline constexpr ControlDef kVoiceGlide{ "voice.glide", "GLIDE", ids::kGlide, 0.3f, 0 };
inline constexpr ControlDef kVoiceLegato{ "voice.legato", "LEGATO", {}, 1.0f, 2 };

// --------------------------------------------------------------------------------- Oscillators

inline constexpr ControlDef kOscOn[] = { { "osc1.on", "OSC 1", "engine.dream80.osc1.on", 1.0f, 2 },
                                         { "osc2.on", "OSC 2", "engine.dream80.osc2.on", 1.0f, 2 },
                                         { "osc3.on", "OSC 3", "engine.dream80.osc3.on", 1.0f, 2 } };
inline constexpr ControlDef kOscRange[] = { { "osc1.range", "RANGE", "engine.dream80.osc1.range", 0.6f, 6 },
                                            { "osc2.range", "RANGE", "engine.dream80.osc2.range", 0.6f, 6 },
                                            { "osc3.range", "RANGE", "engine.dream80.osc3.range", 0.6f, 6 } };
inline constexpr ControlDef kOscWave[] = { { "osc1.wave", "WAVE", "engine.dream80.osc1.wave", 0.5f, 3 },
                                           { "osc2.wave", "WAVE", "engine.dream80.osc2.wave", 0.5f, 3 },
                                           { "osc3.wave", "WAVE", "engine.dream80.osc3.wave", 0.5f, 3 } };
inline constexpr ControlDef kOscFine[] = { { "osc1.fine", "FINE", "engine.dream80.osc1.fine", 0.5f, 0 },
                                           { "osc2.fine", "FINE", "engine.dream80.osc2.fine", 0.5f, 0 },
                                           { "osc3.fine", "FINE", "engine.dream80.osc3.fine", 0.5f, 0 } };
inline constexpr ControlDef kOscLevel[] = {
    { "osc1.level", "LEVEL", "engine.dream80.osc1.level", 0.75f, 0 },
    { "osc2.level", "LEVEL", "engine.dream80.osc2.level", 0.75f, 0 },
    { "osc3.level", "LEVEL", "engine.dream80.osc3.level", 0.75f, 0 }
};
inline constexpr ControlDef kOscMix[] = { { "mix.osc1", "OSC 1 MIX", {}, 0.7f, 0 },
                                          { "mix.osc2", "OSC 2 MIX", {}, 0.7f, 0 },
                                          { "mix.osc3", "OSC 3 MIX", {}, 0.7f, 0 } };
inline constexpr ControlDef kNoise{ "mix.noise", "NOISE", "engine.dream80.noise.level", 0.3f, 0 };
inline constexpr ControlDef kUnison{ "unison.voices", "UNISON", ids::kUnison, 1.0f / 3.0f, 4 };
inline constexpr ControlDef kDetune{ "unison.detune", "DETUNE", ids::kUnisonDetune, 0.35f, 0 };

// ----------------------------------------------------------------------------------------- LFO

inline constexpr ControlDef kLfoWave{ "lfo.wave", "WAVE", "engine.dream80.lfo.wave", 1.0f / 3.0f, 4 };
inline constexpr ControlDef kLfoRate{ "lfo.rate", "RATE", "engine.dream80.lfo.rate", 0.45f, 0 };
inline constexpr ControlDef kLfoAmount{ "lfo.amount", "AMOUNT", "engine.dream80.lfo.amount", 0.4f, 0 };
inline constexpr ControlDef kLfoSync{ "lfo.sync", "SYNC", "engine.dream80.lfo.sync", 1.0f, 2 };
inline constexpr ControlDef kLfoRetrig{ "lfo.retrig", "RETRIG", "engine.dream80.lfo.retrigger", 0.0f, 2 };
inline constexpr ControlDef kLfoPhase{ "lfo.phase", "PHASE", "engine.dream80.lfo.phase", 0.55f, 0 };

// -------------------------------------------------------------------------------------- Filter

/** Shared by the FILTER panel and the filter display: both edit the same four parameters. */
inline constexpr ControlDef kFilterType{ "filter.type", "TYPE", "engine.dream80.filter.type", 0.0f, 4 };
inline constexpr ControlDef kFilterCutoff{
    "filter.cutoff", "CUTOFF", "engine.dream80.filter.cutoff", 0.708f, 0
}; // 2.66 kHz
inline constexpr ControlDef kFilterResonance{
    "filter.resonance", "RESONANCE", "engine.dream80.filter.resonance", 0.32f, 0
};
inline constexpr ControlDef kFilterDrive{ "filter.drive", "DRIVE", "engine.dream80.filter.drive", 0.18f, 0 };
inline constexpr ControlDef kFilterKeyTrack{
    "filter.keytrack", "KEY TRK", "engine.dream80.filter.keyTrack", 0.56f, 0
};

inline constexpr ControlDef kDisplayModel{
    "display.filter.model", "FILTER MODEL", "engine.dream80.filter.type", 0.0f, 4
};
inline constexpr ControlDef kDisplayCutoff{
    "display.filter.cutoff", "CUTOFF", "engine.dream80.filter.cutoff", 0.708f, 0
};
inline constexpr ControlDef kDisplayRes{
    "display.filter.resonance", "RES", "engine.dream80.filter.resonance", 0.32f, 0
};
inline constexpr ControlDef kDisplayDrive{
    "display.filter.drive", "DRIVE", "engine.dream80.filter.drive", 0.18f, 0
};
inline constexpr ControlDef kDisplayKey{
    "display.filter.keytrack", "KEY", "engine.dream80.filter.keyTrack", 0.56f, 0
};

// ----------------------------------------------------------------------------------- Envelopes

inline constexpr ControlDef kEnv[2][4] = {
    { { "env1.attack", "ATTACK", "engine.dream80.amp.attack", 0.25f, 0 },
      { "env1.decay", "DECAY", "engine.dream80.amp.decay", 0.45f, 0 },
      { "env1.sustain", "SUSTAIN", "engine.dream80.amp.sustain", 0.6f, 0 },
      { "env1.release", "RELEASE", "engine.dream80.amp.release", 0.4f, 0 } },
    { { "env2.attack", "ATTACK", "engine.dream80.fenv.attack", 0.2f, 0 },
      { "env2.decay", "DECAY", "engine.dream80.fenv.decay", 0.4f, 0 },
      { "env2.sustain", "SUSTAIN", "engine.dream80.fenv.sustain", 0.35f, 0 },
      { "env2.release", "RELEASE", "engine.dream80.fenv.release", 0.45f, 0 } },
};

// ------------------------------------------------------------------------------------- Effects

// The editor's three effect panels show FX slots 1 to 3 (ADR-007), which start as the chorus, the
// tape delay and the plate. The LED is the slot's bypass, upside down; MIX is the slot's mix; the
// knobs are the slot's generic parameters, presented as parameter N of whatever effect the slot
// holds (EffectPanel follows it). The effect names here are each slot's default, which the
// catalogue's parameter names are checked against. DELAY TYPE and REVERB TYPE are not
// parameters but the slot's effect (ADR-007): they are menus over EffectSlotAccess.
inline constexpr ControlDef kChorusOn{ "fx.chorus.on", "CHORUS", "fx.slot1.bypass", 1.0f, 2, {}, {}, true };
inline constexpr ControlDef kChorusType{ "fx.chorus.type", "CHORUS TYPE", "fx.slot1.p01", 0.0f, 0,
                                         "bbdChorus",      "Mode" };
inline constexpr ControlDef kChorus[] = {
    { "fx.chorus.rate", "RATE", "fx.slot1.p02", 0.55f, 0, "bbdChorus", "Rate" },
    { "fx.chorus.depth", "DEPTH", "fx.slot1.p03", 0.5f, 0, "bbdChorus", "Depth" },
    { "fx.chorus.mix", "MIX", "fx.slot1.mix", 0.55f, 0 }
};

inline constexpr ControlDef kDelayOn{ "fx.delay.on", "DELAY", "fx.slot2.bypass", 1.0f, 2, {}, {}, true };
/** The delay's Time and Sync: TIME shows Time, or Sync's note value while SYNC is lit. */
inline constexpr std::string_view kDelayTimeParam = "fx.slot2.p01";
inline constexpr std::string_view kDelaySyncParam = "fx.slot2.p02";
inline constexpr ControlDef kDelaySync{
    "fx.delay.sync", "SYNC", kDelaySyncParam, 1.0f, 2, "tapeDelay", "Sync"
};
inline constexpr ControlDef kDelay[] = {
    { "fx.delay.time", "TIME", "fx.slot2.p01", 0.45f, 0, "tapeDelay", "Time" },
    { "fx.delay.feedback", "FEEDBACK", "fx.slot2.p03", 0.42f, 0, "tapeDelay", "Feedback" },
    { "fx.delay.mix", "MIX", "fx.slot2.mix", 0.45f, 0 },
    { "fx.delay.hpf", "HPF", "fx.slot2.p04", 0.35f, 0, "tapeDelay", "Low Cut" },
    { "fx.delay.lpf", "LPF", "fx.slot2.p05", 0.6f, 0, "tapeDelay", "High Cut" }
};

inline constexpr ControlDef kReverbOn{ "fx.reverb.on", "REVERB", "fx.slot3.bypass", 1.0f, 2, {}, {}, true };
inline constexpr ControlDef kReverb[] = {
    { "fx.reverb.size", "SIZE", "fx.slot3.p02", 0.55f, 0, "plateReverb", "Size" },
    { "fx.reverb.decay", "DECAY", "fx.slot3.p03", 0.5f, 0, "plateReverb", "Decay" },
    { "fx.reverb.damp", "DAMP", "fx.slot3.p04", 0.45f, 0, "plateReverb", "Damping" },
    { "fx.reverb.mix", "MIX", "fx.slot3.mix", 0.4f, 0 }
};

// --------------------------------------------------------------------------- Engine page (Dream80)

// The engine page (RELIC-045): every Dream80 parameter the shared panels have no place for. The
// design values are the parameters' defaults; the page is not in the reference image.

inline constexpr ControlDef kLayer2On{ "page.layer2.on", "ON", "engine.dream80.layer2.on", 0.0f, 2 };
inline constexpr ControlDef kLayer2Range{
    "page.layer2.range", "RANGE", "engine.dream80.layer2.range", 0.4f, 6
};
inline constexpr ControlDef kLayer2Wave{ "page.layer2.wave", "WAVE", "engine.dream80.layer2.wave", 0.0f, 3 };
inline constexpr ControlDef kLayer2[] = {
    { "page.layer2.fine", "FINE", "engine.dream80.layer2.fine", 0.5f, 0 },
    { "page.layer2.level", "LEVEL", "engine.dream80.layer2.level", 0.8f, 0 },
    { "page.layer2.brilliance", "BRILL", "engine.dream80.layer2.brilliance", 0.5f, 0 },
    { "page.layer2.resonance", "RES", "engine.dream80.layer2.resonance", 0.0f, 0 },
};
inline constexpr ControlDef kLayer2Env[] = {
    { "page.layer2.attack", "ATTACK", "engine.dream80.layer2.attack", 0.2f, 0 },
    { "page.layer2.decay", "DECAY", "engine.dream80.layer2.decay", 0.4f, 0 },
    { "page.layer2.sustain", "SUSTAIN", "engine.dream80.layer2.sustain", 0.8f, 0 },
    { "page.layer2.release", "RELEASE", "engine.dream80.layer2.release", 0.4f, 0 },
};

inline constexpr ControlDef kRing[] = {
    { "page.ring.depth", "DEPTH", "engine.dream80.ring.depth", 0.0f, 0 },
    { "page.ring.speed", "SPEED", "engine.dream80.ring.speed", 0.5f, 0 },
    { "page.ring.sweep", "SWEEP", "engine.dream80.ring.sweep", 0.5f, 0 },
    { "page.ring.attack", "ATTACK", "engine.dream80.ring.attack", 0.1f, 0 },
    { "page.ring.decay", "DECAY", "engine.dream80.ring.decay", 0.4f, 0 },
};
inline constexpr ControlDef kHighPass[] = {
    { "page.hpf.cutoff", "CUTOFF", "engine.dream80.hpf.cutoff", 0.0f, 0 },
    { "page.hpf.resonance", "RES", "engine.dream80.hpf.resonance", 0.0f, 0 },
};
inline constexpr ControlDef kPulseWidth{ "page.pulseWidth", "WIDTH", "engine.dream80.pulseWidth", 1.0f, 0 };

inline constexpr ControlDef kFilterEnvPage[] = {
    { "page.fenv.amount", "AMOUNT", "engine.dream80.filter.envAmount", 0.6f, 0 },
    { "page.fenv.initial", "INITIAL", "engine.dream80.fenv.initial", 0.0f, 0 },
    { "page.fenv.attackLevel", "PEAK", "engine.dream80.fenv.attackLevel", 1.0f, 0 },
};
inline constexpr ControlDef kVelocity{ "page.velocity", "TO AMP", "engine.dream80.amp.velocity", 0.5f, 0 };
inline constexpr ControlDef kPressure[] = {
    { "page.pressure.cutoff", "CUTOFF", "engine.dream80.filter.pressure", 0.0f, 0 },
    { "page.pressure.level", "LEVEL", "engine.dream80.pressure.level", 0.0f, 0 },
    { "page.pressure.pitch", "PITCH", "engine.dream80.pressure.pitch", 0.5f, 0 },
};

inline constexpr ControlDef kWheelVibrato{
    "page.wheel.vibrato", "VIBRATO", "engine.dream80.lfo.wheelVibrato", 0.0f, 0
};
inline constexpr ControlDef kRibbon[] = {
    { "page.ribbon", "POSITION", "engine.dream80.ribbon", 0.5f, 0 },
    { "page.ribbon.range", "RANGE", "engine.dream80.ribbon.range", 0.2f, 0 },
};
inline constexpr ControlDef kGlissando{ "page.glissando", "GLISS", "engine.dream80.glissando", 0.0f, 2 };

// ---------------------------------------------------------------------------- Header (selectors)

inline constexpr ControlDef kModel{ "header.model", "MODEL", {}, 0.0f, 0 };

// -------------------------------------------------------------------- View state (not parameters)

inline constexpr ControlDef kScopeMode{ "view.scope.mode", "DISPLAY", {}, 0.0f, 3 };
inline constexpr ControlDef kScopeTrigger{ "view.scope.trigger", "TRIGGER", {}, 0.0f, 2 };

} // namespace relic::gui::catalogue
