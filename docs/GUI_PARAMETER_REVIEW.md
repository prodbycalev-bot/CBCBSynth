# GUI parameter review

The GUI handoff asks: *"Every control attaches to the matching existing parameter, using the
project's parameter ID rules exactly. Don't invent new IDs or a new naming scheme. If a control in
the mockup has no parameter yet, list it for review rather than adding one silently."*

This is that list. The editor (`source/gui`, ADR-018) draws every control in the reference image.
A control binds to a parameter only where the project already registers one. Today the global
registry (`source/core/params/GlobalParams.h`) has six parameters, and two of them have a control in
the design. Every other control is drawn in place, disabled, faded to `tokens::alpha::kUnbound`,
shows an em dash instead of a value, and tells screen readers it is not available yet. It never
writes anything. `tests/gui/BindingTests.cpp` checks all of this, and `tests/gui/ReviewDocTests.cpp`
fails if a control is missing from this document.

**No parameter IDs are proposed here.** IDs are permanent once released (ARCHITECTURE.md §4.1), so
each one is chosen when its system is built and registered, not ahead of time by the GUI. The
"Namespace" column gives only the §4.1 namespace the parameter will live in. Once a parameter is
registered, binding its control is a one-line change: set `paramId` on the control's entry in
`source/gui/panels/ControlCatalogue.h`.

## Bound today

| Control key | Caption | Parameter | Notes |
|---|---|---|---|
| `voice.mode` | VOICE | `global.voiceMode` | Choices come from the parameter: Poly, Mono, Legato, Unison. The reference shows Poly / Mono / Legato; the parameter also has Unison, and the menu offers it. |
| `voice.age` | AGE | `global.age` | The reference labels it ANALOG. It is the brief's Age control (§5, "Component variance"), which already exists as `global.age`, so it uses the project's name. |

## Not bound yet: controls

Phase is when the project's roadmap builds the system that owns the parameter. "Engine" means the
parameter belongs to the active engine (`engine.<id>.*`): the design's oscillator, LFO, filter and
envelope sections are one engine's voice, and every engine registers its own.

### Header

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `header.model` | MODEL | The engine selector. Not a host parameter: switching engines is structural (ARCHITECTURE.md §8, swap protocol) and is stored as `activeEngineId` in plugin state (§9). It shows "No engine loaded" because no engine is registered, and it names no model that does not exist. | (state, not a parameter) | 4 |

### Voice

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `voice.voices` | VOICES | Voice count | `global.*` | 3 |
| `voice.glide` | GLIDE | Glide time | `global.*` | 3 |
| `voice.legato` | LEGATO | Legato on/off. `global.voiceMode` already has a Legato mode; whether this LED is that mode or a separate switch is open question 4 below. | `global.*` | 3 |

### Oscillators

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `osc1.on`, `osc2.on`, `osc3.on` | OSC 1–3 | Oscillator on/off | `engine.<id>.*` | 4 |
| `osc1.range`, `osc2.range`, `osc3.range` | RANGE | Footage / octave | `engine.<id>.*` | 4 |
| `osc1.wave`, `osc2.wave`, `osc3.wave` | WAVE | Waveform | `engine.<id>.*` | 4 |
| `osc1.fine`, `osc2.fine`, `osc3.fine` | FINE | Fine tune | `engine.<id>.*` | 4 |
| `osc1.level`, `osc2.level`, `osc3.level` | LEVEL | Oscillator level | `engine.<id>.*` | 4 |
| `mix.osc1`, `mix.osc2`, `mix.osc3` | OSC 1–3 MIX | Mixer level | `engine.<id>.*` | 4 |
| `mix.noise` | NOISE | Noise level | `engine.<id>.*` | 4 |
| `unison.voices` | UNISON | Unison count (OFF/2/4/8) | `global.*` (voice system) | 3 |
| `unison.detune` | DETUNE | Unison detune | `global.*` (voice system) | 3 |

The reference shows both LEVEL knobs per oscillator and OSC MIX knobs in the mixer row. Whether
those are two gain stages or one is an engine-design question, decided when an engine with three
oscillators is built.

### LFO

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `lfo.wave` | WAVE | LFO shape | open question 3 | 3 |
| `lfo.rate` | RATE | LFO rate | open question 3 | 3 |
| `lfo.amount` | AMOUNT | LFO depth | open question 3 | 3 |
| `lfo.sync` | SYNC | Tempo sync | open question 3 | 3 |
| `lfo.retrig` | RETRIG | Key retrigger | open question 3 | 3 |
| `lfo.phase` | PHASE | Start phase | open question 3 | 3 |

### Filter (right column) and filter display (centre)

The display's knobs and model menu edit the same parameters as the FILTER section. They have
their own control keys because they are separate controls, but each pair will bind to the same ID.

| Control key | Caption | Same parameter as | Needs | Namespace | Phase |
|---|---|---|---|---|---|
| `filter.type` | TYPE | `display.filter.model` | Filter model: Ladder 24, Snarl 12, Morph 12, OTA 24 | `engine.<id>.*` | 4 |
| `filter.cutoff` | CUTOFF | `display.filter.cutoff` | Cutoff | `engine.<id>.*` | 4 |
| `filter.resonance` | RESONANCE | `display.filter.resonance` | Resonance | `engine.<id>.*` | 4 |
| `filter.drive` | DRIVE | `display.filter.drive` | Drive | `engine.<id>.*` | 4 |
| `filter.keytrack` | KEY TRK | `display.filter.keytrack` | Key tracking | `engine.<id>.*` | 4 |
| `display.filter.model` | FILTER MODEL | `filter.type` | | | |
| `display.filter.cutoff` | CUTOFF | `filter.cutoff` | | | |
| `display.filter.resonance` | RES | `filter.resonance` | | | |
| `display.filter.drive` | DRIVE | `filter.drive` | | | |
| `display.filter.keytrack` | KEY | `filter.keytrack` | | | |

The four filter models all exist in `source/core/dsp` and are measured (`docs/DSP_MEASUREMENTS.md`).
What is missing is an engine that offers them as a parameter. The curve the display draws for each
is tested against the same analogue prototypes the DSP tests use (`tests/gui/DisplayTests.cpp`).

### Envelopes

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `env1.attack`, `env1.decay`, `env1.sustain`, `env1.release` | ENV 1 (Amp) | ADSR | `engine.<id>.*` or open question 3 | 2 (DSP), 3–4 (parameters) |
| `env2.attack`, `env2.decay`, `env2.sustain`, `env2.release` | ENV 2 (Filter) | ADSR | as above | as above |

### Effects

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `fx.chorus.on` | CHORUS | Slot bypass | `fx.slot<N>.bypass` | 6 |
| `fx.chorus.type` | CHORUS TYPE | Chorus voicing | `fx.slot<N>.p<NN>` | 6 |
| `fx.chorus.rate`, `fx.chorus.depth`, `fx.chorus.mix` | RATE, DEPTH, MIX | Chorus parameters | `fx.slot<N>.p<NN>`, `fx.slot<N>.mix` | 6 |
| `fx.delay.on` | DELAY | Slot bypass | `fx.slot<N>.bypass` | 6 |
| `fx.delay.type` | DELAY TYPE | Delay voicing | `fx.slot<N>.p<NN>` | 6 |
| `fx.delay.sync` | SYNC | Tempo sync | `fx.slot<N>.p<NN>` | 6 |
| `fx.delay.time`, `fx.delay.feedback`, `fx.delay.mix`, `fx.delay.hpf`, `fx.delay.lpf` | TIME, FEEDBACK, MIX, HPF, LPF | Delay parameters | `fx.slot<N>.p<NN>`, `fx.slot<N>.mix` | 6 |
| `fx.reverb.on` | REVERB | Slot bypass | `fx.slot<N>.bypass` | 6 |
| `fx.reverb.type` | REVERB TYPE | Reverb voicing | `fx.slot<N>.p<NN>` | 6 |
| `fx.reverb.size`, `fx.reverb.decay`, `fx.reverb.damp`, `fx.reverb.mix` | SIZE, DECAY, DAMP, MIX | Reverb parameters | `fx.slot<N>.p<NN>`, `fx.slot<N>.mix` | 6 |

The effect screens (chorus sweep, delay taps, reverb decay) draw from these controls' values, so
they fade with them.

### View state (not parameters)

| Control key | Caption | What it is |
|---|---|---|
| `view.scope.mode` | DISPLAY | SCOPE / FFT / PHASE. A display setting, not sound: always enabled, never a parameter. |
| `view.scope.trigger` | TRIGGER | FREE / TRIG. Also a display setting. |

The scope's TIME and AMP selectors are display settings of the same kind. They are plain menus
rather than catalogue controls, so they are not listed by key.

## Not bound yet: action buttons

These start actions rather than set values. The systems they act on do not exist yet, so they are
disabled. Each needs a system, not a parameter.

| Key | What it does | Needs | Phase |
|---|---|---|---|
| `header.preset.previous` | Previous preset | Preset system | 7 |
| `header.preset.browser` | Preset name and browser. Shows "Default state", the plugin's actual state, not an invented preset name. | Preset browser | 7 |
| `header.preset.favourite` | Mark favourite | Preset metadata | 7 |
| `header.preset.save` | Save preset | Preset system | 7 |
| `header.preset.copy` | Copy preset | Preset system | 7 |
| `header.preset.delete` | Delete preset | Preset system | 7 |
| `header.compare.a`, `header.compare.b` | A/B compare | A/B state (brief §8.4) | 7 |
| `header.compare.swap` | Swap A and B | A/B state | 7 |
| `header.power` | Bypass | Open question 5 | — |
| `mod.graph.add`, `mod.graph.list`, `mod.graph.load`, `mod.graph.delete` | Node-graph toolbar | Mod matrix (RELIC-015) | 3, 5 |
| `mod.list.add`, `mod.list.remove`, `mod.list.clear`, `mod.list.random`, `mod.list.reset` | Matrix-list buttons | Mod matrix (RELIC-015) | 3, 5 |
| `fx.chain.chorus`, `fx.chain.delay`, `fx.chain.reverb` | Chain order (CH → DLY → REV), drag to reorder | FX rack ordering | 6 |

The node graph and the matrix list both show `gui::ModRouting`. In the plugin it is empty and
read-only until the 32-slot matrix exists, so both are drawn empty and disabled. The snapshot tool's
`--design` mode fills it with the reference's eight routes, for comparing against the image only.

## Deviations from the reference image

| Where | Reference | Editor | Why |
|---|---|---|---|
| Voice knob label | ANALOG | AGE | It is `global.age`, the brief's Age control. The project's name wins (handoff: "Project decisions win"). |
| Effects chain chip | DLV | DLY | The handoff's own text says "CH → DLY → REV"; DLV reads as a typo in the image. |
| MODEL | "Relic L-70 · 1970 Ladder Mono" | "No engine loaded" | No engine exists yet. Showing a model name would claim one does. |
| PRESET | A preset name | "Default state" | No preset system yet. |
| Voice mode menu | Poly / Mono / Legato | Poly / Mono / Legato / Unison | The menu lists the parameter's choices. |
| Knob scale labels | Some are garbled in the image (e.g. "0,3", "0 5" around RATE) | Min/max labels only | The legible labels are kept; the garbled ones are image artefacts. |
| Right-click on a knob | — | Does nothing yet | The brief's "Modulate with…" menu needs the matrix (RELIC-014). |

## Open questions

These conflict with the project docs or need a product decision. Per the handoff and the project
rules, the project docs won by default and nothing was decided silently.

1. **The design leaves out parts of the brief's editor shell.** Brief §8.2 and ARCHITECTURE.md §11
   require a header with undo/redo, a CPU meter and an output meter; a persistent 8-macro strip;
   and a tabbed bottom dock (Mod Matrix · Modulators · Effects · Macros · Keyboard/MPE). The
   reference has none of these: its canvas is filled by one synth's panels. The editor follows the
   reference, as asked, and these remain open in Phase 5 of the roadmap. Fitting them in means
   changing the reference layout (for example a dock replacing the centre column, or the macro strip
   taking the bottom effects row's height), or amending the brief. Which one is your call.
2. **One fixed layout versus per-engine views.** ARCHITECTURE.md §11 has each engine bring its own
   view (`gui/engine_views/<Id>`) built from the kit. The reference is one layout with three
   oscillators, one LFO, one filter and two envelopes, which fits a single engine. The handoff says
   the MODEL menu switches engines that share one parameter layout. ADR-002 instead gives each engine
   its own parameters (`engine.<id>.*`). The current panels are written so they can become one
   engine's view, and the shared shell stays, but the two documents disagree on whether engines share
   a layout.
3. **Where LFO and envelope parameters live.** ARCHITECTURE.md §4.1 has no namespace for
   modulation-source settings (LFO rate, envelope times). §5 names the sources (`lfo.v1`, `env.1`)
   but not their parameters. This gets decided in Phase 3, when those sources are built.
4. **LEGATO LED versus `global.voiceMode` = Legato.** The reference has both a Poly/Mono/Legato menu
   and a separate LEGATO LED. The project has only the mode. Either the LED is a view of the mode, or
   legato becomes a separate switch (and the menu loses its Legato entry). Decided with the voice
   system in Phase 3.
5. **The power button.** The reference has a bypass button. A plugin's bypass is normally the host's
   (VST3 and CLAP both have a bypass parameter). Whether Relic adds its own, and what it does beyond
   the host's, is undecided.
6. **Effects: three fixed panels versus an eight-slot rack.** The reference shows Chorus, Delay and
   Reverb in fixed panels. ADR-007 and brief §7 specify eight reorderable slots, any effect in any
   slot. The editor's effect panels can become the first three slots' views, but the brief's rack
   needs a slot UI the reference does not show.
