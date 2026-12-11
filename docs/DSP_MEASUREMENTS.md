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
