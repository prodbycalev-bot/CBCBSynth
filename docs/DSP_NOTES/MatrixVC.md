# Matrix VC — DSP notes

Internal engineering notes (not shipped). Inspired by the late-60s British portable modular: the
EMS VCS3 and its suitcase sibling, the Synthi A. Code: `source/engines/MatrixVC/`. Decisions:
ADR-024 (diode ladder), ADR-033 (pins as engine state, engine switching).

## The original

A small modular with no fixed signal path. Three oscillators, a noise generator, a ring modulator,
a diode ladder low-pass that self-oscillates, a trapezoid envelope with its own amplifier, a
spring reverb, a joystick and input amplifiers. Everything meets on a 16 × 16 pin matrix: sources
on the rows, destinations on the columns, a pin connecting the two. Pins came in a few resistor
values, so a pin also set a level.

- **Oscillator 1**: sine with a shape control (bending it through a lopsided form) and a ramp.
- **Oscillators 2 and 3**: a pulse whose width is the shape control, and a triangle. Oscillator 3
  reaches well below audio, as a modulator.
- **Oscillators drift.** The VCS3 is known for oscillators that will not stay in tune: temperature
  and a simple exponential converter.
- **Filter**: a diode ladder, roughly 18–24 dB, which loses passband as resonance rises and sings
  a clean sine at full resonance.
- **Envelope**: attack, on (hold), decay, off. A key starts it; with the off time short it repeats.
  It has its own amplifier (the "envelope signal" path), and its trapezoid shape is also a control
  output with its own level.
- **Joystick**: two control voltages from one stick.
- **Ring modulator**: a true four-quadrant multiplier of two inputs.

## What Matrix VC models

| Part | Model | Where |
|---|---|---|
| Oscillator 1 | A band-limited ramp (`dsp::Oscillator`, PolyBLEP), and a sine computed from the ramp's phase with its two half cycles resized by SHAPE (±100 % gives one half 95 % of the period). Continuous at every shape, so it needs no band-limiting | `skewedSine` |
| Oscillators 2, 3 | Band-limited pulse (SHAPE sets the width, 5–95 %) and triangle (PolyBLAMP), two `dsp::Oscillator`s sharing frequency and starting phase | `setOscillatorShape` |
| Pitch | PITCH is semitones from middle C, −96 (about 1 Hz) to +48. Key tracking on: plus the key played, glide and bend. Off: PITCH alone, so oscillator 3 defaults to a 4.1 Hz modulator (−72 semitones from middle C) | `updateVoiceControl` |
| Drift | Age's tuning tolerance plus the shared `AnalogDrift`, times INSTABILITY (0–4×; default 2×) | |
| Noise | White, through a one-pole at 800 Hz: COLOUR −100 % is the low-passed noise (RMS restored), +100 % white minus it (brighter) | |
| Ring modulator | A · B · level, from whatever is patched into its two inputs | |
| Filter | `dsp::DiodeLadderFilter` (ADR-024), cutoff, resonance, drive and key tracking; output made up by √(1 + k) | `filterMakeup` |
| Envelope | `dsp::Envelope` in trapezoid mode: attack (linear), on, decay (RC), off. Three modes, below. Its amplifier's gain is the trapezoid times velocity sensitivity plus whatever is patched into ENV LEVEL, clamped 0–2 | `configureEnvelope` |
| Joystick | Two global parameters, ±100 %, sources on the matrix and mod-matrix destinations | |
| Pin matrix | 16 rows × 16 columns, each pin a level −1..1 (a negative pin inverts). Engine state, saved with the project and preset | `PinMatrix` |

Rows: osc 1 sine, osc 1 ramp, osc 2 pulse, osc 2 triangle, osc 3 pulse, osc 3 triangle, noise,
ring mod, filter, envelope (the amplifier's output), trapezoid, stick X, stick Y, keyboard,
velocity, gate. Columns: out left, out right, envelope in, ring in A, ring in B, filter in, osc
1/2/3 pitch, cutoff, resonance, osc 1/2/3 shape, envelope level, decay time.

A full pin of a full-scale source moves pitch or cutoff four octaves (`kCvOctaves`). The keyboard
row is scaled so that a full pin from it tracks the keyboard exactly, so an oscillator with key
tracking off can be played through the matrix, as on the original.

### Envelope modes

- **Single** (the original's): a key starts one trapezoid; its release is ignored. A voice lasts
  while its key is down or its trapezoid runs.
- **Repeat**: trapezoids repeat every attack + on + decay + off while the key is held; the cycle in
  progress at release finishes.
- **Gated**: attack, then open while the key is held, then the decay. Not on the original; it makes
  the engine playable as a keyboard instrument without patching the gate.

### Order of computation and feedback

Each sample: the CVs patched into the oscillators are read, the oscillators, noise, trapezoid,
stick, keyboard, velocity and gate are computed, then the ring modulator, then the filter, then the
amplifier, then the outputs, each from what is patched into it now. A patch into a module earlier
in that order (the filter into an oscillator's pitch, the ring into itself) reads the previous
sample's value. At 96 kHz that is a 10 µs delay, and it is what makes feedback patches computable.

### Rails

Each processor's output (ring, filter, amplifier) and each output channel passes through `rail`:
exactly linear up to ±2 (an oscillator at full level swings ±1), then bending smoothly towards ±4,
never past it. The original's amplifiers clip at their supply; these numbers are a design choice
that leaves every normal patch bit-exact and stops a feedback patch from growing without bound
(found by the random-patch test before the rails existed: peaks of 31 and 79).

## What is approximated or left out

- **Spring reverb** is not in the engine. Presets put the FX rack's spring reverb after it; the
  engine has no pin row for it. A consequence: it cannot be patched back into the filter.
- **Polyphony**: the original is monophonic (its later keyboard duophonic). Matrix VC has two
  voices by default, each with its own oscillators, filter and envelope, so two notes are two
  instruments; up to 32 with Extended Voices.
- **Pin values**: continuous levels −1..1, not the original's few resistor values.
- **The joystick** is two parameters, not an engine-supplied mod-matrix source (RELIC-046 adds
  engine-named sources). Through the pins it reaches everything; through the mod matrix it is a
  destination, so an LFO or macro can move the stick.
- **Mod-matrix sources**: Env 1 is the trapezoid, LFO 1 oscillator 3's triangle (at its level).
  Env 2 is not supplied by Matrix VC and reads 0.
- **Not modelled**: input amplifiers and external audio in, the output filters, the meter, the
  oscillators' exponential-converter temperature tracking beyond the shared drift, and the
  attack's slight RC curve (it is linear here).
- **Filter makeup** (√(1 + k)) is a choice, not a measurement of the original's output stage.

## Measured (MatrixVCTests; Linux container, debug build, 96 kHz)

| What | Result |
|---|---|
| Default patch, one note, 0.05–0.15 s | −26.1 dBFS RMS (a single Dream80 note is about the same) |
| Oscillator pitch, PITCH and key tracking | within 2 cents of the predicted note at 440, 659 and 523 Hz |
| Pin at 0.5 | −6.02 dB against a full pin (within 0.01 dB); a −1 pin inverts exactly |
| Ring modulator, sine × 0.5 | −6.02 dB against the sine |
| Ring modulator, sine × itself | −18.1 dB at 2f, −126.8 dB at f |
| Filter self-oscillation, cutoff 1000 Hz | 911.8 Hz (−160 cents, ADR-024's 1.6 semitones flat) |
| ... an octave up the keyboard at 100 % key tracking | 2.0004 × (0.4 cents) |
| Stick 25 % through a full pin to pitch | one octave, within 2 cents |
| 24 random patches, feedback included, extreme settings, 2 voices | finite, peak ≤ 2.0 |
| Output at block size 37 against 256 | bit-identical |

CPU and memory: `docs/PERFORMANCE.md`, "Matrix VC".

## Listening checklist

Only a person can judge these. Play each on a Mac in a DAW.

1. Default patch: a buzzy ramp through the filter, a short percussive trapezoid. Turn CUTOFF and
   RESONANCE: the passband thins as resonance rises, and at the top the filter sings a clean sine.
2. Patch noise into the filter at full resonance and play: the filter should be playable as a
   sine oscillator, in tune across two octaves with FILTER KEY TRACK at 100 %.
3. Oscillator 3 (4.1 Hz by default) into oscillator 1's pitch at a small pin: a slow vibrato. Into the cutoff:
   a slow sweep.
4. Ring modulator: oscillator 1's sine into A, oscillator 2's triangle into B, both oscillators
   tracking the keyboard a fifth apart: bell-like. With oscillator 2 off the keyboard: clangorous.
5. Envelope Repeat, short times: a pulsing, sequenced feel. Gated: playable pads.
6. Instability at 100 % and Age at 50 %: two notes should beat and wander against each other.
7. Feedback: the filter into oscillator 2's pitch and oscillator 2 into the filter. It should grind
   and squeal without blowing up or going silent.
8. The stick: patch X to the cutoff and Y to oscillator 1's pitch, then automate both.
9. Switch engines from Dream80 to Matrix VC while holding a note: the sound crossfades in about
   10 ms with no click, and the held note carries on as Matrix VC.
10. The factory bank (`resources/presets/factory/matrixvc`, written from
    `tools/presets/MatrixVCBank.h`): 25 patches, each listing its pin patch. Audition every one;
    the levels were matched by measurement (median chord RMS −29 dB, Dream80's −27 dB), not by ear.
    Stick Sweep needs the mod wheel; Repeating Pulse and Bubbles need the key held.
