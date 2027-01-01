# Relic — Performance

Every number here names the machine, compiler and build it was measured with (ADR-013). Numbers from
different machines are not compared with each other, and nothing measured here is reported as
meeting the brief's Apple M1 budget.

## The budget, and what can be measured today

The brief's budget (§5): one engine at full polyphony, 8 mod slots, 4 effects, 2x oversampling, 48 kHz,
128-sample buffers, at most **8 % of one core on an Apple M1**. That is 1,667 ns of work per host sample
for everything.

No engine exists yet, so the whole-engine figure cannot be measured. What is measured is each DSP
building block on its own, which shows where the budget will go. The last column of the table below
is one instance's share of that 1,667 ns when it runs at 2x oversampling (two samples per host sample),
**on the machine named, not on an M1**.

| Tier (ADR-013) | Status |
|---|---|
| 1. Local, Linux x86_64 container | measured below |
| 2. CI runners | macOS arm64 measured on every push: job summary and the `relic-bench-macOS` artefact |
| 3. Apple M1 hardware | unverified: not measured on M1 yet |

## How to run it

```bash
cmake --preset ci-release && cmake --build --preset ci-release --target relic_bench
./build/ci-release/tests/benchmarks/relic_bench                 # full run, Markdown table
./build/ci-release/tests/benchmarks/relic_bench --filter ladder  # a subset
./build/ci-release/tests/benchmarks/relic_bench --json out.json  # also as JSON
```

Each block runs on one thread in 128-sample blocks at 48 kHz: a warm-up, then 15 repetitions of 48,000
samples. The median, fastest and slowest repetitions are reported. Inputs are generated before timing:
full-scale white noise (x4 for the saturators), and an 80 Hz to 8 kHz cutoff sweep for the modulated
rows. A debug build labels itself as such; its numbers mean nothing. `ctest -L benchmark` runs a
one-repetition smoke test that checks the tool still works, not its numbers.

## Local: Linux x86_64, 2026-12-25

- CPU: Intel(R) Xeon(R) Processor @ 2.30GHz, 4 logical cores, in a shared cloud container
- Compiler and build: gcc 13.3.0, `ci-release` (Release, `-ffp-contract=fast`, no `-march`)
- Repeatability: two full runs agreed within 2.6 % on every median

| Group | Block | Median ns/sample | Fastest | Slowest | % of a core at 48 kHz | at 96 kHz (2x) | Share of 8 % budget, one instance at 2x |
|---|---|---:|---:|---:|---:|---:|---:|
| oscillator | saw, fixed pitch | 2.28 | 2.27 | 2.63 | 0.011 | 0.022 | 0.3 % |
| oscillator | pulse, fixed pitch | 3.15 | 3.14 | 3.96 | 0.015 | 0.030 | 0.4 % |
| oscillator | triangle, fixed pitch | 3.51 | 3.49 | 4.50 | 0.017 | 0.034 | 0.4 % |
| oscillator | sine, fixed pitch | 4.32 | 4.31 | 4.79 | 0.021 | 0.042 | 0.5 % |
| oscillator | pulse, pitch and width set every sample | 5.17 | 5.14 | 5.81 | 0.025 | 0.050 | 0.6 % |
| filter | transistor ladder, fixed cutoff | 258.62 | 256.96 | 261.49 | 1.241 | 2.483 | 31.0 % |
| filter | transistor ladder, cutoff and resonance every sample | 262.83 | 261.15 | 264.61 | 1.262 | 2.523 | 31.5 % |
| filter | state-variable, fixed cutoff | 10.30 | 10.00 | 11.11 | 0.049 | 0.099 | 1.2 % |
| filter | state-variable, cutoff and resonance every sample | 18.44 | 18.32 | 19.04 | 0.088 | 0.177 | 2.2 % |
| filter | OTA cascade 4-pole, fixed cutoff | 309.76 | 309.12 | 310.38 | 1.487 | 2.974 | 37.2 % |
| filter | OTA cascade 4-pole, cutoff and resonance every sample | 321.20 | 320.60 | 326.54 | 1.542 | 3.084 | 38.5 % |
| filter | Sallen-Key, fixed cutoff | 78.69 | 78.37 | 80.70 | 0.378 | 0.755 | 9.4 % |
| filter | Sallen-Key, cutoff and resonance every sample | 81.82 | 81.49 | 82.63 | 0.393 | 0.785 | 9.8 % |
| saturator | std::tanh, no anti-aliasing | 13.13 | 12.81 | 13.26 | 0.063 | 0.126 | 1.6 % |
| saturator | tanh, first-order ADAA | 12.16 | 11.85 | 12.98 | 0.058 | 0.117 | 1.5 % |
| saturator | hard clip, first-order ADAA | 4.01 | 3.79 | 4.23 | 0.019 | 0.038 | 0.5 % |
| saturator | hard clip, second-order ADAA | 4.62 | 4.47 | 5.19 | 0.022 | 0.044 | 0.6 % |
| saturator | triangle fold, first-order ADAA | 10.62 | 10.23 | 11.05 | 0.051 | 0.102 | 1.3 % |
| saturator | triangle fold, second-order ADAA | 12.08 | 11.58 | 12.55 | 0.058 | 0.116 | 1.4 % |
| oversampling | live 2x, source (down only) | 11.52 | 11.23 | 11.64 | 0.055 | n/a | 0.7 % |
| oversampling | live 2x, effect (up and down) | 13.59 | 13.18 | 13.94 | 0.065 | n/a | 0.8 % |
| oversampling | live 4x, source (down only) | 24.33 | 24.16 | 24.93 | 0.117 | n/a | 1.5 % |
| oversampling | live 4x, effect (up and down) | 29.21 | 28.99 | 30.27 | 0.140 | n/a | 1.8 % |
| oversampling | live 8x, source (down only) | 50.50 | 50.09 | 51.41 | 0.242 | n/a | 3.0 % |
| oversampling | live 8x, effect (up and down) | 60.40 | 60.13 | 61.01 | 0.290 | n/a | 3.6 % |
| oversampling | HQ 2x, source (down only) | 55.87 | 55.31 | 57.00 | 0.268 | n/a | 3.4 % |
| oversampling | HQ 2x, effect (up and down) | 98.82 | 96.94 | 100.28 | 0.474 | n/a | 5.9 % |
| oversampling | HQ 4x, source (down only) | 88.00 | 87.19 | 89.44 | 0.422 | n/a | 5.3 % |
| oversampling | HQ 4x, effect (up and down) | 152.33 | 151.51 | 174.04 | 0.731 | n/a | 9.1 % |
| oversampling | HQ 8x, source (down only) | 154.34 | 153.46 | 155.84 | 0.741 | n/a | 9.3 % |
| oversampling | HQ 8x, effect (up and down) | 264.79 | 263.60 | 268.26 | 1.271 | n/a | 15.9 % |
| modulation | envelope, gated every 100 ms | 3.72 | 3.71 | 4.07 | 0.018 | 0.036 | 0.4 % |
| modulation | smoother, linear, always moving | 2.09 | 2.09 | 2.42 | 0.010 | 0.020 | 0.3 % |
| modulation | smoother, geometric, always moving | 4.85 | 4.85 | 5.14 | 0.023 | 0.047 | 0.6 % |
| modulation | smoother, one-pole, always moving | 8.21 | 8.20 | 8.55 | 0.039 | 0.079 | 1.0 % |

### What this says

- **The two nonlinear ladders dominate everything else.** The transistor ladder costs 259 ns per sample
  and the OTA cascade 310 ns: 25 to 30 times the linear state-variable filter, and more than every
  oscillator, saturator, envelope and smoother put together. At 2x oversampling one ladder voice takes
  31 % of the whole engine's budget on this machine, so 8 voices with one ladder each would need
  about 2.5 times the budget before anything else runs.
- **The cost is latency, not arithmetic.** Each sample of the ladder evaluates `tanh` 8 times, and each
  evaluation waits for the one before it: four stages in series, twice (one Newton step, then the
  committing pass). `std::tanh` alone measures 13 ns, because independent calls overlap in the
  pipeline; the ladder's calls cannot. The Sallen-Key, with one nonlinearity per pass, costs 79 ns.
- **Modulating the cutoff every sample is nearly free** for the nonlinear filters (+2 to +4 %), since the
  coefficient work is small beside the solver. For the linear SVF it nearly doubles the cost (10 to
  18 ns), which is still small.
- **Oversampling is affordable in Live mode** (12 ns per host sample at 2x for a source) and costs about
  five times more in HighQuality, as expected for 120 dB linear-phase FIR filters; HQ is meant for
  offline rendering.
- Everything else is small: oscillators 2 to 5 ns, ADAA saturators 4 to 12 ns (first-order tanh ADAA is
  no dearer than plain `std::tanh`), the envelope 4 ns, the smoothers 2 to 8 ns.

### Consequence (as first measured)

The ladders as first written did not fit the budget at full polyphony on this machine. Whether an M1 is fast
enough to close a 2.5x gap is not known until it is measured, and it should not be counted on. Two changes are planned rather than guessed at, and each will be measured here:
a cheaper `tanh` with a known error bound, and processing four voices at once across SIMD lanes
(ADR-008), which hides exactly this kind of latency. Tracked as RELIC-023, to be done before Dream80
is benchmarked in Phase 4.

## CI runner, macOS arm64 (tier 2)

First measured on run 51864987135, commit `7307504`, before the speed-up below. The runner reports
itself as **Apple M1 (Virtual), 3 logical cores**, macOS arm64, Apple clang 17, Release: GitHub's
macOS runners are virtual machines on M1 hardware. That is the closest proxy available, not a physical
M1, so ADR-013 does not let it stand in for tier 3. Selected rows, median ns per sample:

| Block | Linux container | macOS runner |
|---|---|---|
| transistor ladder, fixed / modulated | 258.6 / 262.8 | 134.7 / 140.3 |
| OTA cascade 4-pole, fixed / modulated | 309.8 / 321.2 | 174.0 / 178.9 |
| Sallen-Key, fixed / modulated | 78.7 / 81.8 | 65.6 / 63.7 |
| state-variable, fixed / modulated | 10.3 / 18.4 | 10.8 / 13.3 |
| `std::tanh` | 13.1 | 4.0 |
| oscillators | 2.3 to 5.2 | 3.9 to 7.1 |
| live oversampling 2x, source / effect | 11.5 / 13.6 | 21.5 / 38.5 |
| HQ oversampling 2x, source / effect | 55.9 / 98.8 | 76.4 / 139.8 |

The runner halves the ladders' cost but not enough: 8 voices with one transistor ladder each would
still need about 1.3 times the engine budget on it. The oversamplers and the second-order ADAA cost
more there than here. The full table is in the run's job summary and its `relic-bench-macOS`
artefact; every later push adds a new one.

## RELIC-023, step 1: a rational tanh

The three nonlinear filters now evaluate tanh through `fastTanh` (`DspMath.h`): an odd rational,
cubic over cubic in x², fitted by `tools/dsp/fit_tanh.py`, clamped at ±7, within 1.3e-6 of
`std::tanh` and never reaching 1. What it did to their sound is in `docs/DSP_MEASUREMENTS.md`
("The tanh inside the nonlinear filters"): nothing measurable, at most 0.003 dB on any level or alias
figure and 0.0002 cents on any pitch.

Linux container, same build, two runs agreeing within 1 % (median ns per sample):

| Filter | Before | After | Speed-up |
|---|---|---|---|
| transistor ladder, fixed / modulated | 258.6 / 262.8 | 146.2 / 146.0 | 1.77x / 1.80x |
| OTA cascade 4-pole, fixed / modulated | 309.8 / 321.2 | 175.9 / 175.9 | 1.76x / 1.83x |
| Sallen-Key, fixed / modulated | 78.7 / 81.8 | 58.2 / 56.8 | 1.35x / 1.44x |

At 2x one transistor ladder voice now takes 17.5 % of the engine budget here, so 8 voices would
need 1.4 times it: closer, still not there. The rational tanh is still one division per stage in a
chain of eight, so the remaining cost is mostly latency. Step 2 is four voices per SIMD batch
(ADR-008), which runs four independent chains side by side.

## RELIC-023, step 2: four voices per SIMD batch

`LadderFilterLanes` (`source/core/dsp/LadderFilterLanes.h`) runs four transistor ladders in the lanes
of one register, one voice per lane, each with its own cutoff, resonance, drive and state (ADR-008,
xsimd, SSE2 on x86_64 and NEON on arm64). It is LadderFilter's algorithm, operation for operation.
On this machine, in both the debug and the release build, every lane's output is **bit-identical**
to a scalar `LadderFilter` fed the same signal: 24 comparisons, one second each, at 0, 1 and 2
Newton iterations, fixed and modulated every sample, one lane self-oscillating at maximum drive. The
test allows 1e-4, not zero, because a compiler may fuse multiply-adds differently in the scalar and
vector code on targets with FMA.

Linux container, Release, two runs agreeing within 1 %; times per voice and per sample:

| Transistor ladder | Scalar | 4 per batch | Speed-up |
|---|---|---|---|
| fixed cutoff | 146 ns | **41 ns** | 3.6x |
| cutoff and resonance set every sample | 146 ns | **49 ns** | 3.0x |

Against the first measurement (259 ns), the ladder is now 6.3 times cheaper per voice.

**What it means for the budget, on this machine.** Eight voices at 2x oversampling cost
8 x 2 x 41 = 656 ns per host sample: **39 %** of the 8 % budget for the filters alone, leaving 61 %
for the oscillators, envelopes, modulation and effects. As first written they needed 248 %. This is
the filter in isolation, not an engine: whether a whole Dream80 voice fits is RELIC-022's question,
answered only once the engine exists.

**Not yet done.** The OTA cascade (176 ns) has the same shape and would gain the same way; it is
not ported until an engine uses it, so the lane version cannot drift from a filter nobody runs yet
(RELIC-024).

## Both steps on the macOS runner (tier 2)

Run 51918019584, commit `243efda`, Apple M1 (Virtual), 3 logical cores, Apple clang 17, Release. The
run for `af03eb2` alone was cancelled when `243efda` was pushed, so there is no runner figure for
step 1 by itself. This run's spread between fastest and slowest repetitions was wider than the
previous one's, so the fastest column is given too. Per voice and per sample:

| Transistor ladder | Before (`7307504`), median / fastest | After (`243efda`), median / fastest |
|---|---|---|
| scalar, `std::tanh` then `fastTanh`, fixed cutoff | 134.7 / 134.4 | **171.4 / 154.6** |
| 4 voices per SIMD batch, fixed cutoff | — | **53.5 / 46.1** |
| 4 voices per SIMD batch, modulated every sample | — | **48.4 / 45.0** |
| OTA cascade, scalar, fixed cutoff | 174.0 / 165.5 | 193.4 / 184.8 |
| Sallen-Key, scalar, fixed cutoff | 65.6 / 62.1 | 68.4 / 63.0 |

**On Apple silicon, step 1 made the scalar filters slower, not faster.** The platform's own
`std::tanh` measures 4.3 ns there, a third of the 13 ns it costs on this Linux machine, and in a
chain of eight the rational tanh's division costs more than it saves: the scalar ladder went from
134.7 to 171.4 ns (fastest 134.4 to 154.6), the OTA cascade by 11 % and the Sallen-Key by 4 %. The speed-up
measured here on Linux does not carry over.

**Step 2 is what pays on both.** Four voices per batch cost 46 to 53 ns per voice on the runner, 2.5
to 2.9 times less than the original scalar ladder. Eight voices at 2x take 8 x 2 x 53.5 = 856 ns per
host sample, **51 %** of the budget for the filters (44 % at the fastest repetition), against 129 %
as first written. Tier 2 is still a virtual machine; ADR-013 keeps this from standing in for a
physical M1.

**What follows from it.** Engines will run their ladders four voices at a time, so the lane path is
the one that matters, and there it wins on both platforms. The scalar filters are what is left for
code that cannot batch voices; whether they should use `std::tanh` on Apple platforms is logged as
RELIC-025 rather than decided from one noisy run on a virtual machine.

## Oscillator sync

Linux container, Release, two runs agreeing within 3 %. A master and a synced saw together, one sync
event per master cycle (master 220 Hz, slave 596 Hz), per sample:

| Pair | Median |
|---|---|
| saw alone, for comparison | 2.1 ns |
| saw hard-synced to a master | 5.5 ns |
| saw reverse-synced to a master | 5.5 to 5.7 ns |

Two oscillators cost about 4.3 ns, so the sync itself, its corrections included, adds about 1 ns per
sample on average.

## Analog drift

Linux container, Release. A whole unit's drift, 8 voices of 4 oscillators plus the thermal wander,
advanced and read once per 128-sample block, per host sample: 2.7 to 6.1 ns over six runs, most
near 3.4 ns. That is about 0.2 % of the 8 % budget (1667 ns per host sample).

## Diode ladder

Linux container, Release, three runs. Per sample: 112 to 141 ns with a fixed cutoff, 115 to 146 ns
with cutoff and resonance set every sample, within 10 % of the scalar transistor ladder in the same
runs (115 to 154 ns). Its four-voice version is in "Matrix VC in four-voice lanes (RELIC-026)".

## Whole engine: Dream80 (RELIC-022)

Linux container (Intel Xeon @ 2.10 GHz, 4 cores; GCC 13.3, `ci-release`), one run of 15
repetitions, `relic_bench --filter engine`. This container's CPU is not the one in the earlier
sections, so compare these rows only with each other and with the filter rows measured in the same
run. Not an M1 number (ADR-013).

Each row is everything one instance does per host sample at 48 kHz: the engine at 96 kHz through
the voice allocator, eight notes held, plus the 2x downsampler. No modulation slots and no effects
exist yet, so the brief's full budget case (8 mod slots, 4 effects) is not measurable.

| Case | Median ns per host sample | Fastest | Slowest | % of one core | Share of the 8 % budget |
|---|---:|---:|---:|---:|---:|
| 8 voices, default patch (1 oscillator, transistor ladder) | 2476 | 2405 | 2541 | 11.9 % | 148 % |
| 8 voices, 3 oscillators + noise + high-pass, transistor ladder | 2676 | 2049 | 2947 | 12.8 % | 161 % |
| 8 voices, 3 oscillators, OTA cascade, LFO on cutoff | 3051 | 2432 | 3807 | 14.6 % | 183 % |

In the same run the scalar transistor ladder cost 153 ns per sample with cutoff and resonance
changing every sample, and the four-voice `LadderFilterLanes` 47 ns per voice.

### What this says

The engine is over budget, and the filter is the reason: 8 voices x 2 (oversampling) x 153 ns is
2450 ns, almost all of the 2476 ns measured. Oscillators, envelopes, drift, control-rate updates and
the downsampler together are about 30 to 200 ns. Dream80 runs its voices one at a time through the
scalar filters. Moving the transistor ladder to `LadderFilterLanes` (bit-identical, measured)
would make the filter about 750 ns, which puts the default patch near half the budget on this
machine. The OTA cascade needs its own lane version first (RELIC-024). Tracked as RELIC-030.

### After grouping the ladder (RELIC-030)

Dream80 now runs the transistor ladder four voices to a register (`LadderFilterLanes`). Same
machine and build; this container was noisy while measuring, so the three runs are all shown
(median of 15 repetitions each, ns per host sample, share of the 8 % budget in brackets):

| Case | Run 1 | Run 2 | Run 3 | Before grouping |
|---|---:|---:|---:|---:|
| 8 voices, default patch (transistor ladder) | 794 (48 %) | 956 (57 %) | 991 (59 %) | 2476 (148 %) |
| 8 voices, 3 oscillators + noise + high-pass | 1011 (61 %) | 1254 (75 %) | 1011 (61 %) | 2676 (161 %) |
| 8 voices, 3 oscillators, OTA cascade | 2389 (143 %) | 3009 (181 %) | 2570 (154 %) | 3051 (183 %) |

The ladder patches are 2.5 to 3.1 times cheaper and inside the budget on this machine, with room
left for the modulation matrix and effects that the brief's budget case includes. The OTA rows did
not change: that model still runs one voice at a time and needs its own lane version (RELIC-024).
Not an M1 number; macOS CI publishes the Apple-silicon equivalent with each push.

On macOS CI (GitHub `macos-14` runner, "Apple M1 (Virtual)", 3 logical cores; Apple clang,
`ci-release`; run 52070402147, commit 2624be0, one run of 15 repetitions):

| Case | Median ns per host sample | Fastest | Slowest | Share of the 8 % budget |
|---|---:|---:|---:|---:|
| 8 voices, default patch (transistor ladder) | 940 | 915 | 960 | 56 % |
| 8 voices, 3 oscillators + noise + high-pass | 1229 | 1156 | 1336 | 74 % |
| 8 voices, 3 oscillators, OTA cascade | 3453 | 3186 | 3676 | 207 % |

The same picture as the local tier: the ladder patches fit, the OTA patch does not until RELIC-024.
A virtual machine, so still not a measurement on real M1 hardware (ADR-013).

The sound did not change. Rendering five scenarios (8, 32, 7 with 4-voice unison and 3 voices; Age
0 to 100 %; resonance 20 to 100 %; block sizes 1, 37, 97, 128 and 256; 910,170 samples) gave output
bit-identical to the one-voice-at-a-time engine once both start each note with a cleared filter.
Without that, the one difference is a silent voice in a group that is still playing: its filter
keeps running on zero input and its leftover ring decays, where before it froze until the voice
was reused. Measured against a clean start, the decayed state differs by at most -58 dBFS where the
frozen one differed by -45 dBFS, so the grouped engine is the closer of the two to a filter that is
always running, which is what the original's filters were.

### With the mod matrix (ADR-026)

Same Linux container and build preset as above, measured on 2026-12-27. The container was slower
than at the measurements above, so the previous commit (`0f6981a`, matrix not yet wired in) was
built alongside and run alternately with this one. Median of 15 repetitions, ns per host sample.

| Case | Before wiring (2 runs) | After (3 runs) | Share of the 8 % budget, after |
|---|---:|---:|---:|
| 8 voices, default patch, nothing routed | 1074, 1087 | 1140, 1142, 1262 | 68–76 % |
| 8 voices, 3 oscillators + noise + high-pass | 1357, 1365 | 1409, 1415, 1418 | 85 % |
| 8 voices, 3 oscillators, OTA cascade | 3387, 3394 | 3437, 3470, 3472 | 206–208 % |
| 8 voices, default patch, **8 mod slots** | — | 1687, 1689, 1710 | **101–103 %** |

- **Nothing routed** costs 1 to 7 % (13 to 75 ns): per-voice copies of the modulatable values and a
  per-block lookup of which parameters a slot moves. A first version cost 15 % because the matrix
  advanced all 72 of its smoothers every tick; it now advances only those its plan reads, and does
  nothing at all with nothing routed.
- **8 slots** is the brief's budget case without its 4 effects (which do not exist yet): 8
  per-voice sources on 8 per-voice destinations, every one evaluated for every voice at every tick
  (every 8 samples at 96 kHz), each with a 5 ms lag. It adds about 550 ns over the default patch and
  is just over the budget on this machine. Two of the eight slots move envelope times, which makes
  each voice recompute its envelope at every tick: moving those two slots to oscillator levels
  measured 1595 and 1599 ns, so they account for about 130 ns. The rest is the slot evaluation and
  the range conversions (`toNormalised`, `fromNormalised`, one `exp2` for drive) per voice per tick.
- What would bring it down is logged as RELIC-033. With effects still to come, this case has to
  come down before Phase 6 closes.

Not an M1 number (ADR-013); macOS CI runs the same rows on each push.

## Effects (ADR-027)

Same Linux container, `ci-release`, measured on 2026-12-29 with
`./build/ci-release/tests/benchmarks/relic_bench --filter fx`, two runs. Median of 15 repetitions,
ns per host sample, stereo, on full-band noise. The rack runs at the host rate, so the table's
"at 96 kHz (2x)" and "at 2x" columns do not apply to these rows; the share below is of the 8 %
budget at 48 kHz.

| Case | Run 1 | Run 2 | Share of the 8 % budget |
|---|---:|---:|---:|
| BBD chorus, default (mode I) | 50 | 51 | 3.0 % |
| Tape delay, default | 76 | 84 | 4.6–5.1 % |
| Plate, default | 196 | 196 | 11.8 % |
| Rack, 4 slots on (chorus, tape delay, plate, chorus) | 424 | 442 | **25–27 %** |

- The rack's own overhead (copying the dry path, the per-sample mix ramp, reading 18 parameters per
  slot per block) is the difference between the rack row and the sum of its four effects: about
  70 ns.
- The plate is the heaviest: 14 output taps and 8 allpasses, every read fractional because Size can
  glide. Reading whole samples whenever Size has settled is the obvious saving if it is needed.
- **The brief's budget case** (one engine at full polyphony, 8 mod slots, 4 effects, 2x) now exists
  in full. On this machine it is the 8-slot row above (1687–1710 ns) plus the rack (424–442 ns):
  about 2130 ns per host sample, **about 129 %** of the budget. RELIC-033 is where it comes down.

### RELIC-033: bringing the budget case down

Measured on 2026-12-30 on the same Linux container, `ci-release`, by building the previous commit
(`c307ba3`) and this change side by side and running the two benchmarks alternately, three rounds
each, so both see the same machine load. The container itself runs faster today than on
2026-12-29 (the 8-slot row was 1687–1710 ns then and 1346–1349 ns today on the same code), which is
why the comparison is between builds on the same day and not against the tables above.

| Case | Before (`c307ba3`) | After | Change |
|---|---:|---:|---:|
| Dream80, 8 voices, 8 mod slots (2x) | 1346, 1349, 1349 | 1212, 1213, 1215 | −10 % |
| Plate, default | 164, 164, 165 | 116, 117, 117 | −29 % |
| Rack, 4 slots on | 361, 369, 370 | 318, 322, 322 | −13 % |
| **Budget case** (8 slots + rack) | **about 1716 (103 %)** | **about 1534 (92 %)** | |

What changed:

- **Modulated parameters convert their base value once per tick, not once per voice.** A modulated
  value is `fromNormalised(clamp(toNormalised(base) + offset))`; the base is the same for every
  voice, so its `toNormalised` (a `pow`) now runs once per control tick per modulated parameter and
  is cached. The output is **bit-identical** to before on a fixed render of the benchmark's 8-slot
  patch (8 notes with pressure and mod wheel, 172 800 samples, compared with `cmp`).
- **The plate's 14 output taps read with linear interpolation** instead of Hermite
  (`DelayLine::readLinear`). This is not bit-identical: the default plate's impulse response loses
  nothing below 4 kHz, 0.1 dB at 1–4 kHz, 0.4 dB at 4–8 kHz, 0.9–1.1 dB at 8–12 kHz and 1.3–2.3 dB
  above 12 kHz, a slightly darker top octave, smaller than a step of its Damping control. All plate
  tests (decay time, damping, decorrelation, pre-delay) pass unchanged.

Tried and not kept, each measured against the same baseline:

- **Caching each slot's bypass and amount once per tick** in the matrix: bit-identical, but within
  noise (1243–1252 ns against 1222–1230). The compiler already hoists most of it.
- **Skipping the conversion when a voice's offset is exactly 0:** within noise, and not
  bit-identical.
- **Reconfiguring a voice's envelope only when a modulated time moves by more than 0.1 %:** within
  noise (1223–1230 ns), and it changed the render by up to 1.2e-5. Not worth a tolerance.
- **A polynomial sine for the effects' LFOs** (`std::sin` replaced, error 2.1e-7): it slowed the
  tape delay from 70 to 83 ns and saved nothing on the others, where the per-sample `std::sin` was
  never the cost.

Where the rest goes, from a callgrind profile of the 8-slot row against the default patch: the
matrix's per-voice slot evaluation (about 40 % of the extra), the per-voice `fromNormalised` (an
`exp`/`log`, about 30 %), and the envelope reconfiguration when slots move envelope times (about
15 %). Each is per voice per tick at the 8-sample control rate; raising `global.modDivisor` to 16
would halve all three, at the cost of modulation resolution.

**On the macOS runner** (tier 2, a virtual machine, not real M1 hardware), run 52669160081 on this
commit (`e4d5a5c`), 2026-12-30, median ns per host sample:

| Case | Before (run 52524357495, `d0a6d7a`) | After | Share of budget |
|---|---:|---:|---:|
| Dream80, 8 voices, 8 mod slots (2x) | 1444 | 1310 | 78.6 % |
| Rack, 4 slots on | 240 | 224 | 13.4 % |
| **Budget case** (8 slots + rack) | **about 1684 (101 %)** | **about 1534 (92.0 %)** | |

The budget case is under the brief's 8 % on both measured tiers, with about 8 % headroom on each.
That headroom is for the rest of the brief: the 12 effect units still to build are not in it, nor
the second Dream80 layer (RELIC-029). RELIC-033 is closed; the OTA filter type is still over budget
on its own (RELIC-024).

### On the macOS runner (tier 2)

The same rows on GitHub's macOS arm64 runner (a virtual machine, not real M1 hardware), run
52524357495 on commit `d0a6d7a`, 2026-12-29. Median ns per host sample; share of the 8 % budget at
48 kHz.

| Case | ns | Share |
|---|---:|---:|
| BBD chorus | 26 | 1.6 % |
| Tape delay | 54 | 3.3 % |
| Plate | 99 | 5.9 % |
| Rack, 4 slots on | 240 | 14.4 % |
| Dream80, 8 voices, 8 mod slots (2x) | 1444 | 86.7 % |

The effects run about twice as fast here as on the Linux container, as the engine does. **The full
budget case** (the last two rows together) is about 1684 ns, **about 101 %** of the budget on this
runner: just over, so RELIC-033 still has to bring it down, by less than it looked from Linux alone.
(The table the benchmark writes doubles the effects' share in its last column, which assumes 2x
oversampling; the rack runs at the host rate, so the shares here are its own.)

Not an M1 number (ADR-013); macOS CI runs the same rows on each push.

## Dream80's second layer and ring modulator (ADR-031, ADR-032)

Local Linux container, `Intel(R) Xeon(R) Processor @ 2.10GHz`, 4 cores, 2026-12-30, `ci-release`.
This container was a fresh machine, slower and noisier than the one the rows above were measured on
(the default patch reads about 1227 ns here against 1074 there), so these rows are compared only
with each other: the same benchmark built from the engine before ADR-031 (`2b9d083`) and from the
engine after ADR-032, run alternately three times each. The fastest of the three runs; ns per host
sample at 48 kHz, 2x.

| Case | Before | After |
|---|---:|---:|
| Dream80, 8 voices, default patch | 1227 | 1228 |
| Dream80, 8 voices, 3 oscillators + noise | 1528 | 1553 |
| Dream80, 8 voices, 3 oscillators, OTA | 3656 | 3640 |
| Dream80, 8 voices, 8 mod slots | 1621 | 1709 |
| Dream80, 8 voices, two layers + ring | — | 1723 |

- With layer 2 and the ring modulator off, the engine costs what it did, within this machine's
  noise (single runs of the same binary varied by up to 50 %).
- **Layer 2 plus the ring modulator** (one oscillator, one state-variable filter, one envelope and
  a sine per voice) adds about 170 ns over three oscillators, about 10 % of the brief's budget
  (1667 ns per host sample). It is paid only by patches that switch them on.
- Before ADR-032 the "two layers + ring" row set parameters that did not exist yet, so it played the
  three-oscillator patch; its "Before" is left out.

**Instruction counts.** Since timings on this machine move by more than the change, the same rows
were also counted with callgrind (instructions over the whole benchmark run, which is
deterministic), for the engine before ADR-031, after it, and after ADR-032:

| Case | Before ADR-031 | After ADR-031 | After ADR-032 |
|---|---:|---:|---:|
| 8 voices, default patch | 5.947 G | — | 6.108 G (+2.7 %) |
| 8 voices, 3 oscillators + noise | 9.195 G | 9.398 G (+2.2 %) | 9.785 G (+6.4 %) |
| 8 voices, 8 mod slots | 9.423 G | — | 9.675 G (+2.7 %) |

- ADR-031's share is the per-voice control work for its parameters (about 125 M instructions in
  the voice update) whether they are used or not.
- In the three-oscillator row, most of ADR-032's share is not its own code: with layer 2's
  oscillator added, GCC stopped inlining `Oscillator::nextSample` into the voice's source, which
  costs about 260 M instructions there. Forcing it back (`[[gnu::flatten]]` on the source) won
  those back in that row but cost about 75 M in the other two, so it was not kept: the net was
  within 1 %, and a hint tuned for one compiler and one patch is not worth carrying. The rest is
  two checks per voice sample for whether layer 2 and the ring are in use (about 75 M).
- On the macOS runner (clang), run 52824007053 measured the default patch at 1036 ns, three
  oscillators at 1382 ns and 8 mod slots at 1525 ns, against 1007, 1241 and 1295 ns before ADR-031
  (run 52753233033) and 1123, 1433 and 1600 ns after it (run 52813077573): on that runner too, the
  differences between runs are as large as the change.


## OTA cascade in four-voice lanes (RELIC-024)

Local Linux container, `Intel(R) Xeon(R) Processor @ 2.60GHz`, 4 cores, 2026-12-31, `ci-release`.
Another fresh machine, so these rows are compared only with each other: the same benchmark built
from the engine before this change (`116aa22`) and after it, run alternately three times each.
Ns per host sample at 48 kHz, 2x, fastest run; the share is of the brief's 1,667 ns.

| Case | Before | After |
|---|---:|---:|
| Dream80, 8 voices, default patch | 1361 (82 %) | 1361 (82 %) |
| Dream80, 8 voices, 3 oscillators, OTA | 4122 (247 %) | 1851 (111 %) |
| Dream80, 8 voices, 3 oscillators + noise (ladder), for comparison | — | 1828 (110 %) |

The filter on its own, ns per voice per sample at the filter's rate:

| Block | Scalar `OtaCascadeFilter` | `OtaCascadeFilterLanes` |
|---|---:|---:|
| OTA cascade 4-pole, fixed cutoff | 210 | 60 (3.5x) |
| OTA cascade 4-pole, cutoff and resonance every sample | 210 | 75 (2.8x) |

- The OTA patch is 2.2 times cheaper and now costs what the ladder patch with the same three
  oscillators does. What remains over budget in that row is the oscillators and the rest of the
  voice, not the filter: the same as the ladder patch, so it is no longer a filter-specific gap.
- The sound is unchanged. Each lane matches the scalar filter with a difference of exactly 0 on
  this machine (OtaCascadeFilterLanesTests), and the default patch, all 25 factory presets, and each
  of those 26 forced onto the OTA filter rendered bit-identical before and after (52 hashes of 400
  blocks each).
- On this machine every engine row is about 25 % slower than on the one the earlier sections were
  measured on (the default patch reads 1361 ns here against 1074 there), which is why the 3-oscillator
  rows read over 100 % here and not there.
- **On the macOS runner** (run 52893949271, a virtual M1, not real hardware): the OTA patch read
  1839 ns (110 %), against 3387 to 3472 ns (206 to 208 %) in the runs after ADR-026; the filter on
  its own 62 ns per voice in lanes against 189 to 235 ns scalar. The ladder patch with three
  oscillators read 1634 ns in the same run, so on that runner too the two filter types now cost
  about the same. Single-run figures on a shared runner: the spread within the run was up to 40 %.

## Matrix VC (ADR-033)

Linux container (Intel Xeon 2.60 GHz, 4 cores), `ci-release`, two runs, same session as the Dream80
rows beside them. Per host sample at 48 kHz, 2x live oversampling, notes held as for Dream80. The
budget column is the brief's 8 % of one core.

| Case | ns per host sample | Budget |
|---|---:|---:|
| Matrix VC, 2 voices (its own polyphony), default patch | 1018–1057 | 61–63 % |
| Matrix VC, 8 voices, default patch | 3765–3811 | 226–229 % |
| Matrix VC, 8 voices, busy patch (3 oscillators, noise, ring, CVs every sample, filter feedback) | 5384–5457 | 323–327 % |
| Dream80, 8 voices, default patch (same runs) | 1406–1439 | 84–86 % |

- **At its own polyphony Matrix VC is within the brief's budget**, which is set for an engine at its
  original polyphony (§5). The original is monophonic; Matrix VC defaults to two voices.
- **Per voice it costs about 2.6 times a Dream80 voice** (470 against 180 ns per host sample). Most
  of it is the diode ladder, which runs one voice at a time: about 120 ns per engine-rate sample on
  its own (the "Diode ladder" section), twice per host sample at 2x. Dream80's ladders run four
  voices at once. The four-voice diode ladder is RELIC-026; eight voices of Matrix VC fit only after it.
  (Since done: see "Matrix VC in four-voice lanes". Eight voices went from 218 % to 123 %.)
- **The busy patch** adds about 200 ns per voice: per-sample CV reads (a `setCutoff` and two
  `setFrequency` per sample), the other oscillators, noise and the ring modulator.

**Memory**, both engines held at once (ADR-033): heap allocated from construction through
`prepare` at 32 voices and 96 kHz, release build. Dream80 53.1 KiB, Matrix VC 38.0 KiB.

**On the macOS runner** (tier 2: GitHub's virtual M1, not real hardware; run 52914020103, commit
`9eec06d`): Matrix VC at 2 voices 666 ns per host sample (**39.9 %** of the budget), 8 voices
2309 ns (138.5 %), the busy patch at 8 voices 3296 ns (197.8 %). Dream80 at 8 voices in the same run:
957 ns (57.4 %). The ratio between the engines matches the Linux figures.

## Matrix VC in four-voice lanes (RELIC-026)

Local Linux container, `Intel(R) Xeon(R) Processor @ 2.60GHz`, 4 cores, 2026-12-31, `ci-release`.
The same benchmark built from the engine before this change (`754ea72`) and after it, run
alternately three times each; the range of the three runs. Ns per host sample at 48 kHz, 2x; the
share is of the brief's 1,667 ns.

| Case | Before | After |
|---|---:|---:|
| Matrix VC, 2 voices (its own polyphony), default patch | 998–1007 (60 %) | 805–811 (48 %) |
| Matrix VC, 8 voices, default patch | 3638–3681 (218–221 %) | 2037–2088 (122–125 %) |
| Matrix VC, 8 voices, busy patch | 5167–5188 (310–311 %) | 3266–3324 (196–199 %) |

The filter on its own, ns per voice per sample at the filter's rate, two runs:

| Block | Scalar `DiodeLadderFilter` | `DiodeLadderFilterLanes` |
|---|---:|---:|
| diode ladder, fixed cutoff | 175–180 | 46–53 (3.4–3.8x) |
| diode ladder, cutoff and resonance every sample | 200–211 | 62–77 (2.7–3.2x) |

- **What changed.** `DiodeLadderFilterLanes` runs four voices' diode ladders in one SIMD register.
  Matrix VC's voices are patched per sample, and the filter's output feeds the same sample's
  amplifier and outputs, so the voice loop is now sample by sample: every voice up to its filter's
  input, one filter call per group of four voices, then every voice's remainder. The pin sum was
  also moved inline, a further 4 to 7 %.
- **The sound is unchanged.** Each lane matches the scalar filter with a difference of exactly 0
  on this machine (DiodeLadderFilterLanesTests). The default patch, all 50 factory presets, and
  each Matrix VC preset again at 12 and at 6 voices with a 10-note chord, stealing and a note added
  mid-chord rendered bit-identical before and after: 101 hashes of 400 blocks each. Voices still
  add into the output in voice order each sample, so the sum rounds as before; a test checks a
  chord across two filter groups is, bit for bit, the sum of its notes rendered alone.
- **Eight voices are still over the budget**, at about 123 %. What remains is spread across the
  voice rather than in one block (callgrind, 8 voices): the voice code around the filter about a
  fifth, the pin sums and the oscillators about a tenth each, control-rate work about a seventh.
  It is logged as RELIC-048. At its own polyphony, which is what the brief's budget is set for,
  Matrix VC is at 48 %.

**On the macOS runner** (tier 2: GitHub's virtual M1, not real hardware; run 52996222969, commit
`c4c2ce6`, a single run): Matrix VC at 2 voices 730 ns per host sample (43.8 %), 8 voices 1517 ns
(**91.0 %**), the busy patch at 8 voices 2122 ns (127.3 %); Dream80 at 8 voices 1091 ns (65.4 %) in
the same run. Before this change, on the same runner: 8 voices 138.5 %, busy patch 197.8 % (run
52914020103). The diode ladder on its own: 146 to 148 ns per voice scalar, 41 to 48 ns in lanes
(3.1 to 3.5x). So on that runner eight voices of the default patch fit the budget; on the local
tier they do not yet (RELIC-048).

## Sixteen Steps (ADR-033, ADR-035)

Linux container (Intel Xeon 2.60 GHz, 4 cores), `ci-release`, three runs in one session with the
other engines' rows beside them. This container runs about a quarter slower than the one the Matrix
VC sections were measured on (Dream80's default patch: 82 % here against 56–59 % there), so compare
rows within this table only. Per host sample at 48 kHz, 2x live oversampling; budget is the brief's
8 % of one core.

| Case | ns per host sample | Budget |
|---|---:|---:|
| Sixteen Steps, 4 voices (its own polyphony), default patch | 1196–1205 | 71.8–72.3 % |
| Sixteen Steps, 8 voices, default patch | 2176–2183 | 130.5–131.0 % |
| Sixteen Steps, 8 voices, sequenced patch (3 oscillators, noise, ring, sync; sequencer on pitch and cutoff gating the envelopes at 16 steps/s; envelope 2 and sample-and-hold on the filter) | 3455–3466 | 207.3–208.0 % |
| Matrix VC, 8 voices, default patch (same runs) | 2041–2050 | 122.4–123.0 % |
| Matrix VC, 8 voices, busy patch (same runs) | 3271–3278 | 196.3–196.7 % |
| Dream80, 8 voices, default patch (same runs) | 1372–1374 | 82.3–82.4 % |

- **At its own polyphony (4 voices) Sixteen Steps is within the brief's budget.**
- **Per voice it costs a little more than a Matrix VC voice** (about 270 against 255 ns per host
  sample at 8 voices): two envelopes instead of one, oscillator 3 always running as LFO 1, and the
  sequencer, against a cheaper filter. The transistor ladders already run four voices at a time.
- **At 8 voices it is over the budget on this tier**, as Matrix VC is; both are RELIC-048.

**macOS CI runner** (GitHub's virtual M1, not real hardware; a single run, CI run 53108079902 for
`0e38153`). This run was slower than earlier ones on the same runner (Dream80's default patch 71 %
here against 57 % before), so again compare rows within it only:

| Case | ns per host sample | Budget |
|---|---:|---:|
| Sixteen Steps, 4 voices, default patch | 988 | 59.3 % |
| Sixteen Steps, 8 voices, default patch | 1637 | 98.2 % |
| Sixteen Steps, 8 voices, sequenced patch | 2624 | 157.4 % |
| Matrix VC, 8 voices, default patch (same run) | 1699 | 101.9 % |
| Dream80, 8 voices, default patch (same run) | 1185 | 71.1 % |

**Memory**, all three engines held at once (ADR-033): heap allocated from construction through
`prepare` at 32 voices and 96 kHz, release build, measured with `mallinfo2` in this session:
Dream80 52.3 KiB, Matrix VC 35.8 KiB, Sixteen Steps 44.0 KiB.

