# GUI parameter review

The GUI handoff asks: *"Every control attaches to the matching existing parameter, using the
project's parameter ID rules exactly. Don't invent new IDs or a new naming scheme. If a control in
the mockup has no parameter yet, list it for review rather than adding one silently."*

This is that list. The editor (`source/gui`, ADR-018) draws every control in the reference image.
A control binds to a parameter where the project registers one: the voice system's globals
(`source/core/params/GlobalParams.h`) and the Dream80 engine's parameters
(`source/engines/Dream80/Dream80Params.cpp`, docs/DSP_NOTES/Dream80.md), the only engine so far.
Every other control is drawn in place, disabled, faded to `tokens::alpha::kUnbound`, shows an em
dash instead of a value, and tells screen readers it is not available yet. It never writes
anything. `tests/gui/BindingTests.cpp` checks all of this against the plugin's own registry, and
`tests/gui/ReviewDocTests.cpp` fails if a control is missing from this document.

**No parameter IDs are proposed here for unbound controls.** IDs are permanent once released
(ARCHITECTURE.md §4.1), so each one is chosen when its system is built and registered, not ahead of
time by the GUI. The "Namespace" column gives only the §4.1 namespace the parameter will live in.
Once a parameter is registered, binding its control is a one-line change: set `paramId` on the
control's entry in `source/gui/panels/ControlCatalogue.h`.

## Bound today

The synth panels are the Dream80 engine's panel. The engine IDs are written out in the catalogue
rather than included from engine code, so the GUI stays independent of the engines (ADR-018).

| Control key | Caption | Parameter | Notes |
|---|---|---|---|
| `voice.mode` | VOICE | `global.voiceMode` | Choices come from the parameter: Poly, Mono, Legato, Unison. The reference shows Poly / Mono / Legato; the menu also offers Unison. |
| `voice.age` | AGE | `global.age` | The reference labels it ANALOG. It is the brief's Age control (§5), so it uses the project's name. |
| `voice.voices` | VOICES | `global.voices` | 1 to 32, default 8 (the engine's own count). Changing it releases held notes. |
| `voice.glide` | GLIDE | `global.glide` | 0 to 10 s. Portamento time; legato phrases and Mono mode glide, fresh Poly notes glide from the voice's last pitch. |
| `osc1.on` | OSC 1 | `engine.dream80.osc1.on` | |
| `osc2.on` | OSC 2 | `engine.dream80.osc2.on` | |
| `osc3.on` | OSC 3 | `engine.dream80.osc3.on` | |
| `osc1.range` | RANGE | `engine.dream80.osc1.range` | |
| `osc2.range` | RANGE | `engine.dream80.osc2.range` | |
| `osc3.range` | RANGE | `engine.dream80.osc3.range` | |
| `osc1.wave` | WAVE | `engine.dream80.osc1.wave` | |
| `osc2.wave` | WAVE | `engine.dream80.osc2.wave` | |
| `osc3.wave` | WAVE | `engine.dream80.osc3.wave` | |
| `osc1.fine` | FINE | `engine.dream80.osc1.fine` | |
| `osc2.fine` | FINE | `engine.dream80.osc2.fine` | |
| `osc3.fine` | FINE | `engine.dream80.osc3.fine` | |
| `osc1.level` | LEVEL | `engine.dream80.osc1.level` | |
| `osc2.level` | LEVEL | `engine.dream80.osc2.level` | |
| `osc3.level` | LEVEL | `engine.dream80.osc3.level` | |
| `mix.noise` | NOISE | `engine.dream80.noise.level` | White noise into the filter. |
| `unison.voices` | UNISON | `global.unison` | Off, 2, 4, 8 voices per note, spread across the stereo field. Changing it releases held notes. |
| `unison.detune` | DETUNE | `global.unisonDetune` | 0 to 100 cents between the outermost unison voices. |
| `lfo.wave` | WAVE | `engine.dream80.lfo.wave` | Sine, triangle, saw, square. The LFO moves the filter cutoff; the mod wheel adds vibrato from the same LFO. |
| `lfo.rate` | RATE | `engine.dream80.lfo.rate` | |
| `lfo.amount` | AMOUNT | `engine.dream80.lfo.amount` | Depth on the cutoff, up to three octaves. |
| `lfo.sync` | SYNC | `engine.dream80.lfo.sync` | Rounds the rate to the nearest power-of-two note length at the host tempo. |
| `lfo.retrig` | RETRIG | `engine.dream80.lfo.retrigger` | Each note restarts its own LFO at PHASE. Off: one free-running LFO for every voice. |
| `lfo.phase` | PHASE | `engine.dream80.lfo.phase` | |
| `filter.type` | TYPE | `engine.dream80.filter.type` | Ladder 24, Snarl 12, Morph 12, OTA 24: the four filters in source/core/dsp. |
| `filter.cutoff` | CUTOFF | `engine.dream80.filter.cutoff` | |
| `filter.resonance` | RESONANCE | `engine.dream80.filter.resonance` | |
| `filter.drive` | DRIVE | `engine.dream80.filter.drive` | |
| `filter.keytrack` | KEY TRK | `engine.dream80.filter.keyTrack` | |
| `display.filter.model` | FILTER MODEL | `engine.dream80.filter.type` | Same parameter as `filter.type`. |
| `display.filter.cutoff` | CUTOFF | `engine.dream80.filter.cutoff` | Same parameter as `filter.cutoff`. |
| `display.filter.resonance` | RES | `engine.dream80.filter.resonance` | Same parameter as `filter.resonance`. |
| `display.filter.drive` | DRIVE | `engine.dream80.filter.drive` | Same parameter as `filter.drive`. |
| `display.filter.keytrack` | KEY | `engine.dream80.filter.keyTrack` | Same parameter as `filter.keytrack`. |
| `env1.attack` | ATTACK | `engine.dream80.amp.attack` | ENV 1 is the amplifier envelope. |
| `env1.decay` | DECAY | `engine.dream80.amp.decay` | |
| `env1.sustain` | SUSTAIN | `engine.dream80.amp.sustain` | |
| `env1.release` | RELEASE | `engine.dream80.amp.release` | |
| `env2.attack` | ATTACK | `engine.dream80.fenv.attack` | ENV 2 is the filter envelope; its depth is `engine.dream80.filter.envAmount`, which has no control in the design. |
| `env2.decay` | DECAY | `engine.dream80.fenv.decay` | |
| `env2.sustain` | SUSTAIN | `engine.dream80.fenv.sustain` | |
| `env2.release` | RELEASE | `engine.dream80.fenv.release` | |
| `fx.chorus.on` | CHORUS | `fx.slot1.bypass` | The LED shows the slot on: the bypass parameter, upside down. Every slot starts bypassed, so a default patch sounds as the engine alone. |
| `fx.chorus.type` | CHORUS TYPE | `fx.slot1.p01` | The chorus's Mode: I, II, I + II, Ensemble, Dual. Choices, steps and text come from the effect's own parameter (ADR-027). |
| `fx.chorus.rate` | RATE | `fx.slot1.p02` | 0.05 to 10 Hz. |
| `fx.chorus.depth` | DEPTH | `fx.slot1.p03` | |
| `fx.chorus.mix` | MIX | `fx.slot1.mix` | The slot's dry/wet mix, ramped by the rack. |
| `fx.delay.on` | DELAY | `fx.slot2.bypass` | As `fx.chorus.on`. |
| `fx.delay.time` | TIME | `fx.slot2.p01` | The free time, 10 to 2000 ms; while SYNC is lit the knob moves to the slot's Sync (`fx.slot2.p02`) and sets the note value, 1/16 to 1/1 (turning it to Off unsyncs). |
| `fx.delay.sync` | SYNC | `fx.slot2.p02` | The delay's ten-step Sync. The LED is lit while it is on a note value; switching it on goes back to the last note it was on, a quarter note the first time. |
| `fx.delay.feedback` | FEEDBACK | `fx.slot2.p03` | 0 to 110 %; above 100 % the tape saturates and holds. |
| `fx.delay.mix` | MIX | `fx.slot2.mix` | |
| `fx.delay.hpf` | HPF | `fx.slot2.p04` | The repeats' low cut. |
| `fx.delay.lpf` | LPF | `fx.slot2.p05` | The repeats' high cut. |
| `fx.reverb.on` | REVERB | `fx.slot3.bypass` | As `fx.chorus.on`. |
| `fx.reverb.size` | SIZE | `fx.slot3.p02` | |
| `fx.reverb.decay` | DECAY | `fx.slot3.p03` | A percentage, not seconds: the reference's 0.5 s to 30 s scale assumed a time control. The tail runs from about 0.6 s to tens of seconds. |
| `fx.reverb.damp` | DAMP | `fx.slot3.p04` | The tank's high-frequency damping, 1 to 18 kHz. |
| `fx.reverb.mix` | MIX | `fx.slot3.mix` | |

### Engine page

The rest of Dream80's parameters, on the engine page (RELIC-045): the header's ENGINE button opens
it over the centre frame. The page is not in the reference image (see "Deviations").

| Control key | Caption | Parameter | Notes |
|---|---|---|---|
| `page.layer2.on` | ON | `engine.dream80.layer2.on` | Layer 2 on or off. Off by default; with it off the voice is exactly as it was (ADR-032). |
| `page.layer2.range` | RANGE | `engine.dream80.layer2.range` |  |
| `page.layer2.wave` | WAVE | `engine.dream80.layer2.wave` |  |
| `page.layer2.fine` | FINE | `engine.dream80.layer2.fine` |  |
| `page.layer2.level` | LEVEL | `engine.dream80.layer2.level` |  |
| `page.layer2.brilliance` | BRILL | `engine.dream80.layer2.brilliance` | Layer 2's cutoff relative to layer 1's, ±48 semitones. |
| `page.layer2.resonance` | RES | `engine.dream80.layer2.resonance` |  |
| `page.layer2.attack` | ATTACK | `engine.dream80.layer2.attack` |  |
| `page.layer2.decay` | DECAY | `engine.dream80.layer2.decay` |  |
| `page.layer2.sustain` | SUSTAIN | `engine.dream80.layer2.sustain` |  |
| `page.layer2.release` | RELEASE | `engine.dream80.layer2.release` |  |
| `page.ring.depth` | DEPTH | `engine.dream80.ring.depth` |  |
| `page.ring.speed` | SPEED | `engine.dream80.ring.speed` | 1 Hz to 2 kHz. |
| `page.ring.sweep` | SWEEP | `engine.dream80.ring.sweep` | How far the ring envelope moves the speed, ±48 semitones. |
| `page.ring.attack` | ATTACK | `engine.dream80.ring.attack` |  |
| `page.ring.decay` | DECAY | `engine.dream80.ring.decay` |  |
| `page.hpf.cutoff` | CUTOFF | `engine.dream80.hpf.cutoff` |  |
| `page.hpf.resonance` | RES | `engine.dream80.hpf.resonance` |  |
| `page.pulseWidth` | WIDTH | `engine.dream80.pulseWidth` |  |
| `page.fenv.amount` | AMOUNT | `engine.dream80.filter.envAmount` | How far the filter envelope moves the cutoff. It was missing from the shared FILTER panel. |
| `page.fenv.initial` | INITIAL | `engine.dream80.fenv.initial` | The filter envelope's starting level (ADR-031). |
| `page.fenv.attackLevel` | PEAK | `engine.dream80.fenv.attackLevel` | The level its attack reaches (ADR-031). |
| `page.velocity` | TO AMP | `engine.dream80.amp.velocity` | Velocity to amplitude. |
| `page.pressure.cutoff` | CUTOFF | `engine.dream80.filter.pressure` | Pressure (MPE or polyphonic aftertouch) to cutoff. |
| `page.pressure.level` | LEVEL | `engine.dream80.pressure.level` |  |
| `page.pressure.pitch` | PITCH | `engine.dream80.pressure.pitch` |  |
| `page.wheel.vibrato` | VIBRATO | `engine.dream80.lfo.wheelVibrato` | How much the mod wheel brings in LFO vibrato. |
| `page.ribbon` | POSITION | `engine.dream80.ribbon` | The ribbon's position, ±100 %. |
| `page.ribbon.range` | RANGE | `engine.dream80.ribbon.range` |  |
| `page.glissando` | GLISS | `engine.dream80.glissando` | Glide in semitone steps. |

The three effect panels show FX slots 1 to 3, which start as the BBD chorus, the tape delay and the
plate (ADR-027). Each knob is the slot's Nth parameter, shown as the Nth parameter of whatever
effect the slot holds: the delays and the reverbs share an order for the panel's knobs (SIZE is the
spring's Length; DAMP the spring's Tone; LPF the BBD delay's Tone).

### Matrix VC view

Matrix VC's own panels (ADR-034, `source/gui/engine_views/MatrixVC`). Choosing it in MODEL, or
loading one of its presets, swaps them in for the built-in oscillator, LFO, filter, envelope and
filter display panels; the voice panel, mod list, scope, mod graph and effects stay. None of this is
in the reference image, which shows one engine (see "Deviations"). The pin matrix is on its engine
page, listed under "Working action buttons".

| Control key | Caption | Parameter | Notes |
|---|---|---|---|
| `mvc.osc1.pitch` | PITCH | `engine.matrixvc.osc1.pitch` | Semitones from the played note, -96 to +48. With KEY off, from middle C. |
| `mvc.osc1.shape` | SHAPE | `engine.matrixvc.osc1.shape` | The sine's symmetry, the original's shape control. |
| `mvc.osc1.sine` | SINE | `engine.matrixvc.osc1.sineLevel` | Level of the sine output into the patch (pin row Osc 1 sine). |
| `mvc.osc1.ramp` | RAMP | `engine.matrixvc.osc1.rampLevel` | Level of the ramp output (pin row Osc 1 ramp). |
| `mvc.osc1.key` | KEY | `engine.matrixvc.osc1.keyTrack` | Follows the keyboard, or holds its pitch (a drone, a sub-audio LFO). |
| `mvc.osc2.pitch` | PITCH | `engine.matrixvc.osc2.pitch` |  |
| `mvc.osc2.shape` | SHAPE | `engine.matrixvc.osc2.shape` | Pulse width and triangle symmetry. |
| `mvc.osc2.pulse` | PULSE | `engine.matrixvc.osc2.pulseLevel` |  |
| `mvc.osc2.triangle` | TRI | `engine.matrixvc.osc2.triangleLevel` |  |
| `mvc.osc2.key` | KEY | `engine.matrixvc.osc2.keyTrack` |  |
| `mvc.osc3.pitch` | PITCH | `engine.matrixvc.osc3.pitch` | Starts low: oscillator 3 is the patch's LFO unless pitched up. |
| `mvc.osc3.shape` | SHAPE | `engine.matrixvc.osc3.shape` |  |
| `mvc.osc3.pulse` | PULSE | `engine.matrixvc.osc3.pulseLevel` |  |
| `mvc.osc3.triangle` | TRI | `engine.matrixvc.osc3.triangleLevel` |  |
| `mvc.osc3.key` | KEY | `engine.matrixvc.osc3.keyTrack` | Off by default, so it runs as an LFO. |
| `mvc.instability` | DRIFT | `engine.matrixvc.osc.instability` | How much the oscillators wander, on top of AGE (ADR-023). |
| `mvc.noise.level` | NOISE | `engine.matrixvc.noise.level` |  |
| `mvc.noise.colour` | COLOUR | `engine.matrixvc.noise.colour` | Dark to bright noise; centre is white. |
| `mvc.ring.level` | RING | `engine.matrixvc.ring.level` | The ring modulator's output level (pin row Ring mod). |
| `mvc.unison.voices` | UNISON | `global.unison` | The global unison setting, also on the built-in oscillator panel; Matrix VC's view replaces that panel, so it has its own control. |
| `mvc.unison.detune` | DETUNE | `global.unisonDetune` | The global unison detune, as above. |
| `mvc.filter.cutoff` | CUTOFF | `engine.matrixvc.filter.cutoff` | The diode filter's self-oscillation pitch (ADR-024). |
| `mvc.filter.resonance` | RES | `engine.matrixvc.filter.resonance` | Self-oscillates near the top of its range. |
| `mvc.filter.drive` | DRIVE | `engine.matrixvc.filter.drive` |  |
| `mvc.filter.level` | LEVEL | `engine.matrixvc.filter.level` |  |
| `mvc.filter.key` | KEY | `engine.matrixvc.filter.keyTrack` | How far the cutoff follows the keyboard. |
| `mvc.env.attack` | ATTACK | `engine.matrixvc.env.attack` |  |
| `mvc.env.on` | ON | `engine.matrixvc.env.on` | Time held at the top of the trapezoid. |
| `mvc.env.decay` | DECAY | `engine.matrixvc.env.decay` |  |
| `mvc.env.off` | OFF | `engine.matrixvc.env.off` | Time between repeats in Repeat mode. |
| `mvc.env.signal` | SIGNAL | `engine.matrixvc.env.signalLevel` | How much the envelope opens the signal it shapes (pin column Env in). |
| `mvc.env.trapezoid` | TRAP | `engine.matrixvc.env.trapezoidLevel` | Level of the trapezoid as a patch source (pin row Trapezoid). |
| `mvc.env.velocity` | VELOCITY | `engine.matrixvc.env.velocity` | How much velocity scales the envelope. |
| `mvc.env.mode` | MODE | `engine.matrixvc.env.mode` | Single, Repeat or Gated (the trapezoid holds while the key does). |
| `mvc.stick.x` | X | `engine.matrixvc.stick.x` | The joystick's X axis (pin row Stick X). Dragging the JOYSTICK pad moves X and Y together. |
| `mvc.stick.y` | Y | `engine.matrixvc.stick.y` | The joystick's Y axis (pin row Stick Y). |
| `mvc.env.mode` | MODE | `engine.matrixvc.env.mode` | Single, Repeat or Gated (the trapezoid holds while the key does). |
| `mvc.stick.x` | X | `engine.matrixvc.stick.x` | The joystick's X axis (pin row Stick X). Dragging the JOYSTICK pad moves X and Y together. |
| `mvc.stick.y` | Y | `engine.matrixvc.stick.y` | The joystick's Y axis (pin row Stick Y). |

### Sixteen Steps view

Sixteen Steps' own panels (ADR-034, `source/gui/engine_views/SixteenSteps`), in the same regions as
Matrix VC's: the oscillators and sources on the left, the filter, envelopes and amplifier on the
right, and in the filter display's place a sequencer display with an overview of the pattern (row A
and the gates) and the four knobs played most. Its engine page has two tabs, PINS and STEPS, listed
under "Working action buttons"; the sequencer's switches and menus are on STEPS. Not in the
reference image (see "Deviations").

| Control key | Caption | Parameter | Notes |
|---|---|---|---|
| `ss.osc1.pitch` | PITCH | `engine.sixteensteps.osc1.pitch` | Semitones from the played note, -96 to +48. With KEY off, from middle C. |
| `ss.osc1.saw` | SAW | `engine.sixteensteps.osc1.sawLevel` |  |
| `ss.osc1.pulse` | PULSE | `engine.sixteensteps.osc1.pulseLevel` |  |
| `ss.osc1.width` | WIDTH | `engine.sixteensteps.osc1.width` | The pulse's width, 5 to 95 %. |
| `ss.osc1.key` | KEY | `engine.sixteensteps.osc1.keyTrack` | Follows the keyboard, or holds its pitch. |
| `ss.osc2.pitch` | PITCH | `engine.sixteensteps.osc2.pitch` |  |
| `ss.osc2.saw` | SAW | `engine.sixteensteps.osc2.sawLevel` |  |
| `ss.osc2.pulse` | PULSE | `engine.sixteensteps.osc2.pulseLevel` |  |
| `ss.osc2.width` | WIDTH | `engine.sixteensteps.osc2.width` |  |
| `ss.osc2.key` | KEY | `engine.sixteensteps.osc2.keyTrack` |  |
| `ss.osc2.sync` | SYNC | `engine.sixteensteps.osc2.sync` | Hard-syncs oscillator 2 to oscillator 1. |
| `ss.osc3.pitch` | PITCH | `engine.sixteensteps.osc3.pitch` | Default -72 with KEY off: a 4 Hz LFO (the mod matrix's LFO 1). |
| `ss.osc3.triangle` | TRI | `engine.sixteensteps.osc3.triangleLevel` |  |
| `ss.osc3.sine` | SINE | `engine.sixteensteps.osc3.sineLevel` |  |
| `ss.osc3.key` | KEY | `engine.sixteensteps.osc3.keyTrack` |  |
| `ss.noise.level` | NOISE | `engine.sixteensteps.noise.level` |  |
| `ss.noise.colour` | COLOUR | `engine.sixteensteps.noise.colour` |  |
| `ss.ring.level` | RING | `engine.sixteensteps.ring.level` |  |
| `ss.hold.rate` | RATE | `engine.sixteensteps.hold.rate` | The sample-and-hold's own clock, 0.1 to 50 Hz. |
| `ss.hold.clock` | STEP | `engine.sixteensteps.hold.clock` | Lit: the sample-and-hold samples on each sequencer step instead. |
| `ss.filter.cutoff` | CUTOFF | `engine.sixteensteps.filter.cutoff` |  |
| `ss.filter.resonance` | RES | `engine.sixteensteps.filter.resonance` |  |
| `ss.filter.drive` | DRIVE | `engine.sixteensteps.filter.drive` |  |
| `ss.filter.level` | LEVEL | `engine.sixteensteps.filter.level` |  |
| `ss.filter.key` | KEY | `engine.sixteensteps.filter.keyTrack` | How far the cutoff follows the keyboard. |
| `ss.env1.attack` | ATTACK | `engine.sixteensteps.env1.attack` |  |
| `ss.env1.decay` | DECAY | `engine.sixteensteps.env1.decay` |  |
| `ss.env1.sustain` | SUSTAIN | `engine.sixteensteps.env1.sustain` |  |
| `ss.env1.release` | RELEASE | `engine.sixteensteps.env1.release` |  |
| `ss.env2.attack` | ATTACK | `engine.sixteensteps.env2.attack` |  |
| `ss.env2.decay` | DECAY | `engine.sixteensteps.env2.decay` |  |
| `ss.env2.sustain` | SUSTAIN | `engine.sixteensteps.env2.sustain` |  |
| `ss.env2.release` | RELEASE | `engine.sixteensteps.env2.release` |  |
| `ss.amp.gain` | GAIN | `engine.sixteensteps.amp.gain` | The amplifier's standing gain, added to what is patched into AMP LEVEL. |
| `ss.amp.velocity` | VEL | `engine.sixteensteps.amp.velocity` | How much velocity scales the amplifier. |
| `ss.seq.rate` | RATE | `engine.sixteensteps.seq.rate` | Steps a second, when TEMPO is off. On the sequencer display. |
| `ss.seq.length` | LENGTH | `engine.sixteensteps.seq.length` | 1 to 16 steps. Steps past it are drawn faint in the pattern. |
| `ss.seq.gateLength` | GATE | `engine.sixteensteps.seq.gateLength` | How much of each step its gate stays open. |
| `ss.seq.slew` | SLEW | `engine.sixteensteps.seq.slew` | Glide between steps, as a fraction of a step. |
| `ss.seq.run` | RUN | `engine.sixteensteps.seq.run` | Runs the sequencer. On the engine page's STEPS tab, with the rest below. |
| `ss.seq.sync` | TEMPO | `engine.sixteensteps.seq.sync` | Follows the host's tempo at DIVISION instead of RATE. |
| `ss.seq.division` | DIVISION | `engine.sixteensteps.seq.division` |  |
| `ss.seq.direction` | DIRECTION | `engine.sixteensteps.seq.direction` |  |
| `ss.seq.quantize` | QUANT | `engine.sixteensteps.seq.quantize` | Rounds row A to semitones (1/48). |
| `ss.seq.gatesEnvelopes` | GATING | `engine.sixteensteps.seq.gatesEnvelopes` | The sequencer's gates open and close the held keys' envelopes. |
| `ss.seq.keyReset` | RESET | `engine.sixteensteps.seq.keyReset` | The first key down restarts the pattern. |

### Effect type menus

Which effect a slot holds is state, not a host parameter (ADR-007), so these are menus over the
plugin's slots (`EffectSlotAccess`) and undo with Cmd/Ctrl+Z like a matrix edit.

| Menu key | Caption | Chooses | Offers |
|---|---|---|---|
| `fx.delay.type` | DELAY TYPE | slot 2's effect | the Delay units: BBD Delay, Tape Delay |
| `fx.reverb.type` | REVERB TYPE | slot 3's effect | the Reverb units: Hall, Plate, Spring Reverb |

A slot that a preset filled with an effect of another category shows it in the menu too.
The effect screens (chorus sweep, delay taps, reverb decay) draw from the panels' controls and
name the effect the slot holds. Each effect has parameters the panels do not show (the chorus's Tone, Noise and
Width; the delay's Wow, Flutter, Saturation, Head Bump and Spread; the plate's Pre-Delay, Bandwidth,
Modulation, Width and Low Cut). They are the slots' other `fx.slot<N>.p<NN>` parameters, automatable
and modulatable; the bottom dock's FX rack view will show them (RELIC-039).

Dream80 also has parameters with no control in the design: pulse width, the series high-pass, filter
envelope amount, pressure to cutoff, velocity to level and mod-wheel vibrato depth. They appear in
the host's generic parameter list and are automatable; giving them controls is a layout change
(open question 7).

## Not bound yet: controls

Phase is when the project's roadmap builds the system that owns the parameter.

### Voice and mixer

| Control key | Caption | Needs | Namespace | Phase |
|---|---|---|---|---|
| `voice.legato` | LEGATO | `global.voiceMode` already has a Legato mode; whether this LED shows that mode or is a separate switch is open question 4 below. | `global.*` | 5 |
| `mix.osc1`, `mix.osc2`, `mix.osc3` | OSC 1–3 MIX | A second gain per oscillator. Dream80 has one per oscillator, bound to LEVEL; open question 8. | `engine.<id>.*` | 5 |


### View state (not parameters)

| Control key | Caption | What it is |
|---|---|---|
| `view.scope.mode` | DISPLAY | SCOPE / FFT / PHASE. A display setting, not sound: always enabled, never a parameter. |
| `view.scope.trigger` | TRIGGER | FREE / TRIG. Also a display setting. |

The scope's TIME and AMP selectors are display settings of the same kind. They are plain menus
rather than catalogue controls, so they are not listed by key.

### Engine parameters with no control

None: every Dream80 parameter has a control, on its panel or on the engine page, and every Matrix
VC and Sixteen Steps parameter has one in its view. Three tests (`BindingTests.cpp`, "Every Dream80
parameter has a control in the editor", and in `EngineViewGuiTests.cpp` "Every Matrix VC parameter
has a control in its view" and "Every Sixteen Steps parameter has exactly one control in its view")
fail when one is added without.

## Not bound yet: action buttons

These start actions rather than set values. The systems they act on do not exist yet, so they are
disabled. Each needs a system, not a parameter.

| Key | What it does | Needs | Phase |
|---|---|---|---|
| `header.compare.a`, `header.compare.b` | A/B compare | A/B state (brief §8.4) | 7 |
| `header.compare.swap` | Swap A and B | A/B state | 7 |
| `header.power` | Bypass | Open question 5 | — |
| `mod.graph.list`, `mod.graph.load` | Node-graph toolbar: list view, load a routing | A view toggle; presets (RELIC-015) | 5, 7 |
| `fx.chain.chorus`, `fx.chain.delay`, `fx.chain.reverb` | Chain order (CH → DLY → REV), drag to reorder | FX rack ordering | 6 |

## Working action buttons

### Presets

These act on the preset library (ADR-028) through `gui::PresetAccess`. They are disabled in an
editor built without one (the tests' and the snapshot tool's).

| Key | What it does |
|---|---|
| `header.preset.previous` | Loads the previous preset in browser order, wrapping; from Init, the last |
| `header.preset.next` | Loads the next preset, wrapping; from Init, the first |
| `header.preset.browser` | The current preset's name ("Init" when the sound is none). Opens and closes the browser |
| `header.preset.favourite` | Stars or unstars the current preset; lit when it is a favourite. Disabled when the sound is not a preset in the library |
| `header.preset.save` | Saves the sound as a user preset, asking for a name and category, and asking before replacing one |
| `header.preset.copy` | As save, suggesting "<name> copy" |
| `header.preset.delete` | Deletes the current user preset after a confirmation. Disabled for factory presets |

The browser drops down over the centre of the editor: a search field (every word must match the
name, author, description or a tag), ALL / FACTORY / USER / FAV, a tag menu, INIT and CLOSE, then the
list and the selected preset's description and tags. Selecting a row loads it, so the arrow keys
audition; Enter or a double-click keeps it, and Escape or CLOSE puts back the sound from when the
browser opened.

### Engine page

| Key | What it does |
|---|---|
| `header.model` | MODEL: the menu of engines, the selected one ticked. Choosing one switches the plugin to it (a 10 ms crossfade; held notes carry over, ADR-033) and swaps in its panels; an engine whose view has a page (Matrix VC's pins) opens on it. Not a host parameter: the engine is saved state. Disabled, naming the engine, when there is only one or none |
| `header.engine.page` | ENGINE: opens and closes the selected engine's page, lit while it is open: Dream80's engine page, or Matrix VC's pin matrix. Disabled without an engine |
| `page.close` | CLOSE on Dream80's engine page: hides it |
| `mvc.pins.close` | CLOSE on Matrix VC's pin matrix page: hides it |
| `ss.page.pins` | PINS on Sixteen Steps' engine page: shows the pin matrix (16 sources, 15 destinations). Lit while shown; the page opens on it |
| `ss.page.steps` | STEPS: shows the step pattern and the sequencer's switches and menus |
| `ss.page.close` | CLOSE on Sixteen Steps' engine page: hides it |

Matrix VC's pin matrix (`components/PinMatrixGrid.h`) is the patch panel: 16 sources down the side,
16 destinations along the top, as the engine names them. Click an empty cell for a full pin, click a
pin to remove it, drag up or down to set its level from -100 % to +100 % (shift for fine), the
wheel to nudge it, right-click for levels (100 % down to 1 %), invert and remove. The keyboard does
the same: arrows, Space, Page Up / Page Down or + / -, I, Delete. A negative pin is a ring, a
positive one a disc, and both grow with their level. Every edit is one step on the editor's undo
history and marks the project changed. Pins are engine state, saved with the project and presets,
not host parameters (ADR-033).

Sixteen Steps' step pattern (`components/StepPatternEditor.h`, ADR-035) has three lanes of bars
(rows A, B and C, -100 % to +100 %) and a gate lane, 16 steps. Press and drag to draw, across steps
as well as up and down; row A snaps to semitones (shift draws between them) and shows two octaves
either way, with a guide every octave; double-click resets a bar. Click a gate to rest its step,
drag to rest or open several. The wheel, Page Up / Page Down or + / -, Space and Delete do the same
from the keyboard, and the arrows move. Each stroke is one undo step and marks the project changed.
Steps past LENGTH are drawn faint. The pattern is engine state, saved with the project and presets.

### Mod matrix

These act on the mod matrix's routing (ADR-026), which is state rather than a parameter, through
`gui::ModMatrixModel`. Every edit they make is one step on the editor's undo history (Cmd/Ctrl+Z).

| Key | What it does |
|---|---|
| `mod.graph.add` | A new slot in the list, source LFO 1, no destination yet |
| `mod.graph.delete` | Clears every slot, routes, amounts and bypasses |
| `mod.list.add` | As `mod.graph.add`, and selects the new row |
| `mod.list.remove` | Clears the selected slot, or the last one when none is selected |
| `mod.list.clear` | As `mod.graph.delete` |
| `mod.list.random` | A random amount for every routed slot |
| `mod.list.reset` | Keeps every route and amount; returns each slot's via, curve, polarity, lag and range to their defaults |

The list shows the slots in use, four rows at a time (the wheel scrolls through all 32), each a
source picker, an amount bar bound to `mod.slotNN.amount` and a destination picker. Right-clicking a
row gives its via, curve, steps, polarity, lag, bypass (`mod.slotNN.bypass`) and clear. The node
graph draws the same routing; it does not edit yet (RELIC-015). Right-clicking any knob whose
parameter is a modulation destination opens "Modulate with", and a dotted ring around the knob
shows how far the routes into it reach. The snapshot tool's `--design` mode routes six slots shaped
like the reference's, for comparing against the image only.

## Deviations from the reference image

| Where | Reference | Editor | Why |
|---|---|---|---|
| Voice knob label | ANALOG | AGE | It is `global.age`, the brief's Age control. The project's name wins (handoff: "Project decisions win"). |
| Effects chain chip | DLV | DLY | The handoff's own text says "CH → DLY → REV"; DLV reads as a typo in the image. |
| MODEL | "Relic L-70 · 1970 Ladder Mono" | The selected engine, "Dream80", "Matrix VC" or "Sixteen Steps", as a menu | The reference's name is not an engine the project has; with several engines MODEL chooses between them (ADR-034). |
| PRESET | A preset name and a previous arrow | The current preset's name, with previous and next arrows | The brief asks for prev/next (§8.2); the next arrow takes the field's right end. |
| Preset browser | — | A panel over the centre of the editor | The reference does not show what the preset field opens. |
| MODEL field | Runs to the divider | Ends 54 px sooner, for an ENGINE button | The engine page needs a way in, and MODEL is where the engine is named. |
| Engine page | — | A page over the centre frame, opened by ENGINE | The reference has no place for 30 of Dream80's parameters (RELIC-045). |
| Matrix VC | — | Its own panels in the oscillator, LFO, filter, envelope and filter display places, and a pin matrix page | The reference shows one engine's layout. Matrix VC has no LFO or ADSR envelopes and is patched by pins, so it brings its own view in the same plates and knob sizes (ADR-034). |
| Sixteen Steps | — | Its own panels in the same places as Matrix VC's, a sequencer display in the filter display's place, and an engine page with PINS and STEPS tabs | A patched modular with a step sequencer: the pin matrix as Matrix VC's, plus a step pattern editor and the sequencer's controls (ADR-034, ADR-035). |
| Voice mode menu | Poly / Mono / Legato | Poly / Mono / Legato / Unison | The menu lists the parameter's choices. |
| Knob scale labels | The design's numbers (e.g. RANGE 64' to 2', FINE -12 to +12); some garbled ("0,3", "0 5" around RATE) | A bound knob's minimum and maximum, from its parameter (RANGE 32' to 1', FINE -100 to +100); an unbound knob keeps the design's legible labels | A scale has to describe the parameter it controls. Tested in `BindingTests.cpp` |
| Right-click on a knob | — | "Modulate with" menu, and a dotted modulation ring | Brief §6.3. Dragging a source onto a knob, and the ring showing the live modulated value, are still to come (RELIC-014, RELIC-034). |
| Node graph | Fixed sources (LFO 2...), operators and destinations with eight cables | The sources and destinations in use; operators lit when a slot uses them; S&H never lit | It draws the routing that exists. There is no second LFO yet, and no sample-and-hold shaping (RELIC-031). |
| Matrix list rows | Four fixed rows | Four rows of the slots in use, scrolling through 32 | The matrix has 32 slots (brief §6.2). |
| Matrix amount bar | Filled from the left | Filled from the centre | Amounts are bipolar, -100 to +100 %. |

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
3. **Where LFO and envelope parameters live.** Partly settled by Dream80 (ADR-025): the voice's
   own LFO and its two envelopes are engine parameters (`engine.dream80.lfo.*`, `.amp.*`, `.fenv.*`),
   because they are part of that engine's voice and every engine's differs. The brief's shared
   modulation sources (per-voice LFOs and envelopes feeding the 32-slot matrix) are still Phase 3,
   and still need a namespace that ARCHITECTURE.md §4.1 does not give.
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
7. **Dream80 parameters with no control.** Pulse width, the series high-pass, filter-envelope
   amount, pressure, velocity and vibrato depth have no place in the reference layout. They work
   and are automatable from the host; where they go on the panel is a layout decision.
8. **OSC MIX versus LEVEL.** The reference has both a LEVEL knob on each oscillator and an OSC MIX
   knob per oscillator in the mixer row. Dream80 has one gain per oscillator, bound to LEVEL, so the
   MIX knobs stay unbound rather than duplicating it. Either they are removed from the layout, or
   they become something else (for example per-oscillator pan or filter send).
