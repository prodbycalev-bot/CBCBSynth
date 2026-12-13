#pragma once

// Every parameter-shaped control in the editor, in one place.
//
// `key` names the control; `paramId` is the parameter it binds to. Only two are non-empty, because
// only two of the reference's controls correspond to a parameter the project has today
// (global.voiceMode and global.age; see source/core/params/GlobalParams.h). Every other control is
// drawn, positioned and wired to a binding that will attach the moment its parameter is
// registered under an ID entered here, and until then is disabled and faded. The handoff asks for
// exactly this: "If a control in the mockup has no parameter yet, list it for review rather than
// adding one silently." The list, with what each control needs, is docs/GUI_PARAMETER_REVIEW.md.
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
inline constexpr ControlDef kVoiceCount{ "voice.voices", "VOICES", {}, 0.25f, 0 };
inline constexpr ControlDef kVoiceGlide{ "voice.glide", "GLIDE", {}, 0.3f, 0 };
inline constexpr ControlDef kVoiceLegato{ "voice.legato", "LEGATO", {}, 1.0f, 2 };

// --------------------------------------------------------------------------------- Oscillators

inline constexpr ControlDef kOscOn[] = { { "osc1.on", "OSC 1", {}, 1.0f, 2 },
                                         { "osc2.on", "OSC 2", {}, 1.0f, 2 },
                                         { "osc3.on", "OSC 3", {}, 1.0f, 2 } };
inline constexpr ControlDef kOscRange[] = { { "osc1.range", "RANGE", {}, 0.6f, 6 },
                                            { "osc2.range", "RANGE", {}, 0.6f, 6 },
                                            { "osc3.range", "RANGE", {}, 0.6f, 6 } };
inline constexpr ControlDef kOscWave[] = { { "osc1.wave", "WAVE", {}, 0.5f, 3 },
                                           { "osc2.wave", "WAVE", {}, 0.5f, 3 },
                                           { "osc3.wave", "WAVE", {}, 0.5f, 3 } };
inline constexpr ControlDef kOscFine[] = { { "osc1.fine", "FINE", {}, 0.5f, 0 },
                                           { "osc2.fine", "FINE", {}, 0.5f, 0 },
                                           { "osc3.fine", "FINE", {}, 0.5f, 0 } };
inline constexpr ControlDef kOscLevel[] = { { "osc1.level", "LEVEL", {}, 0.75f, 0 },
                                            { "osc2.level", "LEVEL", {}, 0.75f, 0 },
                                            { "osc3.level", "LEVEL", {}, 0.75f, 0 } };
inline constexpr ControlDef kOscMix[] = { { "mix.osc1", "OSC 1 MIX", {}, 0.7f, 0 },
                                          { "mix.osc2", "OSC 2 MIX", {}, 0.7f, 0 },
                                          { "mix.osc3", "OSC 3 MIX", {}, 0.7f, 0 } };
inline constexpr ControlDef kNoise{ "mix.noise", "NOISE", {}, 0.3f, 0 };
inline constexpr ControlDef kUnison{ "unison.voices", "UNISON", {}, 1.0f / 3.0f, 4 };
inline constexpr ControlDef kDetune{ "unison.detune", "DETUNE", {}, 0.35f, 0 };

// ----------------------------------------------------------------------------------------- LFO

inline constexpr ControlDef kLfoWave{ "lfo.wave", "WAVE", {}, 1.0f / 3.0f, 4 };
inline constexpr ControlDef kLfoRate{ "lfo.rate", "RATE", {}, 0.45f, 0 };
inline constexpr ControlDef kLfoAmount{ "lfo.amount", "AMOUNT", {}, 0.4f, 0 };
inline constexpr ControlDef kLfoSync{ "lfo.sync", "SYNC", {}, 1.0f, 2 };
inline constexpr ControlDef kLfoRetrig{ "lfo.retrig", "RETRIG", {}, 0.0f, 2 };
inline constexpr ControlDef kLfoPhase{ "lfo.phase", "PHASE", {}, 0.55f, 0 };

// -------------------------------------------------------------------------------------- Filter

/** Shared by the FILTER panel and the filter display: both edit the same four parameters. */
inline constexpr ControlDef kFilterType{ "filter.type", "TYPE", {}, 0.0f, 4 };
inline constexpr ControlDef kFilterCutoff{ "filter.cutoff", "CUTOFF", {}, 0.708f, 0 }; // 2.66 kHz
inline constexpr ControlDef kFilterResonance{ "filter.resonance", "RESONANCE", {}, 0.32f, 0 };
inline constexpr ControlDef kFilterDrive{ "filter.drive", "DRIVE", {}, 0.18f, 0 };
inline constexpr ControlDef kFilterKeyTrack{ "filter.keytrack", "KEY TRK", {}, 0.56f, 0 };

inline constexpr ControlDef kDisplayModel{ "display.filter.model", "FILTER MODEL", {}, 0.0f, 4 };
inline constexpr ControlDef kDisplayCutoff{ "display.filter.cutoff", "CUTOFF", {}, 0.708f, 0 };
inline constexpr ControlDef kDisplayRes{ "display.filter.resonance", "RES", {}, 0.32f, 0 };
inline constexpr ControlDef kDisplayDrive{ "display.filter.drive", "DRIVE", {}, 0.18f, 0 };
inline constexpr ControlDef kDisplayKey{ "display.filter.keytrack", "KEY", {}, 0.56f, 0 };

// ----------------------------------------------------------------------------------- Envelopes

inline constexpr ControlDef kEnv[2][4] = {
    { { "env1.attack", "ATTACK", {}, 0.25f, 0 },
      { "env1.decay", "DECAY", {}, 0.45f, 0 },
      { "env1.sustain", "SUSTAIN", {}, 0.6f, 0 },
      { "env1.release", "RELEASE", {}, 0.4f, 0 } },
    { { "env2.attack", "ATTACK", {}, 0.2f, 0 },
      { "env2.decay", "DECAY", {}, 0.4f, 0 },
      { "env2.sustain", "SUSTAIN", {}, 0.35f, 0 },
      { "env2.release", "RELEASE", {}, 0.45f, 0 } },
};

// ------------------------------------------------------------------------------------- Effects

inline constexpr ControlDef kChorusOn{ "fx.chorus.on", "CHORUS", {}, 1.0f, 2 };
inline constexpr ControlDef kChorusType{ "fx.chorus.type", "CHORUS TYPE", {}, 0.0f, 0 };
inline constexpr ControlDef kChorus[] = { { "fx.chorus.rate", "RATE", {}, 0.55f, 0 },
                                          { "fx.chorus.depth", "DEPTH", {}, 0.5f, 0 },
                                          { "fx.chorus.mix", "MIX", {}, 0.55f, 0 } };

inline constexpr ControlDef kDelayOn{ "fx.delay.on", "DELAY", {}, 1.0f, 2 };
inline constexpr ControlDef kDelayType{ "fx.delay.type", "DELAY TYPE", {}, 0.0f, 0 };
inline constexpr ControlDef kDelaySync{ "fx.delay.sync", "SYNC", {}, 1.0f, 2 };
inline constexpr ControlDef kDelay[] = { { "fx.delay.time", "TIME", {}, 0.45f, 0 },
                                         { "fx.delay.feedback", "FEEDBACK", {}, 0.42f, 0 },
                                         { "fx.delay.mix", "MIX", {}, 0.45f, 0 },
                                         { "fx.delay.hpf", "HPF", {}, 0.35f, 0 },
                                         { "fx.delay.lpf", "LPF", {}, 0.6f, 0 } };

inline constexpr ControlDef kReverbOn{ "fx.reverb.on", "REVERB", {}, 1.0f, 2 };
inline constexpr ControlDef kReverbType{ "fx.reverb.type", "REVERB TYPE", {}, 0.0f, 0 };
inline constexpr ControlDef kReverb[] = { { "fx.reverb.size", "SIZE", {}, 0.55f, 0 },
                                          { "fx.reverb.decay", "DECAY", {}, 0.5f, 0 },
                                          { "fx.reverb.damp", "DAMP", {}, 0.45f, 0 },
                                          { "fx.reverb.mix", "MIX", {}, 0.4f, 0 } };

// ---------------------------------------------------------------------------- Header (selectors)

inline constexpr ControlDef kModel{ "header.model", "MODEL", {}, 0.0f, 0 };

// -------------------------------------------------------------------- View state (not parameters)

inline constexpr ControlDef kScopeMode{ "view.scope.mode", "DISPLAY", {}, 0.0f, 3 };
inline constexpr ControlDef kScopeTrigger{ "view.scope.trigger", "TRIGGER", {}, 0.0f, 2 };

} // namespace relic::gui::catalogue
