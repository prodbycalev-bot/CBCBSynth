# Shared DSP library — measured numbers

Quality measurements for the blocks in `source/core/dsp`. CPU cost lives in `PERFORMANCE.md`;
this file is about what the DSP *does*, not what it costs.

Every number here is produced by a test in `tests/dsp`, reported through Catch2 `WARN` so it
appears in the test output rather than only in a passing assertion. To reproduce:

```bash
cmake --build --preset dev-debug --target relic_dsp_tests
./build/dev-debug/tests/dsp/relic_dsp_tests "[oscillator]" --success | grep -E "^  "
```

Machine: this container (Linux x86_64, 4 cores). These are signal measurements, not timings, so
they are machine-independent; the per-platform caveat in ADR-013 does not apply to them.

---

## The measurement instrument

Established in `SpectrumHarnessTests.cpp` before any real DSP was measured, against signals whose
answers are known in advance.

| Signal | Alias-to-signal | Meaning |
|---|---|---|
| Pure sine | −92.48 dB | The instrument's own floor, set by Blackman-Harris sidelobes |
| Additive band-limited saw | −93.67 dB | Known-good reference: nothing above its harmonic limit |
| Naive wrapped-ramp saw | −17.32 dB | Known-bad reference |

76 dB of discrimination between known-good and known-bad. A measurement claiming better than
about −92 dB is reporting the instrument, not the signal.

### Why aliasing is measured in bands

A two-sample PolyBLEP's spectral correction has nulls at multiples of the sample rate. Its
suppression is therefore *weakest* for partials just above Nyquist — which fold back to just
below Nyquist, the least audible part of the spectrum — and *strongest* for partials far above
it, which fold into the midrange where aliasing is actually objectionable.

Measured per folded harmonic for a 3137.3 Hz saw (`scratchpad` probe, reproduced by the per-band
figures below):

| Harmonic | True Hz | Folds to | Naive | PolyBLEP | Suppression |
|---|---|---|---|---|---|
| 8 | 25098 | 22902 Hz | −18.1 dB | −26.6 dB | 8.5 dB |
| 11 | 34510 | 13490 Hz | −20.8 dB | −39.3 dB | 18.5 dB |
| 13 | 40785 | 7215 Hz | −22.3 dB | −52.9 dB | 30.6 dB |
| 15 | 47060 | 940 Hz | −23.5 dB | −91.4 dB | **67.9 dB** |

A single full-band figure is always set by the one component the method helps least and the ear
notices least. Full-band numbers are reported below for honesty, but the thresholds in the tests
are set on the audible bands. Improving the near-Nyquist figure is what the deferred minBLEP path
(RELIC-010) is for; these numbers are the baseline it has to beat.

---

## Oscillator (`Oscillator.h`)

PolyBLEP on value discontinuities, PolyBLAMP on slope discontinuities. 48 kHz, 32768-point FFT.

### Sawtooth — alias-to-signal by band

| Fundamental | < 8 kHz | < 16 kHz | Full band | Naive < 8 kHz | Midrange gain |
|---|---|---|---|---|---|
| 1319.1 Hz | **−60.37 dB** | −44.10 dB | −33.89 dB | −29.35 dB | 31.0 dB |
| 3137.3 Hz | **−53.46 dB** | −39.11 dB | −26.45 dB | −22.85 dB | 30.6 dB |
| 5234.7 Hz | **−51.58 dB** | −37.93 dB | −22.68 dB | −18.05 dB | 33.5 dB |

Roughly 31 dB of midrange alias suppression, holding up to the top of the musical range.

### Pulse — alias-to-signal, 1319.1 Hz

| Width | < 8 kHz | Full band | Naive < 8 kHz | Midrange gain |
|---|---|---|---|---|
| 0.50 | −60.37 dB | −33.89 dB | −29.37 dB | 31.0 dB |
| 0.25 | −60.37 dB | −33.89 dB | −26.95 dB | 33.4 dB |
| 0.10 | −58.73 dB | −31.95 dB | −20.18 dB | 38.6 dB |

Suppression holds at narrow widths. It degrades once the two edges fall within one correction
window of each other, which is what `kMinPulseWidth` keeps them out of.

### Triangle — alias-to-signal, 3137.3 Hz

| Version | < 8 kHz |
|---|---|
| PolyBLAMP | **−75.74 dB** |
| Naive | −45.12 dB |
| PolyBLEP saw, same fundamental, for scale | −53.46 dB |

30.6 dB better than naive, and 22 dB cleaner than the saw — as expected, since a triangle's
harmonics already fall at 12 dB/octave and correcting a slope discontinuity is one order better
than correcting a step.

> The first version of `polyBlamp` dropped the integration constant, which inverted the residual's
> shape: zero over the corner and −1/3 at the window edges instead of the reverse. The waveform
> still looked like a triangle, and measured **2.6 dB worse than no correction at all** (−42.47 dB
> against naive's −45.12 dB). Only the measurement caught it. The derivation is now written out in
> full in the header.

### Other measured behaviour

| Property | Measured | Note |
|---|---|---|
| Sine shape | −98.17 dB | At the instrument floor; needs no correction |
| Harmonic amplitudes, saw | 0.24 dB worst deviation from 1/n to the 40th harmonic | Band-limiting does not colour the spectrum it preserves |
| Pitch accuracy | < 1 Hz at 55 / 220 / 1000 / 5000 Hz, all four shapes | Sub-bin interpolated; one bin is 1.46 Hz |
| DC offset, saw and triangle | < 1e−4 | Over a whole number of cycles |
| DC offset, 25 % pulse | −0.499991 | Ideal −0.5; the duty cycle's own offset, not an error |
| Duty cycle | within 2 % of the requested width at 0.25 / 0.5 / 0.75 | |
| Through-zero FM | −60.37 dB at −1319.1 Hz vs −60.37 dB forward | Running the phase backwards costs nothing |
| Phase accumulation drift | 0.00036 cycle/s at 1000 Hz | 0.0004 cent; float accumulation, documented in the wrap test |

### Not yet implemented

Hard sync, soft sync and the minBLEP path. Hard sync needs its own BLEP correction at the reset
discontinuity or the sync edge aliases on its own account; the `wrapped()` contract a syncing
oscillator reads is already in place and tested.

---

## Transistor ladder (`LadderFilter.h`)

Four one-pole TPT sections in series with global feedback, per-stage `tanh`, and the feedback loop
resolved within the sample: the exact linear ZDF solution seeds a bounded Newton solve on the
scalar loop variable. 48 kHz.

### Linear response

Measured at `kMinDrive`, where the saturation differs from a straight wire by about 3e-5 over the
signal range used.

| Property | Measured | Analogue prototype |
|---|---|---|
| Gain at cutoff (fc = 200 Hz, res 0) | **−12.0404 dB** | −12.04 dB |
| Gain at 4·fc | −49.2453 dB | −49.3 dB |
| Gain at 8·fc | −72.6399 dB | −72.5 dB |
| Slope across that octave | **23.39 dB/octave** | 23.2 dB, approaching 24 asymptotically |

The cutoff is the per-section cutoff, which is what a panel marking means on the original: each
section is 3 dB down there, so four in series are 12.04 dB down.

### Passband sag with resonance

Not compensated — the bass loss as resonance rises is a signature of the original. Probed two
octaves below cutoff.

| Resonance | k | Measured | 1/(1+k) predicts |
|---|---|---|---|
| 0.00 | 0.000 | −0.027 dB | 0 dB |
| 0.25 | 1.125 | −6.557 dB | −6.547 dB |
| 0.50 | 2.250 | −10.247 dB | −10.238 dB |

Within 0.01 dB of the analytic prediction. On DC the agreement is exact to float precision:
resonance 0.5 settles at 0.0307692 against a predicted 0.0307692.

### Resonance and self-oscillation

| Property | Measured |
|---|---|
| Peak at cutoff, resonance 0.85 | **+15.13 dB** (against −12.04 dB at resonance 0) |
| Ring-down below threshold, after 2 s | −200 dBFS — fully decayed |

Self-oscillation pitch tracking, resonance 1.0 (k = 4.5), drive 1.0, started with a single impulse
and then measured on the filter's own output with no input at all:

| Cutoff | Oscillates at | Error | Level |
|---|---|---|---|
| 110 Hz | 110.026 Hz | **+0.41 cents** | −21.60 dBFS |
| 440 Hz | 440.096 Hz | **+0.38 cents** | −21.60 dBFS |
| 1000 Hz | 1000.21 Hz | **+0.36 cents** | −21.60 dBFS |
| 3000 Hz | 3000.58 Hz | **+0.34 cents** | −21.60 dBFS |

Under half a cent across five octaves. This is the measurement that justifies resolving the loop
inside the sample: a one-sample-delayed feedback detunes the resonant peak by an amount that grows
with cutoff and changes with the sample rate, so it could not track like this.

### How many Newton iterations the feedback needs

Measured across four conditions — saw at resonance 0.85 and drive 8; saw self-oscillating at
maximum drive; pulse at resonance 0.95, drive 16, cutoff 4 kHz; sine at resonance 0.5, drive 1 —
against a four-iteration reference. Worst case over all four:

| Iterations | Worst error | Reading |
|---|---|---|
| 0 | −52.7 dB | Real error: the linear seed with one saturating pass |
| 1 | **−138.6 dB** | Converged — float round-off |
| 2 | −161.4 dB | Converged |
| 3 | −140.3 dB | Converged |

One, two and three are not monotonic, which is the proof that all three are converged and the
differences are ULP jitter in the final Newton step rather than solver error. **The default is
therefore 1**, which costs two cascade evaluations per sample instead of three — a third off the
hot path for no audible change. The first draft defaulted to 2 on a guess; the measurement is what
moved it, and the test re-measures it and fails if one iteration ever stops being converged.

### Saturation aliasing at 1x

The nonlinearity makes harmonics and at 1x nothing stops those above Nyquist folding back. Input a
1319.1 Hz sine, cutoff open at 8 kHz so the harmonics are not simply filtered away.

| Drive | Alias-to-signal |
|---|---|
| 1 | −91.20 dB |
| 8 | −64.92 dB |

Better than a bare saturator would manage, because the filter's own rolloff attenuates the upper
harmonics before they fold. These are the baseline numbers that oversampling and ADAA have to
improve on.

### Other measured behaviour

| Property | Measured |
|---|---|
| Peak under audio-rate cutoff (20 Hz–20 kHz at 3 kHz) and resonance (through self-oscillation at 1.7 kHz) modulation, full-scale saw in, drive 4 | 0.307 (−10.25 dBFS), all finite |
| Output after 10 s of silence, resonance 0 | exactly 1e-20 — `kAntiDenormalDc`, not a denormal |
| Output after 10 s of silence, resonance 0.95 | −0.083 — above threshold, so still oscillating |

> The anti-denormal DC was first added to the Newton solve's *starting guess*, which does nothing:
> the solver converges to the solution of the equation it is given, so at zero resonance
> `F(u) = u − x` and the very first step sets `u = x` exactly, discarding the offset. The filter
> then sat at 4.06e-44 — a denormal — after ten seconds of silence. The guard has to be part of the
> equation being solved, not the seed. Audio-thread rule 8 is specific about recursive filters for
> this reason, and only the test caught it.

### Not yet implemented

Tap mixing for the 12 dB, bandpass and highpass outputs the ladder's intermediate stages can
provide; it lands when an engine needs it. Oversampling is a separate block, next on the Phase 2
list.

---

## State-variable filter (`StateVariableFilter.h`)

Two trapezoidal integrators with the loop resolved within the sample, in the optimised linear
trapezoidal form. One evaluation yields lowpass, both bandpass conventions, highpass, notch, peak
and allpass together. Linear by design — see the note at the end. 48 kHz.

### The structural identity

`lowpass + highpass + bandpass` must reconstruct the input exactly. Checked sample by sample over
one second of a 93 Hz sawtooth at Q = 4:

| Property | Measured |
|---|---|
| Worst reconstruction error | **1.19e-07** — one float ULP |

This is the cheapest possible check that every coefficient in the update is right: get any of them
wrong and the three outputs stop recombining.

### Corner gain against the second-order prototype

At the corner the lowpass and highpass magnitudes both equal Q exactly.

| Q | Lowpass at fc | Highpass at fc | Q predicts |
|---|---|---|---|
| 0.500 | −6.02126 dB | −6.02127 dB | −6.0206 dB |
| 0.707 | **−3.01096 dB** | −3.01097 dB | −3.0103 dB |
| 2.000 | +6.01994 dB | +6.01994 dB | +6.0206 dB |
| 8.000 | +18.0611 dB | +18.0611 dB | +18.0618 dB |

Agreement to about a thousandth of a dB across more than four octaves of Q.

### The two bandpass conventions

| Q | `bandpass` (predicts 0 dB) | `bandpassQ` (predicts Q) |
|---|---|---|
| 0.5 | +0.00066 dB | −6.01994 dB (predicts −6.0206) |
| 1 | +0.00067 dB | +0.00067 dB (predicts 0) |
| 4 | +0.00065 dB | +12.0418 dB (predicts 12.0412) |
| 16 | +0.00060 dB | +24.083 dB (predicts 24.0824) |

> The first version of this class returned only the raw integrator output and called it
> `bandpass`, while its own test asserted unity peak gain. The two conventions agree **only at
> Q = 1**, so the mismatch was invisible until the test asked for a specific number at a specific
> Q and read +24.08 dB — exactly a gain of 16 — where it wanted 0 dB. Neither side was wrong on
> its own; conflating them was. Both are now named and both are asserted against their own
> prediction.

### Slopes and band edges

| Property | Measured | Prototype |
|---|---|---|
| Lowpass, 4·fc to 8·fc | 12.22 dB/octave | 12.0 dB |
| Highpass, fc/4 to fc/8 | 12.03 dB/octave | 12.0 dB |
| Highpass at 20 kHz | −1.8e-05 dB | 0 dB — the bilinear transform maps infinite frequency to Nyquist |
| Notch at centre (Q = 4) | **−108.54 dB** | a null |
| Notch one octave either side | −0.017 dB / −0.018 dB | 0 dB |
| Allpass, 100 Hz to 10 kHz | flat within 0.012 dB | 0 dB |

The lowpass reads slightly steeper than 12 dB across its octave because the bilinear warping
compresses the upper spectrum, which adds attenuation there. That is the discretisation behaving
as it should, not a coefficient error — the highpass, measured below the corner where warping is
negligible, comes in at 12.03.

### Series highpass into lowpass — the Dream80 arrangement

The original puts a highpass and a lowpass in series per layer, with the two corners moving
independently, rather than using a single bandpass. Corners at 300 Hz and 3 kHz, both Butterworth:

| Probe | Measured |
|---|---|
| 950 Hz (geometric centre) | **−0.084 dB** |
| 40 Hz | −35.04 dB |
| 20 kHz | −50.93 dB |

### Other measured behaviour

| Property | Measured |
|---|---|
| DC: lowpass gain | 1.0 to within 1e-4 |
| DC: highpass and bandpass | 0 to within 1e-5 |
| Peak under audio-rate cutoff (20 Hz–20 kHz at 2.7 kHz) and Q (at 1.3 kHz) modulation | LP 1.92, HP 2.98, all finite |
| State after 10 s of silence, Q 0.707 and Q 40 | exactly 0 |

Unlike the ladder, this filter cannot self-oscillate — Q is finite so the damping term is always
positive — so its state is simply flushed to keep denormals out, with no DC offset in the signal
path. The contrast between the two choices is deliberate and documented in both headers.

### Not yet implemented

Saturation. The ladder saturates inside its feedback loop because that is where the original's
character lives; this filter has no nonlinearity at all, and adding one would mean inventing a
curve before any engine's voicing has asked for it. Deferred as RELIC-011 with a
`TODO(phase-4)` in the header, to be decided against something audible when Dream80 needs its
filter pair to colour.
