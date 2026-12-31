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
| Oscillators | Three per voice in layer 1: saw, pulse with shared pulse width (5 to 50 %), sine; 32' to 1'; fine tune ±100 cents; on/off and level each | `dsp::Oscillator` (PolyBLEP/BLAMP) |
| Layer 2 | One oscillator (saw, pulse, sine; its own range and fine tune) through its own 12 dB low-pass, whose cutoff is layer 1's (with envelope, key track, pressure and LFO) offset by its brilliance, ±4 octaves, with its own resonance; its own ADSR; drifts as the voice's fourth oscillator. Off by default (ADR-032) | `dsp::Oscillator`, `dsp::StateVariableFilter`, `dsp::Envelope` |
| Ring modulator | Per voice, after both layers: the voice times (1 − depth) + depth · sin, at a speed of 1 Hz to 2 kHz, swept by up to ±4 octaves by an attack-decay envelope that ignores the end of the note. Off by default | engine, `dsp::Envelope` (trapezoid mode) |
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

- **Layer 2 is simpler than layer 1.** It has one oscillator and no high-pass or noise of its own,
  and it shares layer 1's filter envelope, key tracking, pressure and LFO; it has its own low-pass
  (brilliance and resonance), level, tuning and amplitude envelope. The original's two layers are
  identical channels. The cost of a full second channel (three oscillators, a second ladder) would
  have roughly doubled the voice, and what distinguishes the layers in the original's patches is
  mostly their tuning, brightness and envelopes, which layer 2 has (ADR-032).
- **Layer 1's brilliance is the cutoff**; layer 2's is an offset from it. The original's global
  brilliance and per-layer cutoffs collapse into those two.
- **The ring modulator's envelope sweeps its speed.** Its law (attack, decay, sweep in semitones) is
  a design choice; the depth is a fixed mix.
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
  the editor shows it as a knob on the engine page, not a strip, and it is not yet a mod-matrix
  source (RELIC-046).

## Not modelled yet (RELIC-029)

RELIC-029 is closed by ADR-031 and ADR-032. Left: the ribbon as a mod-matrix source needs
engine-named sources in core (RELIC-046). Every parameter has an editor control, on the shared
panels or the engine page (the header's ENGINE button).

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
  brief's budget there. The OTA model is grouped the same way since RELIC-024 and now costs what the
  ladder does with the same oscillators (PERFORMANCE.md, "OTA cascade in four-voice lanes").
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
- RELIC-029, second part (ADR-032), in `tests/engines/Dream80Tests.cpp`:
  - Layer 2 at 4' and -30 cents plays within 1 cent of its pitch.
  - A sine through layer 2 plays at layer 1's level to 0.1 %, and switching layer 1's filter model
    leaves layer 2's level unchanged to 1e-6.
  - Layer 2's own envelope sustains after layer 1 has ended (RMS 0.080 against 0); brilliance -24
    semitones cuts the energy above 1.5 kHz about 50 times.
  - Ring modulation of A4 by 100 Hz at full depth: sidebands at 340 and 540 Hz equal to 0.0001 dB,
    the carrier 97 dB below them; at half depth the carrier is 6.021 dB above a sideband (predicted
    20 log10 2 = 6.021).
  - A +12 semitone sweep: the upper sideband near 609 Hz in the first 43 ms, back at 540.0 Hz after
    3 s.
  - A voice whose layer 2 is still releasing keeps sounding, and finishes even if layer 2 is
    switched off mid-note.
  - The default patch and all 25 factory presets render bit-identically to the build before.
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

All 48 of its continuous controls are destinations: oscillator levels and fine tune, pulse width,
noise, high-pass and its resonance, cutoff, resonance, drive, key track, filter envelope amount and
its initial and attack levels, pressure to cutoff, level and pitch, all eight envelope times and
levels, velocity to amp, LFO rate, amount, phase and wheel vibrato, the ribbon and its range, layer
2's fine tune, level, brilliance, resonance and four envelope controls, and the ring modulator's
depth, speed, sweep, attack and decay. A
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
7c. **Two layers.** Layer 2 on, a saw at 16' with brilliance -12 and a slow attack under a bright
   layer 1: the original's layered brass-over-strings. Layer 2 fine at +5 to +10 cents against
   layer 1: the slow two-layer beating.
7d. **Ring modulator.** Depth 30 to 60 % at 200 Hz to 1 kHz: bells and clangs; with a sweep of
   +24 and a 0.3 s decay, a falling metallic "zap" at each note.
8. **Unison 8 at detune 20 to 50 cents:** wide and smooth; no beating pattern that repeats.
9. **High notes.** C7 saw through an open filter: no audible aliasing whistle.
10. **Comparison.** Against recordings of the original: brass (slow filter attack, pressure to
    brightness), strings (two detuned oscillators, slow attack), and the classic swell.
