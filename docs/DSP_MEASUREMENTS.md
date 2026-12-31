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

### Sync (`tests/dsp/OscillatorSyncTests.cpp`)

The master reports where between two samples its phase wrapped (`samplesSinceWrap`); the slave acts
at that moment, not on the nearest sample. Hard sync resets the slave's phase and corrects the jump
in value (PolyBLEP) and slope (PolyBLAMP), split across the samples either side of the event and net
of the correction the shape already applies for its own wrap. Reversing soft sync flips the slave's
direction; the value is continuous, so only the slope is corrected.

Alias-to-signal below 8 kHz, against the same sync done naively (reset or reversal on the sample
after the master wraps, nothing band-limited). Masters at 1319.1 Hz (slave ratios 1.53 and 2.71)
and 523.3 Hz (ratio 3.9):

| | Corrected | Better than naive by |
|---|---|---|
| Hard sync, saw | −34.5 to −57.9 dB | 25 to 37 dB |
| Hard sync, pulse | −36.7 to −58.5 dB | 33 to 40 dB |
| Hard sync, triangle | −49.9 to −58.4 dB | 37 to 57 dB |
| Hard sync, sine | −48.2 to −80.3 dB | 46 to 56 dB |
| Reverse sync, saw | −23.8 to −34.4 dB | 31 to 38 dB |
| Reverse sync, triangle | −41.7 to −49.4 dB | 55 to 60 dB |
| Reverse sync, sine | −42.8 to −79.4 dB | 56 to 78 dB |

A reversing slave repeats every two master cycles, so it is measured against half the master's
frequency. Reversing a pulse changes neither its value nor its slope at the event, so there is
nothing for the sync to correct and it is not listed.

| Measurement | Result |
|---|---|
| Synced period, 480 Hz master, slave at 2.37x | repeats every 100 samples to 1e-3 |
| Hard sync at the slave's own frequency | within 1.5e-6 of the unsynced oscillator, every shape |
| Reverse sync, largest step (triangle / sine at 2 kHz) | the shape's own steepest slope, 0.1667 / 0.2611 |
| `samplesSinceWrap` against the phase it came from | within 3e-8 samples forwards, 4.5e-7 backwards |

Four deliberate breaks were each caught: no correction before the event, the correction after it
ignoring the shape's own, the reversal's slope sign inverted, and the wrap position measured from
the wrong end.

Limits, by design and documented in `Oscillator.h`: hard sync is corrected only while the slave
runs forwards (driven negative by through-zero FM it still resets, uncorrected), and when the
slave's own wrap and the sync event fall within one sample, both are corrected only approximately.

### Not yet implemented

The minBLEP path (RELIC-010).

---

## The tanh inside the nonlinear filters

The ladder, the OTA cascade and the Sallen-Key's clipper evaluate tanh in their inner loops through
`fastTanh` (`DspMath.h`), an odd rational fitted by `tools/dsp/fit_tanh.py`, not `std::tanh`. It was
swapped in for speed (`docs/PERFORMANCE.md`, RELIC-023). Measured against `std::tanh` in double:

| Property | Measured |
|---|---|
| Worst absolute error, all inputs | 1.30e-6 (−118 dB); the fit alone is 1.03e-6, float rounding adds the rest |
| Worst relative error below 0.1 | 2.2e-7 |
| Symmetry and bound | Exactly odd; always below 1 in magnitude |
| Monotonicity | The fit is monotonic; in float, rounding steps back by up to 4.8e-7 here and there |
| Its slope against the 1 − t² the Newton solves use | Within 1.8e-4 |

Every figure in the three filter sections below was re-measured after the swap. The largest change
anywhere is in the Sallen-Key's convergence, from −119.39 to −118.47 dB at two iterations, still
converged; the self-oscillation pitch moved by at most 0.0002 cents and the levels and alias
figures by at most 0.003 dB. The Newton iteration counts did not change. The ADAA saturators still
use `std::tanh`, because their antiderivatives are of tanh itself.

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
| 1 | **−139.2 dB** | Converged — float round-off |
| 2 | −200 dB (the test's floor: identical to the reference) | Converged |
| 3 | −139.8 dB | Converged |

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
harmonics before they fold. These are the baseline numbers oversampling has to improve on. ADAA in
the memoryless form of `Saturator.h` does not apply here: the saturation sits inside the feedback
loop the Newton solve resolves.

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

### Four voices at once (`LadderFilterLanes.h`)

The same filter over SIMD lanes, one voice per lane. Every lane is bit-identical to `LadderFilter`
here (24 one-second comparisons, 0 to 2 iterations, fixed and modulated, one lane self-oscillating
at maximum drive), so every measurement in this section holds for it unchanged. Its own tests show
that one lane's input and settings cannot change another lane by a single bit, that `resetLane`
clears only its lane, and that no lane decays into denormals. Cost: `docs/PERFORMANCE.md`.

### Not yet implemented

Tap mixing for the 12 dB, bandpass and highpass outputs the ladder's intermediate stages can
provide; it lands when an engine needs it. Run oversampled, the drive-8 figure above falls from
−64.92 dB to −91.21 dB at 2x (see "Oversampling" below).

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

---

## OTA cascade (`source/core/dsp/OtaCascadeFilter.h`)

Measured on the container described at the top of this file: Linux x86_64, 4 cores, GCC 13.3.0,
`dev-debug`. Reproduce with:

```bash
cmake --build --preset dev-debug --target relic_dsp_tests
./build/dev-debug/tests/dsp/relic_dsp_tests "[ota]" --success
```

### Why a second four-pole lowpass exists at all

`LadderFilter` and this filter share four TPT one-poles and a global feedback path, so the burden
is on this file to show they are not the same filter with two names. Three measured differences,
each predicted from the topology before it was measured:

| | `LadderFilter` | `OtaCascadeFilter` |
|---|---|---|
| Nonlinearity in the resonance path | none; the rung saturation is the only one | its own limiter, independent of stage drive |
| What sets self-oscillation amplitude | stage saturation | the feedback limiter (measured below) |
| Output taps | one (four poles) | two (two or four poles), behaving qualitatively differently |

### Frequency response, both taps

Asserted against the **prewarped** prototype, not against 24 dB/octave. A TPT one-pole carries a
zero at Nyquist, so a cascade falls faster than its analogue prototype as the measurement nears
Nyquist; the prediction is the analogue magnitude evaluated at `tan(pi*f/fs) / tan(pi*fc/fs)`.

Cutoff 1 kHz, resonance 0, stage and feedback drive at `kMinDrive` so the saturators are linear to
within about 1e-5:

| Frequency | Two-pole measured | Two-pole predicted | Four-pole measured | Four-pole predicted |
|---|---|---|---|---|
| 250 Hz | −0.52521 dB | −0.525211 dB | −1.05042 dB | −1.05042 dB |
| 500 Hz | −1.93448 dB | −1.93448 dB | −3.86896 dB | −3.86896 dB |
| **1000 Hz (cutoff)** | **−6.0206 dB** | **−6.0206 dB** | **−12.0412 dB** | **−12.0412 dB** |
| 2000 Hz | −14.0393 dB | −14.0393 dB | −28.0786 dB | −28.0786 dB |
| 4000 Hz | −24.9657 dB | −24.9657 dB | −49.9314 dB | −49.9314 dB |

Every point agrees with the prototype to the printed precision, and the test asserts 0.05 dB.

Prototype slope across 4× to 8× cutoff: **12.9419 dB/octave** (two-pole) and **25.8839 dB/octave**
(four-pole) — not 12 and 24, because of the Nyquist zeros above.

This replaced a first attempt that asserted the four-pole slope lay in 22…25 dB/octave. It measured
25.8727 and failed. The filter was correct and the threshold was wrong: the prewarped prediction is
25.8839, so the measurement was accurate to 0.011 dB. A band that loose would equally have passed a
genuinely broken 24.9, which is why the assertion is now a closed form. `LadderFilter`'s equivalent
test was checked for the same fault and does not have it — it measures at a 200 Hz cutoff,
deliberately far from Nyquist, and says so.

### The two-pole tap: derived Q, corner shift, and no self-oscillation

From `1 + k*H^2 = 0` with `H` a one-pole, the closed-loop poles are `s = wc*(-1 +/- j*sqrt(k))`:

- `w0 = wc * sqrt(1 + k)` — resonance drags the corner *upward*
- `Q = sqrt(1 + k) / 2` — Q grows only as the square root of k
- real part is `-wc` for every k, so **the two-pole tap cannot self-oscillate at any resonance**

Gain exactly at the shifted corner is therefore `Q/(1+k) = 1/(2*sqrt(1+k))`. The corner is probed
where the prewarp puts it, `fs/pi * atan(sqrt(1+k) * tan(pi*fc/fs))`, not at `fc*sqrt(1+k)` in plain
Hz. Cutoff 500 Hz:

| Resonance | Analogue corner | Digital corner | Measured | Predicted |
|---|---|---|---|---|
| k = 0 | 500 Hz | 500 Hz | −6.0206 dB | −6.0206 dB |
| k = 3 | 1000 Hz | 998.931 Hz | −12.0395 dB | −12.0412 dB |
| k = 15 (max) | 2000 Hz | 1989.4 Hz | −18.0621 dB | −18.0618 dB |

Asserted to 0.01 dB.

Ring-down at maximum resonance after 2 s of silence, with both saturators active: **−424.082 dBFS**.
The four-pole tap under the same treatment oscillates forever. That contrast is the topology, not a
parameter range.

### The four-pole tap: self-oscillation and pitch tracking

k = 4.5, above the derived threshold of 4:

| Cutoff | Measured | Error |
|---|---|---|
| 110 Hz | 110.018 Hz | +0.276 cents |
| 440 Hz | 440.064 Hz | +0.251 cents |
| 1000 Hz | 1000.13 Hz | +0.230 cents |
| 3000 Hz | 3000.4 Hz | +0.230 cents |

### The feedback limiter sets the oscillation amplitude

The claim that distinguishes this filter. Stage drive held at 1 throughout; only the feedback
limiter changes:

| Feedback drive | Oscillation level |
|---|---|
| 0.5 | −22.1261 dBFS |
| 1 | −23.4227 dBFS |
| 2 | −26.5413 dBFS |
| 4 | −31.4048 dBFS |
| 8 | −37.0837 dBFS |

Monotonic, and asserted as such. A separate test confirms the two drives are not aliased onto each
other: changing either alone moves the output, and they do not move it identically.

### DC behaviour

Resonance feedback is negative, so it costs passband level; at DC every stage is transparent, which
makes `1/(1+k)` exact rather than approximate.

| Tap | k | Measured | Predicted |
|---|---|---|---|
| Two-pole | 0 | 0.999933 | 1 |
| Two-pole | 7.5 | 0.11765 | 0.117647 |
| Two-pole | 15 | 0.0625017 | 0.0625 |
| Four-pole | 0 | 0.999866 | 1 |
| Four-pole | 1.8 | 0.357144 | 0.357143 |
| Four-pole | 3.6 | 0.217394 | 0.217391 |

The four-pole sweep stops at k = 3.6 on purpose. Above k = 4 it self-oscillates, so there is no
settled DC gain to measure; feeding it DC at k = 4.5 returns −9.16, which is the oscillation. The
first version of this test swept to k = 4.5 and failed for exactly that reason.

### Solver convergence

Worst sample deviation against four iterations, across four conditions (gentle, resonant,
self-oscillating and hot, and a hard feedback limit):

| Iterations | Worst deviation |
|---|---|
| 0 | −68.7303 dB |
| 1 | **−140.973 dB** |
| 2 | −600 dB (bit-identical) |
| 3 | −600 dB (bit-identical) |

One iteration is converged well below audibility and zero is 76 dB worse, which is what shows the
solve is doing work rather than the linear seed being sufficient alone. Default is therefore 1, the
same conclusion `LadderFilter` reached independently, re-measured here because the feedback limiter
adds a term to the Newton derivative.

This table was initially reported as a flat 0 dB for every iteration count. The accumulator was a
`std::max` over negative dB values initialised to `0.0`, so it swallowed the entire sweep. The
per-condition figures printed correctly throughout, which is the only reason it was caught.

### Stability, aliasing, denormals

- Cutoff swept 40 Hz to 16 kHz exponentially at 1.2 kHz, resonance 0.95, both drives at 4: peak
  **0.187804** (two-pole), **0.140558** (four-pole) against a 0.8 input. No NaN, no inf.
- Aliasing at 1× with no correction, 1319 Hz input at 0.8, cutoff 6 kHz, measured below 8 kHz:
  **−104.699 dB** at drive 1, **−99.3271 dB** at drive 8. Not directly comparable with
  `LadderFilter`'s −91.20/−64.92, which were measured at a different cutoff and input level; both
  are baselines for their own filter, and both are what oversampling and ADAA must improve on.
- Output after 10 s of silence following a loud burst: **4.25532e-21**, a normal float well above
  the denormal floor of ~1.18e-38. The four-pole tap is regenerative, so the state is held up by an
  injected DC rather than flushed, as in `LadderFilter`.
- Largest sample step across repeated tap switches: **0.159226**, bounded and finite. Switching tap
  changes which stage is read, so a step is inherent and no state handling removes it; a click-free
  slope change needs a crossfade one level up (RELIC-012).

### Two measurement faults found after the OTA commit

Both were caught while measuring `SallenKeyFilter`, and both made the OTA's figures look worse than
the filter. Neither changed the filter.

- **Peak sampling.** The response helper read gain from the largest output sample. At 4 kHz on a
  48 kHz rate a sine has 12 samples per cycle, so the largest one can sit up to pi/12 radians from
  the crest and under-read by as much as `1 - cos(pi/12)` = 0.30 dB, by an amount the filter's own
  phase shift decides. The OTA's 4 kHz figures were up to 0.033 dB low and passed a 0.1 dB tolerance.
  Gain is now an RMS ratio, which does not depend on sampling phase. `LadderFilter`'s helper has
  always used RMS, which is why it never showed this.
- **An unwarped probe frequency.** The two-pole corner was probed at `fc*sqrt(1+k)` in plain Hz,
  but the digital filter reaches the analogue corner through the prewarp. At k = 15 that read
  0.049 dB off, inside a 0.05 dB tolerance. That is how close a systematic error came to passing as
  noise.

Both tolerances have since been tightened, to 0.05 dB and 0.01 dB.

---

## Sallen-Key (`source/core/dsp/SallenKeyFilter.h`)

Same machine and build as above. Reproduce with:

```bash
cmake --build --preset dev-debug --target relic_dsp_tests
./build/dev-debug/tests/dsp/relic_dsp_tests "[sallenkey]" --success
```

### The prototype, and why it is a third filter rather than another two-pole

Equal-R, equal-C Sallen-Key lowpass with a non-inverting buffer of gain K:

    H(s) = K / (1 + (3 - K)*s/w0 + (s/w0)^2),   Q = 1/(3 - K),   |H(0)| = K,   |H(j*w0)| = K/(3 - K)

| | `LadderFilter` | `OtaCascadeFilter` | `SallenKeyFilter` |
|---|---|---|---|
| How resonance arises | phase rotation | phase rotation | damping cancellation |
| Self-oscillation threshold | k = 4 | k = 4 (four-pole tap only) | K = 3 |
| Passband as resonance rises | sags, `1/(1+k)` | sags, `1/(1+k)` | **rises**, gain = K |
| What bounds the oscillation | stage saturation | feedback limiter | clipper in the bootstrap path |

### Frequency response

Clipper at `kMinClipDrive`, input 0.01, gain by RMS ratio, prediction evaluated at the prewarped
ratio `r = tan(pi*f/fs) / tan(pi*fc/fs)`. Cutoff 1 kHz. All twenty points agree with the prototype
to the printed precision:

| Frequency | K = 1 | K = 1.5 | K = 2 | K = 2.5 |
|---|---|---|---|---|
| 250 Hz | −0.525211 dB | +3.43809 dB | +6.28216 dB | +8.44153 dB |
| 500 Hz | −1.93448 dB | +3.01185 dB | +6.92093 dB | +9.99535 dB |
| 1000 Hz | −6.0206 dB | 0.0000 dB | +6.0206 dB | +13.9794 dB |
| 2000 Hz | −14.0393 dB | −9.09949 dB | −5.19937 dB | −2.1346 dB |
| 4000 Hz | −24.9657 dB | −21.0189 dB | −18.1889 dB | −16.0391 dB |

Asserted to 0.05 dB. The first version of this test measured gain by peak sample and failed at one
point, K = 2 at 4 kHz, by 0.284 dB. I first suspected the clipper, but a tenfold smaller input left
the error unchanged to four decimals, which ruled that out. It was the peak-sampling bias described
under the OTA above.

### Q = 1/(3 - K), measured at the corner

| K | Q | Measured | Predicted |
|---|---|---|---|
| 1 | 0.5 | −6.0206 dB | −6.0206 dB |
| 2 | 1 | +6.0206 dB | +6.0206 dB |
| 2.5 | 2 | +13.9794 dB | +13.9794 dB |
| 2.8 | 5 | +22.9225 dB | +22.9226 dB |

### The passband rises with resonance

DC gain 1, 1.5, 2, 2.5 at K = 1, 1.5, 2, 2.5, exact to the printed precision. The sweep stops below
K = 3 on purpose. At K = 3 the filter is undamped, so a DC input returns 3.52: that is the
oscillation riding on the DC, not a gain.

### The K = 3 threshold

Kicked, then 2 s of silence, clip drive 1:

| K | Level after 2 s |
|---|---|
| 2.95 | −390.604 dBFS |
| 3.05 | −2.04901 dBFS |

### Self-oscillation pitch

Just past the threshold (K = 3.005, clip drive 1), the oscillation tracks the cutoff by FFT peak:

| Cutoff | Measured | Error |
|---|---|---|
| 55 Hz | 54.998 Hz | −0.065 cents |
| 110 Hz | 110.002 Hz | +0.032 cents |
| 440 Hz | 440.003 Hz | +0.013 cents |
| 1000 Hz | 999.994 Hz | −0.010 cents |
| 3000 Hz | 3000 Hz | −0.002 cents |
| 8000 Hz | 8000 Hz | +0.001 cents |

That is within 0.07 cents, and within 0.003 cents by zero-crossing timing in a standalone probe. On
the same FFT measure `LadderFilter` reaches 0.41 cents and `OtaCascadeFilter` 0.28.

Driven further past the threshold, the oscillation goes progressively flat (cutoff 1 kHz):

| K | 3.01 | 3.05 | 3.1 | 3.2 | 3.35 | 3.5 |
|---|---|---|---|---|---|---|
| cents | −0.018 | −0.264 | −1.009 | −3.888 | −11.161 | −21.366 |

The first version of the pitch test ran at K = 3.5 and failed at −21.7 cents. A probe across K and
clip drive showed the offset depends on K alone. It does not move with clip drive at all, and clip
drive changes only the amplitude, exactly inversely (rms 8.41696, 2.10423, 0.526055 at clip drive
0.25, 1, 4). That is the signature of a limit cycle whose shape is fixed and whose size scales: the
clipper settles the oscillation where cancelled damping balances, and the further past K = 3 it
starts, the squarer the waveform and the slower its zero-crossing rate. It is the topology, not a
defect, and all three facts are now asserted. An engine that wants a tuned sine should sit just past
K = 3.

### The clipper sets the oscillation level

K = 3.5, cutoff 500 Hz:

| Clip drive | 0.5 | 1 | 2 | 4 | 8 |
|---|---|---|---|---|---|
| Level | +12.48 dBFS | +6.46 dBFS | +0.44 dBFS | −5.58 dBFS | −11.60 dBFS |

Monotonic, about 6.02 dB per doubling. The level is not normalised: like the passband gain, it is
left raw for an engine to scale.

### Solver convergence: two iterations, not one

Worst deviation from four iterations:

| Condition | 1 iteration | 2 | 3 |
|---|---|---|---|
| gentle (K 1.2) | −134.95 dB | −134.95 dB | −132.45 dB |
| resonant (K 2.8) | −76.55 dB | −118.47 dB | −118.47 dB |
| past threshold, hot (K 3.5, clip 8) | −70.99 dB | −120.41 dB | −121.57 dB |
| hard knee (K 2.95, clip 16) | −52.82 dB | −120.41 dB | −120.41 dB |
| **worst** | **−52.82 dB** | **−118.47 dB** | −118.47 dB |

This is where the Sallen-Key differs from the other two filters. One iteration is not converged
here, and the default is two. The clipper sits in a positive-feedback path, so in `F'(u)` its
derivative subtracts from the damping and can nearly cancel it, which slows Newton exactly where the
filter is most nonlinear.

Zero iterations is clamped away. The seed is the exact linear solution, so without an iteration the
clipper does not exist at all, and above K = 3 nothing bounds the filter: on a four-second render
at K = 3.5, zero iterations reached +708 dB.

### Stability, aliasing, denormals

- K = 3.5 with poles in the right half plane, driven by a 0.8 sine for 4 s: peak **5.82**, bounded
  by the clipper alone.
- Cutoff swept 40 Hz to 16 kHz at 1.2 kHz, resonance 0.9, clip drive 2: peak **3.90**, finite.
- Aliasing at 1× below 8 kHz, K = 2.8, cutoff 5 kHz, 1319 Hz input at 0.8: **−84.65 dB** at clip
  drive 1 and **−85.08 dB** at clip drive 8. These are a baseline for oversampling and ADAA, not
  comparable with the other filters' figures, which were taken at other settings.
- Output after 10 s of silence: **1.5e-20**, the injected floor, a normal float.

### Modelled versus approximated

Modelled: the transfer-function family, the K = 3 threshold, the gain-up passband, and the position
of the nonlinearity (the bootstrap path, not the signal path). Approximated: the clipper is a `tanh`.
A back-to-back diode pair has an exponential V-I curve and a harder knee, which the hard-knee
convergence condition only gestures at. The exact curve is RELIC-013.

---

## Saturators with ADAA (`source/core/dsp/Saturator.h`)

Memoryless curves with first- and second-order antiderivative anti-aliasing. Three curves: `tanh`
(first order only), hard clip and a triangle wavefolder (both orders). Every curve has unit slope at
the origin and output in [−1, 1]; drive is input gain applied before the operator.

### How it is checked

The operators are checked against references that share none of their arithmetic: direct
numerical integration of the curve, split at its corners so the quadrature is exact on each smooth
piece. First order is the mean of `f` along the segment between samples; second order is `f`
averaged against the hat function whose knots are the three samples (Hermite-Genocchi). Neither
reference subtracts antiderivatives, so neither has the cancellation the operators manage.

| Check | Worst measured |
|---|---|
| `F1(b) − F1(a)` against the integral of `f`, relative | 2.1e-14 (tanh) |
| `F2(b) − F2(a)` against the integral of `F1`, relative | 1.4e-14 (hard clip) |
| First-order operator, sample by sample on drifting, jumping, held and folding input | 3.0e-8 (float output rounding) |
| Second-order operator, the same | 5.0e-6 |

### The tolerance below which the fallback is used

Both formulas divide a difference of antiderivatives by a difference of inputs. Below a tolerance
on the input spacing they switch to the limit the quotient tends to. Too small and rounding is
amplified; too large and the limit is used where it is wrong, worst for a segment straddling a
corner. Swept over inputs up to ±64 (36 dB above the knee), spacings from one float ulp upwards,
segments straddling every corner, and turning points:

| Tolerance | First order, worst | Second order, worst |
|---|---|---|
| 1e-8 | −163.5 dB | +0.9 dB |
| 1e-7 | **−174.7 dB** | −30.5 dB |
| 1e-6 | −132.5 dB | −60.2 dB |
| 1e-5 | −112.9 dB | −91.3 dB |
| 3e-5 | −102.6 dB | **−102.6 dB** |
| 1e-4 | −92.8 dB | −92.8 dB |
| 1e-3 | −73.0 dB | −72.9 dB |

First order uses 1e-7, second order 3e-5. First order can afford a tiny tolerance because the input
is a float: two different samples are never closer than one float ulp, so the quotient stays well
conditioned far below the spacing a double input would allow. Second order divides by the spacing
twice; its worst case, −103 dB, falls on isolated samples where the input turns or holds within
3e-5 of a corner. That is below the instrument's −92 dB floor. A curve-specific divided difference
that skips the subtraction within one piece would lower it further; nothing measured so far calls
for it.

### Latency and high-frequency droop

In the linear region the operators reduce to averages: first order to `(x[n] + x[n−1]) / 2`,
second order to `(x[n] + x[n−1] + x[n−2]) / 3`. An impulse through the hard clip comes out exactly
as those taps: half a sample of delay and one sample. The droop, measured with a 0.5 sine and
predicted as `cos(πf/fs)` and `|1 + 2cos(2πf/fs)| / 3`, at 48 kHz:

| Frequency | First order | Second order |
|---|---|---|
| 1 kHz | −0.019 dB | −0.050 dB |
| 5 kHz | −0.474 dB | −1.287 dB |
| 10 kHz | −2.011 dB | −5.919 dB |
| 15 kHz | −5.105 dB | −22.13 dB |
| 20 kHz | −11.74 dB | −12.25 dB |

Every measured value matches its prediction to within 1e-6 dB. This is the cost that pairs ADAA
with oversampling rather than replacing it: at 2x (96 kHz) the first-order loss at 20 kHz is
−2.0 dB and the second-order −5.9 dB. A dry/wet mix around a saturator must delay its dry path by
the operator's latency (`kLatencySamples`), or the two comb-filter.

### Aliasing

Alias-to-signal, the worst non-harmonic component relative to the fundamental, in dB. Two
fundamentals at two input amplitudes (the amplitude is the drive into a curve whose knee is at 1).

At 1x, 48 kHz, below 8 kHz:

| Curve | Condition | Naive | First order | Second order |
|---|---|---|---|---|
| tanh | 1319.1 Hz × 4 | −91.2 | −91.2 | — |
| tanh | 1319.1 Hz × 16 | −40.1 | −55.8 | — |
| tanh | 4111.7 Hz × 4 | −39.1 | −63.2 | — |
| tanh | 4111.7 Hz × 16 | −22.5 | −43.0 | — |
| hard clip | 1319.1 Hz × 4 | −47.3 | −63.0 | −79.2 |
| hard clip | 1319.1 Hz × 16 | −35.7 | −51.4 | −67.7 |
| hard clip | 4111.7 Hz × 4 | −38.3 | −71.8 | −77.6 |
| hard clip | 4111.7 Hz × 16 | −21.5 | −41.8 | −60.9 |
| fold | 1319.1 Hz × 4 | −29.9 | −52.0 | −70.0 |
| fold | 1319.1 Hz × 16 | −14.7 | −36.7 | −52.5 |
| fold | 4111.7 Hz × 4 | −19.9 | −35.9 | −48.0 |
| fold | 4111.7 Hz × 16 | +6.9 | −19.9 | −29.3 |

At 96 kHz, below 20 kHz — standing in for 2x oversampling, since what folds below 20 kHz here is
what a decimation filter cannot remove:

| Curve | Condition | Naive | First order | Second order |
|---|---|---|---|---|
| tanh | 1319.1 Hz × 4 | −95.4 | −95.4 | — |
| tanh | 1319.1 Hz × 16 | −64.2 | −77.4 | — |
| tanh | 4111.7 Hz × 4 | −65.2 | −79.4 | — |
| tanh | 4111.7 Hz × 16 | −29.6 | −43.2 | — |
| hard clip | 1319.1 Hz × 4 | −61.5 | −75.0 | −88.6 |
| hard clip | 1319.1 Hz × 16 | −50.0 | −65.4 | −78.5 |
| hard clip | 4111.7 Hz × 4 | −38.8 | −52.4 | −67.2 |
| hard clip | 4111.7 Hz × 16 | −27.2 | −40.7 | −55.1 |
| fold | 1319.1 Hz × 4 | −40.2 | −56.0 | −71.2 |
| fold | 1319.1 Hz × 16 | −15.3 | −30.3 | −44.7 |
| fold | 4111.7 Hz × 4 | −23.3 | −39.6 | −60.2 |
| fold | 4111.7 Hz × 16 | +7.1 | −15.2 | −33.6 |

Where the naive figure is at the instrument floor (tanh × 4 at 1319.1 Hz) there is nothing to
improve. Elsewhere first order gains 15.6 to 33.5 dB at 1x and 13.2 to 22.3 dB at 2x; second order
gains a further 5.8 to 19.0 dB at 1x and 13.1 to 20.5 dB at 2x. The tests assert 12, 4, 10 and
10 dB respectively.

What these say about the default of first order at 2x (ARCHITECTURE §7): at × 4, aliasing below
20 kHz lands between −52 and −79 dB for `tanh` and the hard clip, but only between −40 and −56 dB
for the wavefolder, which second order takes to −60 to −71 dB. Hard folding of a high note is the
exception: the folder at × 16 on the 4 kHz note stays at −15 dB with first order and −34 dB with
second, at 2x. An engine that folds that hard needs a higher factor, and that is its call to make
against these numbers.

### Not implemented

- Diode and triode curves (RELIC-017).
- A second antiderivative for `tanh`. It needs the dilogarithm per sample; first order at 2x is
  the intended pairing.
- SIMD. The operators run per sample in `double`; their cost is measured with the other blocks'
  benchmarks.

---

## Oversampling (`source/core/dsp/Oversampler.h`)

Cascaded 2x halfband stages, 1x / 2x / 4x / 8x. **Live** uses polyphase IIR allpass pairs and
reports 0 latency; **HighQuality** uses linear-phase FIR and reports its exact latency, always a
whole number of host samples. Filters are designed by `juce::dsp::FilterDesign`; the stages are our
own (ADR-020). Measured by `relic_dsp_tests "[oversampling]"` at a 44.1 kHz host rate, the hardest
common rate, since it leaves the least room above 20 kHz.

### Specification and where it comes from

| | Value | Why |
|---|---|---|
| First-stage transition | 0.045 of the stage rate | passband edge 0.25 − 0.0225 = 20.07 kHz at 44.1 kHz; 0.0465 is the most that still passes 20 kHz |
| Later-stage transition | 0.2 | those stages only have to keep the audio band, at most 0.113 of their rate |
| Live stopband | 96 dB | the 16-bit floor; JUCE's own maximum-quality downsampler stops at 75 dB |
| HighQuality stopband | 120 dB, designed for 123 | JUCE's closed-form FIR halfband undershoots its request by 0.5–1.7 dB (measured below) |

### Measured

| | 2x | 4x | 8x |
|---|---|---|---|
| Live: worst alias into 0–20 kHz | −103.10 dB | −100.20 dB | −100.20 dB |
| Live: worst upsampling image | −102.77 dB | −100.14 dB | −100.13 dB |
| Live: passband deviation, 20 Hz–20 kHz, round trip | 2e-8 dB | 2e-8 dB | 4e-8 dB |
| Live: delay at low frequency, source / effect path (host samples, reported as 0) | 1.83 / 3.66 | 2.48 / 4.96 | 2.81 / 5.62 |
| HighQuality: worst alias into 0–20 kHz | −122.71 dB | −122.71 dB | −122.73 dB |
| HighQuality: worst upsampling image | −120.97 dB | −121.97 dB | −122.37 dB |
| HighQuality: passband deviation, round trip | 1.2e-5 dB | 1.2e-5 dB | 1.2e-5 dB |
| HighQuality: reported latency, source / effect path | 45 / 89 | 50 / 100 | 53 / 105 |
| HighQuality: worst error against the input delayed by that latency | 3.0e-7 | 3.0e-7 | 3.9e-7 |

How each is measured, without trusting a window: the harness's Blackman-Harris floor is near
−92 dB, above every stopband here.

- **Aliasing**: a tone generated at the top rate, swept in 517 Hz steps across every frequency that
  folds below 20 kHz. It can reach the host rate only by folding, so the whole output is alias,
  measured by RMS.
- **Imaging**: the upsampler's full impulse response, transformed unwindowed, is its exact
  frequency response. The test requires the response to have died below 1e-9 inside the frame.
- **Passband**: amplitude by quadrature over a whole number of cycles. An RMS over a fractional
  cycle count reads a delay as a level change: it reported 0.02 dB at 20 Hz for HighQuality's
  87-sample delay before the measurement was corrected.
- **Latency**: the HighQuality output compared sample by sample with the input delayed by the
  reported latency, on both paths. Live's `filterDelay()` (the group delay at DC, computed from the
  coefficients) agrees with the measured phase delay of a 54 Hz tone to within 1e-5 samples.

The FIR designer's shortfall: asked for 120 dB it delivered 118.3 dB (2x imaging) to 119.5 dB.
Designing in double precision changed nothing to the reported digit, so it is the method,
Zahradnik's closed-form approximation to equiripple, not float rounding. Asking for 123 dB
(`kFirDesignMarginDb`) delivers 121–122.7 dB, at the cost of one to three samples of latency.

### Other properties

| Property | Measured |
|---|---|
| Subnormal outputs after an impulse and 11.6 s of silence | 0 in every mode and factor; the IIR output reaches exact zero |
| Output with ragged block sizes (1, 7, 128, 3, 64, 127, 2) | identical, bit for bit, to 128-sample blocks |
| Allocation or locking in `sourceBlock`, `upsample`, `downsample`, `reset` | none (`RtGuard`) |
| Largest sample step switching 1x to 2x Live on a 1 kHz tone through a 20 ms crossfade | 0.07113, against the tone's own 0.07118; a hard switch gives 0.1106 |
| Transistor ladder, drive 8, 1319.1 Hz, alias-to-signal below 8 kHz | 1x −64.92 dB, 2x −91.21 dB, 4x −91.24 dB |

The ladder figures at 2x and 4x sit on the window's floor: 2x buys at least 26 dB, and what 4x
adds cannot be seen by this measurement.

Not measured yet: CPU cost. That waits for the benchmark target, the next Phase 2 item, and goes into
`docs/PERFORMANCE.md` with the machine it ran on.


## Envelopes (`source/core/dsp/Envelope.h`)

The timing rules are ADR-021. Everything below is from `relic_dsp_tests "[envelope]"` at 48 kHz unless
stated; the tests check each figure and fail if it changes.

### Timing and levels

| Property | Measured |
|---|---|
| Linear attack 10 ms, decay 20 ms, release 30 ms | lands on 1.0, sustain and 0 exactly at samples 480, 960 and 1440; midpoints within 1e-7 |
| Delay 5 ms and hold 10 ms | exactly 240 and 480 samples |
| Attack 10 ms at 44.1, 96 and 192 kHz | ends on the sample `round(0.01 · rate)` |
| RC decay against `shape(k, x)`, curves −1 to +1 | worst error below 1e-6 over 4800 samples |
| Release from part way up a 1 s attack, release 50 ms | reaches 0 on sample 2400 exactly |
| Legato retrigger from 0.5, attack 100 ms, curve 0.2 | reaches the peak in 3171 samples, predicted 3171; full attack 4800 |
| Decay doubled half way through a 100 ms linear decay | no step; ends 4800 samples later, as the new time's remaining half |
| Decay time nudged every 32-sample block | segment of 4800 nominal samples ends after 4832, monotonic |
| Start 0.3, peak 0.8, sustain 0.5, end 0.3 | every segment lands on its level, nothing leaves 0.3–0.8 |

### Robustness

| Property | Measured |
|---|---|
| Every curve from −1 to +1 in steps of 0.25 | attack, decay and release all monotonic and inside their end points |
| Sustain moved from 1 to 0 with decay 10 ms | no subnormal output in 1 s; settles to exact 0 |
| Zero attack, decay and release; looping trapezoid with zero times | no NaN; zero-time segments jump, a looping trapezoid's off lasts one sample |
| 20,000 blocks of random settings, levels −1..+1 and random gates | always finite, never outside the levels it was given |
| Allocation or locking in `setParams`, `gateOn`, `gateOff`, `process` | none (`RtGuard`) |

The tests were checked by breaking the envelope on purpose: restarting a segment when a time changes,
removing the denormal flush, and changing the curve constant each fail at least one test.

### Not measured yet

CPU cost per voice waits for the benchmark target. The recursion is one multiply-add per sample in
double precision; sustain is one more.

---

## Analog drift (`source/core/dsp/DriftSource.h`, `AnalogDrift.h`)

Each oscillator wanders on its own, and a slower temperature-style wander moves the whole unit
together; both add to AgeModel's static tuning error. A wander is a cubic B-spline through random
points uniform on -1..1, one new point per segment, so its statistics can be derived before
measuring them (`tools/dsp/drift_bspline.py`). Measured in `tests/dsp/AnalogDriftTests.cpp`:

| Property | Predicted | Measured |
|---|---|---|
| RMS of one wander | sqrt(151/945) = 0.39974 | 0.40002 (40 seeds x 2,000 segments) |
| Peak | at most 1, by construction | 0.982 |
| Autocorrelation at 0.5 / 1 / 2 / 4 segments | 0.8399 / 0.4930 / 0.0497 / 0 | 0.8398 / 0.4923 / 0.0457 / 0.0017 |
| Upward centre crossings per second, at 50 / 200 Hz | 50 / 200 | 49.90 / 197.4 |
| Largest step, per segment | at most 2 | 1.40 |
| Largest change of step, per segment squared | at most 4 | 3.76 |
| Same values at any block size (1 to 4096, random) | identical | 32,000 of 32,000 bit-identical |

Bit-identical holds within one build. The first macOS CI run found 208 of those 32,000 values a
float step apart: inlined at different call sites, Apple arm64 fused the basis polynomial's
multiply-adds differently. `DriftSource::value` is now compiled once, out of line.
| 44.1 / 48 / 96 kHz, same moments over two minutes | within 1e-3 | within 1.2e-5 |
| Correlation between oscillators (496 pairs, ten minutes) | mean 0, largest near 0.24 | mean -0.002, largest 0.217 |
| Largest wandering offset at Age 100 over 28 minutes | at most 4 + 3 cents | 6.29 cents |

The crossing rate is the one number that had to be measured rather than derived: the process is
not gaussian, so Rice's formula (0.1877 crossings per segment) is off by 4 %. The constant used,
0.19522 per segment, comes from 2 million simulated segments (standard error 0.00014). At 200 Hz
the C++ test reads 1.3 % low because it samples every 16 samples and a segment there is only 47.

At Age 100 the depths are 4 cents for each oscillator's own wander (about one wander every 12 s)
and 3 cents for the thermal one (about one every 100 s). RMS is 0.40 of the depth, so two
oscillators of one voice wander about 2.3 cents RMS apart. These depths are design targets, like
every AgeModel magnitude, not measurements of any original instrument.

Five deliberate breaks were each caught by the test aimed at them: two basis weights swapped,
the segment length ignoring the crossing-rate constant, reseeding without restarting the
position, the thermal part left out of the offset, and every oscillator seeded alike.

Not modelled, by choice: warm-up after power-on, and the exponential converter's temperature
dependence, which detunes high notes more than low ones (ADR-023).

---

## Diode ladder (`source/core/dsp/DiodeLadderFilter.h`)

Four coupled sections: each capacitor is joined to its neighbours through a diode pair (tanh), so
the stages load one another and the four poles spread (-0.121, -1, -2.347, -3.532 times the
section frequency) instead of coinciding as in the transistor ladder. Linearised, the open loop is
1 / (p^4 + 7p^3 + 15p^2 + 10p + 1); its phase crosses -180 degrees at sqrt(10/7) times the
section frequency, where the loop gain reaches one at k = 901/49 = 18.39
(`tools/dsp/diode_ladder.py`). Cutoff is defined as that oscillation frequency (ADR-024). This
models the coupled structure, not one instrument's measured circuit.

| Measurement | Result |
|---|---|
| Linear response against the bilinear-mapped prototype, 48 points (2 cutoffs x 3 resonances x 8 frequencies) | within 0.016 dB |
| DC gain at resonance 0 / 0.5 / just under the threshold | 0 / -21.09 / -25.58 dB, as 1/(1+k) predicts to 1e-6 |
| Below the threshold (0.9 x), 2 s after an impulse | -200 dBFS |
| Self-oscillation at full resonance, 55 Hz to 3 kHz | -156 to -160 cents from the cutoff, -144 at 8 kHz |
| Oscillation offset at 1.005 / 1.02 / 1.05 / 1.125 x the threshold | -10 / -37 / -81 / -160 cents |
| Same offset at drive 1 and drive 8 | -159.92 and -159.92 cents |
| Peak under audio-rate cutoff, resonance and drive modulation | 0.37 |
| After 10 s of silence | 1e-20, the anti-denormal floor |

**The oscillation runs flat, and tracks.** At the threshold the linear loop oscillates exactly at
the cutoff. Further past it, the first coupling's tanh compresses the feedback current, which
lowers the loop's effective section frequency, so the pitch drops with resonance. It does not
depend on drive: the model is scale-invariant in drive, which changes only the amplitude. Across
55 Hz to 3 kHz the offset stays within 4 cents of itself, so a self-oscillating diode ladder
follows the keyboard; how far past the threshold the resonance control should reach is the
engine's voicing decision.

**Solver.** Each Newton step solves a tridiagonal system (Thomas) plus the feedback corner
(Sherman-Morrison), starting from the exact linear solution. Measured one step at a time from the
same state, against four iterations:

| Condition | 1 iteration | 2 iterations |
|---|---|---|
| noise, drive 1, resonance 0.5 | -132.8 dB | -132.8 dB |
| noise, drive 8, resonance 0.85 | -98.5 dB | -129.6 dB |
| self-oscillating, drive 1 | -132.3 dB | -138.3 dB |
| self-oscillating, drive 24 | -134.8 dB | -140.8 dB |

The default is two. Zero is not allowed: the purely linear solve grows without bound above the
threshold. The first version of this test compared whole runs, which measures phase drift in a
self-oscillation rather than the solver, and its "worst" started at 0 dB so could never record a
negative figure; both are fixed.

### Not yet implemented

A four-voice SIMD version (RELIC-026), until Matrix VC uses it. (Since done: `DiodeLadderFilterLanes`,
which matches this filter with a difference of exactly 0 in every lane; DiodeLadderFilterLanesTests.)

### Sensitivity to rounding above self-oscillation

At high cutoff and resonance past the self-oscillation threshold, driven hard by noise, the diode
ladder magnifies a last-bit difference: moving one input sample by one float ulp, at about 14 kHz
and resonance 0.82 under the 3 Hz sweep of DiodeLadderFilterLanesTests, changes later output by up
to 0.16 (scalar filter against itself, x86, clang). Below the threshold the same change stays under
1e-7. So two builds that round one multiply-add differently (FMA on one, not the other) render the
same patch differently there, though each is deterministic. Found when CI's macOS run compared the
lanes with the scalar filter (run 52989656614). Consequence for golden files of Matrix VC renders:
compare them per platform, or keep their patches out of that region.

## Effects (`source/core/fx`)

Measured by `relic_fx_tests` (dev-debug, Linux container, 2026-12-29); every figure below is asserted
by a test, most against a prediction made before running it. Reproduce one with
`./build/dev-debug/tests/fx/relic_fx_tests "[chorus]" -s`, or `[delay]`, `[plate]`, `[rack]`,
`[phaser]`, `[flanger]`, `[drive]`, `[compressor]`, `[bbd]`, `[spring]`, `[hall]`, `[eq]`,
`[bits]`, `[imager]`, `[rotary]`, `[ducker]`.

**Phaser** (`PhaserTests.cpp`). With the sweep held at Centre (1 kHz), the measured gain matches
the predicted transfer function, ½(1 + A/(1 − k A z⁻¹)) with A the N-stage allpass cascade, within
1e-3 + 0.1 % at 100 Hz to 7 kHz, for 4, 6, 8 and 12 stages, feedback 0, ±50 and 90 %, in both
voicings (Classic's loop gain is half the control). Every one of the N/2 predicted notches is below
−54 dB; Centre is a peak for 4, 8 and 12 stages (unity to 2e-3) and a notch for 6. Width 0: the two
sides are identical; Width 100: they differ.

**Flanger** (`FlangerTests.cpp`). Held still (Manual 1 ms), the gain matches the predicted comb with
its feedback loop within 1e-3 + 0.1 % at five frequencies and four feedback settings; the first notch
(500 Hz) is below −60 dB. Through zero at Depth 0 is a plain delay: an impulse comes out as 1 at
48 samples later and below 1e-5 elsewhere. Swept at full Depth, a 500 Hz and a 4.5 kHz tone are each
notched below 0.05 once per sweep; a 150 Hz tone is never below 0.85.

**Drive** (`DriveTests.cpp`). Small-signal gain is Drive + Level within 0.03 dB in all five modes,
at Drive 0, 12 and 30 dB, Bias 0 and 100 % (tape's emphasis cancelling). Second harmonic of a
1 kHz sine at 18 dB drive: Tube −23.0 dB; Tape, Transistor, Diode and Fold at Bias 0 −134 to −135 dB
(the float floor); any mode at Bias 60 % above −50 dB. Silence stays exactly 0 at full Drive and Bias.
Tone at 2 kHz: −3.0 dB at the corner (within 0.2), more than 22 dB down at 8 kHz.
The exponential clip curve's ADAA (`SaturatorTests.cpp`): aliasing below 8 kHz at 48 kHz improves
by 15.7 dB (1.3 kHz ×4 and ×16), 22.1 dB (4.1 kHz ×4) and 20.9 dB (×16); at 96 kHz below 20 kHz by
13.2–13.6 dB. F1 differences are exact to 1.1e-14 relative.

**Compressor** (`CompressorTests.cpp`). The static curve is continuous at both knee edges and gives
slope × knee / 8 at the threshold. A −6 dBFS sine, 4:1 at −20 dB, comes out at −16.5 dBFS within
0.05 dB in all three characters at 0.1 ms / 1 s; FET at 1 ms / 100 ms reads −16.22 (peak-detector
ripple, reported, not asserted). On a DC step, reduction reaches 1 − 1/e of its −10.5 dB at 480
samples (10 ms Attack, within 1) and recovers to 1/e at 9600 (200 ms Release, within 1). Opto's
release from 24 dB over: 200 ms after 50 ms of compression, 362 ms after 4 s (both include the RMS
detector's own fall); VCA's is the same after either. Ratio 1 is transparent within 1e-5; the quiet
side follows the loud side's gain within 1e-5.

**BBD delay** (`BbdDelayTests.cpp`). One trip's response is the two clock filters' Butterworth
curve times the Tone and Low Cut filters', evaluated at the bilinear-warped frequency since all are
prewarped TPT SVFs: within 0.1 dB at a quarter, one and one and a half times the corner, at 300 and
600 ms (the unwarped analogue curve is 1.6 dB off at 1.5 × 5461 Hz, which is why the prediction
warps). The echo's peak lands within a sample of Time plus the filters' group delay at 50, 100, 250
and 600 ms. Each repeat is Feedback times one trip's response within 3 %, at 200 Hz and at the
corner. Feedback 110 % holds a sustained echo (RMS above 0.05 after 6 s) below a peak of 1.

**Spring reverb** (`SpringReverbTests.cpp`). A 2 ms tone burst's first return peaks within 1 ms of
the transit plus the dispersion chain's group delay at its frequency, at 300 Hz and 3 kHz, Drip 0
and 100 %; at Drip 100 % the lows trail by 13.6 ms per trip, at 0 % by 0.7 ms. T30 is 0.5 s at
Decay 1 s and 1.4 s at 3 s (half of T60 within 25 %; the chain's group delay varies with frequency,
so the decay does slightly). A rise of Shake kicks the tank (tail RMS above 1e-3 on silence); held
high from the start it adds nothing. Width 0 is exactly mono.

**Hall** (`HallTests.cpp`). T30 against Decay / 2: 0.55 s at 1 s, 1.3 s at 2.5 s, 3.05 s at 6 s,
within the 50 ms windows' resolution. Damping 80 % takes the tail's 6-12 kHz band from +9.1 dB to
−32.3 dB against its 200 Hz-1 kHz band at 48 kHz, and to −32.0 dB at 96 kHz: the damping is set at
8 kHz, so the rate does not change it. Tail correlation between the sides 0.017; Width 0 is exactly
mono. Pre-Delay 100 ms moves the onset by exactly 4800 samples.

**Vintage EQ** (`VintageEqTests.cpp`). Flat within 0.001 dB with every band at 0, in both modes. High
Boost is exactly its gain at its centre (within 0.02 dB) and flat at 100 Hz; the high attenuator
and the low boost shelves are at half their gain in dB at their corners within 0.02 dB; the low
attenuator follows its bilinear first-order curve within 0.02 dB at 10, 85 and 300 Hz; the console
shelves and peak land within 0.05 dB. Low Boost and Low Atten both at 10, 60 Hz: +2.18 dB at 20 Hz,
−2.22 dB at 120 Hz. The output stage costs under 0.06 dB at −12 dBFS and holds every band at
maximum below a peak of 3.8.

**Bit reducer** (`BitReducerTests.cpp`). At the host rate the quantisation error of a −0.9 dBFS sine
is the step over sqrt 12 within 5 % at 6, 8 and 12 bits; 1 bit gives only −1, 0 and +1; 24 bits stays
within half a step. At 8 bits, mu-law's error is 0.000126 against linear's 0.00197 at −40 dBFS, and
0.00873 against 0.00222 at −0.9 dBFS. At a 12 kHz rate the held value changes 12000 times in a second
(within 1; within 1 % with full Jitter). A 10 kHz tone with Filter off folds to 2 kHz at −6.8 dBFS;
Filter on cuts that by −26.04 dB, the two filter pairs' predicted response (each pair
1 / (1 + w^4), prewarped), within 0.05 dB.

**Stereo imager** (`StereoImagerTests.cpp`). Transparent at its defaults within 1e-6. Width 0 gives
identical sides; at 175 % the side is exactly 1.75 times and the mid unchanged (1e-5). With Bass Mono
at 120 Hz, a pure side signal follows the prewarped Butterworth highpass within 0.05 dB at 30, 120
and 1000 Hz, while a mono 40 Hz tone passes within 0.001 dB. Balance 100 % silences the left exactly;
−50 % with −6 dB Output scales each side exactly.

**Rotary** (`RotaryTests.cpp`). After one time constant of the switch to Fast, each rotor's speed is
1 − 1/e of the way within 0.1 %, at Ramp 50 % and 100 % (twice the time); Stop brings both to rest.
At Slow, a 4 kHz tone's level swings by the horn's 10.46 dB and a 100 Hz tone's by the drum's 6.02 dB,
each within 0.5 dB, with as many level peaks as its rotor's turns. On the fast horn a 4 kHz tone's
pitch swings ±1.866 % against 1.852 % predicted. Width 0 is exactly mono; Balance 100 % leaves a
100 Hz tone below −40 dB.

**Ducker** (`DuckerTests.cpp`, `ProcessorTests.cpp`). With 24 dB, 2 ms, 10 ms and 100 ms, the level is
untouched before the note, −12 dB halfway up the attack and −24 dB on its last sample, held for
exactly 480 samples, and at −24/e dB one release time constant later. A note mid-release continues
from the present envelope. Output is identical at block sizes 1, 13, 64, 500 and whole, and through a
rack taking a block whole or in chunks of 64. In the plugin, a note-on at sample 128 of a block takes
a sustained note's level down by more than 30 dB from sample 160 on, and not before.

**Delay line** (`DelayLine.h`, `tests/dsp/DelayLineTests.cpp`). Integer delays are exact. Hermite
interpolation on a sine: worst error under 1e-3 of full scale at 1 kHz and under 2 % at 4 kHz, in
48 kHz, at four fractional delays.

**Rack.**
- All slots bypassed: the output is bit-identical to the input.
- Mix 0: bit-identical to the input. Mix 100: after the 10 ms ramp, exactly the effect's output.
- Toggling bypass every 30 blocks on a 110 Hz sine, with an effect that inverts its input (the worst
  case: a hard switch steps by twice the signal): the largest sample-to-sample step stays within the
  sine's own step plus 0.0025, the ramp's predicted contribution being 0.0021. Without the ramp
  (deliberately broken) the test fails.
- Swapping an effect, and emptying a slot, under `RtGuard`: no allocation or deallocation on the
  audio thread; the replaced effects are destroyed only when the message thread drains (4 objects
  for 2 swaps: each effect and its hand-over box). Destroying the old effect on the audio thread
  instead (deliberately broken) aborts the run on the RtGuard violation.
- Output identical, sample for sample, at block sizes 1, 7, 100, 255, 256 and 1000 (more than the
  prepared maximum, which the rack splits).

**All units** (`tests/fx/EffectUnitTests.cpp`, over every registered unit): finite and below 4.0 at
every parameter at its minimum, maximum and midpoint, at 44.1, 48, 96 and 192 kHz, on full-scale
noise and a full-scale square; a tail below 1e-4 RMS 29 s after a second of noise, with no
subnormal output sample; no allocation while processing; output independent of the block size (1,
13, 64, 500); `reset()` clears every trace of earlier input.

**BBD chorus.** Read by feeding a slow ramp, so the output gives the delay sample by sample.
- Mode I, Depth 100 %: the delay sweeps from 80.0 to 257.6 samples. Predicted: ±1.85 ms (88.8
  samples) around 3.5 ms (168), plus the two lowpasses' group delay at DC, √2 / (2 tan(π fc / fs)) =
  0.41 samples each after the bilinear transform: 79.2 + 0.8 to 256.8 + 0.8. Measured centre 168.8.
- The sweep's period is sr / Rate to 0.5 %. At Width 100 % the two sides' delays sum to a constant
  (within one sample); at Width 0 they are identical; at Depth 0 the delay holds within 0.05 samples.
- Mode II sweeps 1.6 times deeper than mode I, to 1 %.
- Tone at 3 kHz against 16 kHz takes a 12 kHz tone down by 55.2 dB (four poles over two octaves).
- Hiss at Noise 100 %: 0.00013 RMS with no input, 0.00080 with a 0.5 input: the compander's 6:1.

**Tape delay.**
- The first echo's peak lands on the exact sample at 20, 250 and 1000 ms (960, 12000, 48000).
- Sync: 1/4 at 120 bpm is 0.5 s, 1/8 dotted at 100 bpm is 0.45 s, 1/8 triplet at 120 bpm is 1/6 s.
- Each repeat is Feedback times the last, within 3 %, at 30, 50 and 80 %.
- At 110 % feedback the loop sustains (last second above 0.1 RMS) and never exceeds full scale.
- Time changed from 300 to 600 ms mid-tone: the largest step is 2.2 times the input's own, the
  repeats bending in pitch, against the 3 times the test allows; a jump would be many times that.
- Spread 100 % puts the right echo 30 ms after the left, to the sample within 2.

**Plate.**
- T30 (the time to fall 30 dB, in 50 ms windows) on an impulse: 0.65 s at Decay 20 %, 1.95 s at
  70 %, 2.85 s at 70 % and Size 100 %.
- Damping at 1.5 kHz against 18 kHz takes the 6–12 kHz band of the tail down by 23.4 dB relative to
  200 Hz–1 kHz (+3.9 dB to −19.5 dB).
- The two outputs' correlation over the tail is 0.004 at Width 100 %; at Width 0 they are identical.
- The onset is at sample 428 with no pre-delay (predicted 429: the first output tap, 266 paper
  samples into the first tank delay at Size 50 %) and 5228 with 100 ms (4800 + 428).
