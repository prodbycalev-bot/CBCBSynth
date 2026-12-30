# Dream80 — DSP notes

Internal engineering notes. The original hardware is named here for clarity; nothing in this file
ships (CLAUDE.md, "Naming and IP").

## The original

The Yamaha CS-80 (1977) is an eight-voice polyphonic synthesizer. Each voice is two complete,
parallel synth channels ("layers", I and II), mixed at the output. Per layer:

- A VCO producing sawtooth and pulse (with PWM), plus a sine, with footage selection, and noise.
- A **high-pass and a low-pass filter in series**, each 12 dB/octave, each with its own cutoff
  ("brilliance" is the shared offset) and resonance.
- A filter envelope with **initial level and attack level** stages (the filter starts at one level,
  moves to another, then decays to sustain) and an amplifier envelope.
- Key-velocity and **polyphonic aftertouch** to brightness and level, per voice.

Shared: a ring modulator with its own envelope, a sub-oscillator (an LFO) for vibrato and
modulation, the **ribbon controller** for pitch, a global detune ("chorus-like" thickening between
the two layers), portamento and glissando, and the panel's "touch response" section.

## What Dream80 models today (ADR-025, first scope)

| Part | Dream80 | Source |
|---|---|---|
| Oscillators | Three per voice (not two layers): saw, pulse with shared pulse width (5 to 50 %), sine; 32' to 1'; fine tune ±100 cents; on/off and level each | `dsp::Oscillator` (PolyBLEP/BLAMP) |
| Noise | White, per voice, its own seeded stream | `relic::Rng` |
| High-pass | Series, before the low-pass, 12 dB, 20 Hz (bypassed) to 4 kHz; resonance 0 to 100 % is Q 0.7071 to 8 (ADR-031) | `dsp::StateVariableFilter` |
| Low-pass | One of four measured models: transistor ladder 24 dB, Sallen-Key 12 dB ("Snarl"), state-variable 12 dB ("Morph"), OTA cascade 24 dB | `dsp::LadderFilter`, `SallenKeyFilter`, `StateVariableFilter`, `OtaCascadeFilter` |
| Filter modulation | Envelope ±6 octaves, key tracking 0 to 100 % around middle C, LFO ±3 octaves, pressure 0 to 4 octaves | engine, at control rate |
| Envelopes | Amp and filter ADSR with analog RC curves; a stolen voice continues from its current level. The filter envelope has the original's initial level (where it rests and starts) and attack level (where the attack goes) | `dsp::Envelope` (ADR-021, ADR-031) |
| Velocity | To level, 0 to 100 % | engine |
| Pressure | Per-note (MPE or polyphonic aftertouch) or channel, whichever is higher: to cutoff (0 to 4 octaves), to level (a swell of up to +6 dB, smoothed over 5 ms) and to pitch (±2 semitones) | `MidiRouter` → allocator → engine |
| LFO | Sine, triangle, falling saw, square; 0.02 to 40 Hz; tempo sync to power-of-two note lengths; free-running (one for all voices) or retriggered per note at a set phase | engine |
| Vibrato | Mod wheel scales the LFO onto pitch, up to ±2 semitones | engine |
| Pitch bend | From the `MidiRouter`: channel bend, or per-note bend in MPE | allocator → engine |
| Glide | Exponential portamento, 0 to 10 s (98 % of the interval in the set time); legato and mono phrases glide. Glissando steps it in semitones, counted from the target note | `global.glide`, `engine.dream80.glissando` |
| Ribbon | A pitch-bend strip as a parameter: -100 to +100 % of a range of 0 to 12 semitones, smoothed like the other continuous controls, for every voice | `engine.dream80.ribbon`, `.ribbon.range` |
| Polyphony | 8 voices by default, 1 to 32; poly, mono, legato, unison (2/4/8 voices per note, detuned and spread across the stereo field) | `VoiceAllocator` |
| Component variance | Age scales per-voice tuning, filter cutoff and resonance tolerance, VCA gain, envelope timing, and per-oscillator drift; the unit seed picks the unit | `dsp::AgeModel`, `dsp::AnalogDrift` (ADR-023) |
| Oversampling | 2x, live (polyphase IIR); the engine runs at 96 kHz for a 48 kHz host | `dsp::Oversampler` (ADR-020) |

Control rate is every 8 samples at the engine's rate (12 kHz at 96 kHz): pitch, cutoff, LFO and
drift update there; oscillators, filters and envelopes run per sample. Every value is the same at
any block size (tested to the bit).

### Level and drive

- The four filter models are trimmed so that a chord at the default patch plays at the same level
  whichever model is selected (−21.0 dBFS, all four within 0.08 dB). Before trim they spanned 8 dB.
  Each model keeps its own resonance behaviour: the ladders lose passband as resonance rises, the
  Sallen-Key gains (its DC gain is K).
- Drive 0 to 100 % is a saturation drive of 0.5 to 16. The ladder and OTA saturate as tanh(dz)/d,
  which would make them quieter as drive rises; above 1 their output is scaled back up by d, so
  drive pushes into the saturation at a near-constant level, as an input-gain control would.

## What is approximated

- **One layer, three oscillators**, not two layers of one oscillator each. The two-layer detune
  thickening is approximated by detuning oscillator 2 (+7 cents by default) or by unison.
- **High-pass resonance range.** Q 0.7071 to 8 is a design choice (a strong peak that never
  self-oscillates); no circuit values for the original's range were to hand.
- **The filter envelope's release ends at zero**, not at the initial level; a voice at rest then
  returns to the initial level. The amplitude envelope has no initial or attack level (the
  original's amplitude envelope does not either).
- **The LFO is not the original's sub-oscillator**, which has its own speed, function and routing
  to pitch, filter and amplitude. Here it goes to cutoff, plus vibrato from the wheel.
- **Pressure to level is a swell above the played level** (+6 dB at full), never a cut. The
  original's touch-response level slider behaves this way in use; its exact law is not modelled.
- **The ribbon is a parameter, not a gesture surface.** It is automatable and a mod destination;
  the editor has no strip yet (RELIC-045), and it is not yet a mod-matrix source (RELIC-046).

## Not modelled yet (RELIC-029)

Second layer and layer mix; ring modulator with its envelope; per-layer brilliance (RELIC-029).
The ribbon as a mod-matrix source needs engine-named sources in core (RELIC-046). None of the
RELIC-029 items needs a change to the engine interface.

## Measured

- Pitch: A4 plays at 440.005 Hz (0.02 cents) through the engine at 96 kHz; 4' plus 50 cents within
  0.02 cents (`tests/engines/Dream80Tests.cpp`).
- Velocity: at 50 % velocity amount, velocity 0.5 gives 0.75 of full level, as specified.
- Block size: output at block sizes 1024, 37 and 1 is bit-identical, with Age and the LFO on.
- Every filter model at maximum resonance, drive, envelope and LFO, eight notes plus full noise:
  finite and bounded (peak below 4 before the master gain).
- Pressure at full: the share of energy above 2 kHz rises from 1e-9 to 1e-2 at a 300 Hz cutoff.
- CPU: docs/PERFORMANCE.md, "Whole engine". With the transistor ladder grouped four voices to a
  register, 8 voices at 2x take 0.8 to 1.0 µs per host sample on the local tier, 48 to 59 % of the
  brief's budget there. The OTA model is still 2.4 to 3.0 µs (RELIC-024).
- RELIC-029, first part (ADR-031), all in `tests/engines/Dream80Tests.cpp`:
  - High-pass resonance 0 to 100 % lifts the harmonic at a 1 kHz cutoff by 21.072 dB (predicted
    21.07) and one two octaves up by 0.566 dB (predicted 0.57).
  - Pressure to level: at full amount and full pressure the level is 2.000 times, at 50 % and half
    pressure 1.250 times, with no pressure unchanged. A sudden full press steps the output by no
    more than the sine's own largest step (0.00262 against 0.00262); without the smoothing it
    steps by 0.041.
  - Pressure to pitch, +1 and -2 semitones, and the ribbon at +50 % of 4 and -100 % of 12
    semitones: each within 1 cent.
  - Glissando: while gliding an octave, 92.5 % of cycles sit within 10 cents of a semitone; a
    continuous glide holds far fewer.
  - The filter envelope's initial level and attack level each change the brightness at their
    stage by more than 100 times between their extremes.
  - The default patch and all 25 factory presets render bit-identically to the build before these
    controls (a chord with polyphonic aftertouch, 400 blocks each, hashed).
- Filters run between notes. A silent voice's ladder keeps processing while others in its group
  of four play, so a reused voice starts from a decayed ring rather than one frozen when its last
  note ended, as an always-running analogue filter would.

## Modulation (ADR-026)

Dream80 feeds the matrix three sources of its own and applies its offsets per voice, every 8
samples at the engine's rate (`kControlInterval`):

- **Env 1** is the amp envelope's output, **Env 2** the filter envelope's, both 0..1.
- **LFO 1** is the voice's LFO, −1..1: the per-voice LFO when retrigger is on, otherwise the shared
  one, so in free-running mode every voice sees the same value.
- The shared sources (velocity, key track, per-note pressure, slide and bend, note random, unison
  position, macros, mod wheel, pitch bend, channel pressure) come from the voice and the matrix.

All 28 of its continuous controls are destinations: oscillator levels and fine tune, pulse width,
noise, high-pass, cutoff, resonance, drive, key track, filter envelope amount, pressure to cutoff,
all eight envelope times and levels, velocity to amp, LFO rate, amount, phase and wheel vibrato. A
test routes a constant into each in turn, up and down, and checks the note changes.

Some act at the note, not continuously, because the original's controls do: **LFO phase** is read
once, when a voice starts with retrigger on. **Envelope times** act continuously, but moving one
makes the voice recompute its envelope at every tick, which costs more than other destinations (see
PERFORMANCE.md, "With the mod matrix"). Switches and choices (oscillator on, range, wave, filter
type, LFO wave, sync, retrigger) are not destinations.

## Listening checklist

To be done by ear on real hardware. None of this can be checked by the test suite.

1. **Tuning and drift.** Age 0: two notes an octave apart beat not at all. Age 50 to 100: a held
   chord slowly moves, oscillators 1 and 2 drift against each other, and nothing ever sounds out
   of tune.
2. **Filter models.** Sweep cutoff on each model at resonance 0, 50 and 90 %. The ladder and OTA
   should thin out as resonance rises; the Sallen-Key should get louder and edgier; the
   state-variable should stay clean. At maximum resonance each should whistle at the cutoff.
3. **Switching models** at the default patch: the character changes, the loudness should not.
4. **Drive** from 0 to 100 % on the ladder: warmer, then gritty, at roughly constant loudness.
5. **Envelopes.** Fast attack and release should click no more than the original; a stolen voice
   (play 9 notes) should not click.
6. **Pressure** on an MPE controller or polyphonic-aftertouch keyboard: each note opens on its own.
7. **Glide and legato.** Legato mode: overlapping notes glide without retriggering; a new phrase
   retriggers. With glissando on, the glide steps chromatically and lands on the note.
7a. **High-pass resonance** at 300 Hz to 1 kHz, 50 to 100 %: a nasal, vocal peak that never
   whistles on its own.
7b. **Touch.** Pressure to level 50 %: pressing into a held chord swells it without clicks.
   Pressure to pitch +0.5: a gentle rise under the finger. Filter initial level 60 %, attack level
   100 %, a slow filter attack: notes start half-open and bloom (the original's brass).
8. **Unison 8 at detune 20 to 50 cents:** wide and smooth; no beating pattern that repeats.
9. **High notes.** C7 saw through an open filter: no audible aliasing whistle.
10. **Comparison.** Against recordings of the original: brass (slow filter attack, pressure to
    brightness), strings (two detuned oscillators, slow attack), and the classic swell.
