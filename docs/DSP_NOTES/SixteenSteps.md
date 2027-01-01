# Sixteen Steps — DSP notes

Internal engineering notes (not shipped). Inspired by the early-70s American studio modular: the
ARP 2500, its modules joined by a matrix of sliding switches, and its step sequencer. Code:
`source/engines/SixteenSteps/`. Decisions: ADR-033 (pins as engine state, engine switching),
ADR-035 (the step pattern as engine state).

## The original

A large cabinet modular with no patch cords in normal use: every module's outputs and inputs meet
on horizontal buses through rows of sliding matrix switches above and below it. Patching is setting
switches, so any output can reach any input without a cable, and a patch is a grid of switch
positions. The modules most patches used:

- **Oscillators** (the 1004 family): sawtooth, square (pulse with a width control), triangle and
  sine from one core, over a very wide range, with exponential FM inputs and hard sync.
- **Filter**: a four-pole transistor ladder low-pass (the 1006 filter/amp; the later 4012 of the
  portable model is the same ladder), which self-oscillates at full resonance.
- **Modulator/amplifier** (1005): a ring modulator and a voltage-controlled amplifier.
- **Envelopes** (1033): two ADSR generators, triggered by the keyboard or by pulses.
- **Noise and sample-and-hold** (1016, 1036): white and pink noise; a sample-and-hold with its
  own clock, sampling noise unless something is patched into it.
- **Sequencer** (1027): ten steps, three rows of voltages (A, B, C), its own clock with a rate
  control, and a pulse at each step to trigger envelopes. Steps can be skipped. The voltages run
  oscillators' pitches, filters, anything.
- **Keyboards**: one or two voices each.

## What Sixteen Steps models

| Part | Model | Where |
|---|---|---|
| Oscillators 1, 2 | A band-limited saw and pulse (`dsp::Oscillator`, PolyBLEP) from one frequency and starting phase; WIDTH 5–95 % | `updateVoiceControl` |
| Oscillator 3 | A band-limited triangle (PolyBLAMP) and a sine from one phase. Always runs, as LFO 1 for the mod matrix. Default −72 semitones, key tracking off: a 4.1 Hz modulator | |
| Sync | OSC 2 SYNC: oscillator 2 hard-syncs to oscillator 1, the reset placed between samples and band-limited (`Oscillator::sync`) | `renderVoiceToFilter` |
| Pitch | PITCH is semitones from middle C, −96 (about 1 Hz) to +48; key tracking adds the key, glide and bend. A full pin into a PITCH column is 4 octaves, exponential, read every sample | `kCvOctaves` |
| Drift | Age's tuning tolerance plus the shared `AnalogDrift`; no extra instability control | |
| Noise | As Matrix VC's: white through a one-pole at 800 Hz, COLOUR −100 % low-passed, +100 % brighter | |
| Ring modulator | A · B · level from its two inputs | |
| Filter | `dsp::LadderFilterLanes` (the transistor ladder, four voices per call, each lane bit for bit the scalar `LadderFilter`), cutoff, resonance, drive, key tracking. Output made up by √(1 + k), as Matrix VC does for its ladder: resonance still thins the sound, without a 14 dB drop at self-oscillation | `filterMakeup` |
| Amplifier | AMP IN × (AMP GAIN + AMP LEVEL) × velocity sensitivity, clamped 0–2. The default patch puts envelope 1 on AMP LEVEL with AMP GAIN at 0, so the amplifier is closed until the envelope opens it, as on the original | `renderVoiceFromFilter` |
| Envelopes | Two `dsp::Envelope` ADSRs with the analog RC curves; both open at the key and close at its release, or follow the sequencer's gate (below). Envelope 1 decides when a voice ends | `configureEnvelopes` |
| Sample-and-hold | Per voice. Clock: its own at HOLD RATE (0.1–50 Hz; the first sample on the note's first sample), or every sequencer step. Samples what is patched into HOLD IN, or the voice's own white noise when nothing is, as the original's was normalled to noise | |
| Rails | Every processor output and both outputs bend smoothly towards ±4 above ±2, as Matrix VC's, so a feedback patch stays bounded | `rail` |
| Sequencer | Below | `advanceSequencer` |

### The pin matrix

Sources (rows): oscillator 1 saw and pulse, oscillator 2 saw and pulse, oscillator 3 triangle and
sine, noise, ring modulator, filter, amplifier, envelope 1, envelope 2, sequencer rows A, B and C,
sample-and-hold. Destinations (columns): out left, out right, ring in A and B, filter in, amp in,
the three oscillators' pitches, oscillators 1 and 2's widths, cutoff, resonance, amp level, hold in.
15 columns: there is no 16th destination worth a column, so the grid is 16 × 15.

Each sample is computed in one order: the sequencer, then per voice the oscillators, noise,
envelopes, sequencer rows and sample-and-hold, then the ring modulator, the filter and the
amplifier, each from what is patched into it. A connection into an earlier module reads the
previous sample's value (10 µs at the engine's 96 kHz), which is what makes feedback patches
computable, as on Matrix VC.

Pin conventions, the same as Matrix VC's where they overlap: a full pin into a pitch or cutoff is
4 octaves; into a width, ±45 % of the period; into resonance, the full range; into amp level, full
gain.

### The sequencer

One for the instrument, not per voice: its rows are the same value in every voice that sample.

- **Pattern** (engine state, ADR-035): 16 steps of three rows, A, B and C, each −1..1, and a gate
  row (a step plays when its gate is above ½). The original had ten steps; sixteen is the modern
  convention and the engine's name. A pattern at its default (rows at 0, every gate open) saves
  nothing.
- **Clock**: SEQ RATE (0.1–50 steps a second) free, or with SEQ SYNC on, the host's tempo times
  the division (1/4 to 1/32, with triplets). It follows the tempo but not the song position: the
  plugin does not yet pass the host's position to engines (RELIC-050), so a synced sequence keeps
  time but does not lock its first step to a bar.
- **Length** 1–16 and **direction**: forward, backward, ping-pong (without repeating the end steps)
  and random (from the unit's seeded `Rng`, so renders repeat).
- **SEQ QUANTIZE** rounds row A to 1/48: through a full pin into a pitch, each unit is one
  semitone. Rows B and C are never quantized.
- **SEQ SLEW** glides each row towards its new value with an RC whose time constant is the slew
  fraction of a step divided by four: at 100 % it covers 98 % of the way in a step
  (`SixteenStepsTests` measures 0.632 at a quarter step and 0.982 at the end, against
  1 − e⁻¹ and 1 − e⁻⁴).
- **SEQ GATES ENVELOPES**: each playing step opens the envelopes of every held key and closes them
  after SEQ GATE LENGTH of the step; a resting step leaves them closed. Holding one key plays the
  sequence. A key pressed on a rest waits for the next playing step. A released key is left to its
  release. The voice lives while its key is held, whatever the envelopes do.
- **SEQ KEY RESET**: the first key down, with no other held, restarts the sequence from its first
  step (the last, backwards), so a phrase always starts in the same place.
- The sequencer runs whether or not anything sounds, so its timing never depends on the notes, and
  it advances by whole samples (no sub-sample step placement: at 96 kHz the step edge is within
  10 µs).

## What is approximated or left out

- **Ten steps became sixteen**, with a gate row instead of the original's skip switches.
- **Song position**: the sequencer follows tempo, not bar position (RELIC-050).
- **Sequencer rows are not mod-matrix sources** (only through pins): engine-named sources are
  RELIC-046.
- **Voices**: four by default (the original's keyboards played one or two voices each); more with
  Extended Voices. At eight voices it is over the CPU budget on the local tier, as Matrix VC is
  (RELIC-048).
- **No separate VCA module per input, no pink-noise output**: the noise colour control covers both.
- **The 1005's ring modulator/VCA module** is split into the ring modulator and the amplifier.

## Mod matrix (ADR-026)

Env 1 is envelope 1, Env 2 envelope 2, LFO 1 oscillator 3's triangle (at its level). The sequencer's
rate, gate length and slew are global destinations; everything else is per voice.

## Listening checklist

- [ ] Init: a plain saw through the ladder, envelope 1 on the amplifier. Does it sound like a big
      American modular, round and thick rather than thin?
- [ ] Resonance up to 100 %: the ladder sings a clean sine at the cutoff; with key tracking at
      100 % it plays in tune.
- [ ] Sequencer: SEQ A into oscillator 1's pitch at a full pin, a pattern of semitones, SEQ GATES
      ENVELOPES on, one key held. Does it play the phrase in time with the host at 1/16?
- [ ] Row B into cutoff with SEQ SLEW at 30–50 %: does the filter glide between steps without
      zipper noise?
- [ ] Rests: turn off a few gates; the rests must be silent and the next step must start cleanly.
- [ ] Ping-pong and random directions, lengths 3, 5, 7: do odd lengths against a 4/4 bar feel right?
- [ ] Sample-and-hold on the sequencer's clock into cutoff: random filter steps in time.
- [ ] Oscillator 2 synced to 1, oscillator 2's pitch swept by envelope 2: the classic sync sweep.
- [ ] Ring modulator with oscillator 3 at audio rate: bells and clangs.
- [ ] Two keys held with the sequencer gating: both transpose together and stay in step.
- [ ] Age at 60–100 %: drift and tolerance without going out of tune in an unmusical way.
- [ ] The factory bank (`resources/presets/factory/sixteensteps`, written from
      `tools/presets/SixteenStepsBank.h`): 25 patches, 12 with a step pattern. The Sequence
      patches, Ladder Kick and Noise Hat play their pattern while one key is held; the key
      transposes it. Levels are checked only to be audible and below full scale by the preset
      tests, not matched by ear: audition every one.
