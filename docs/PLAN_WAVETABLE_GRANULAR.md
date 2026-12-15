# Plan: a wavetable engine and a granular engine

Status: **proposal, awaiting approval.** Nothing in this plan has been built. No ADR, roadmap row,
parameter or manifest entry has been added. Those changes happen only after approval, as part of the
stages in §10.

Read against: `PROJECT_BRIEF.md`, `ARCHITECTURE.md`, `DECISIONS.md` (ADR-001 to ADR-017),
`ROADMAP.md`, `../CLAUDE.md`, and `design/gui_handoff/GUI_HANDOFF.md`. Where the request conflicts
with those documents, the documents win: §1 lists each conflict and the decision it needs from you.
Everything after §1 assumes the recommended answers. If you choose differently, the affected section
changes with your answer.

Terms used below: `<e>` is an engine ID (`wavetable` or `granular`, see Q3). "Base px" are logical
pixels on the 1200 × 760 canvas (ADR-015). "Per-voice" and "control rate" have their
`ARCHITECTURE.md` §4.2 and §5 meanings.

---

## 1. Conflicts with the project docs

Each of these needs your decision. The recommendation is what this plan is written against.

| # | The request says | The project says | Recommendation |
|---|---|---|---|
| C1 | Add a wavetable engine and a granular engine that plays user samples | Brief §1: Relic is "a suite of algorithmic (**component-modeled, not sample-based**) emulations of **rare vintage analog synthesizers**". The roster has eight vintage engines, and v1 ships three of them. | This is a product-scope change, not a feature. If you want it, record it as an ADR that amends the brief. Then schedule the two engines after the v1 roster (see C2) rather than in place of it. |
| C2 | Build in five stages, now | CLAUDE.md: "finish a phase's exit criteria before starting the next". The project is in Phase 2. Nothing these engines plug into exists yet: there is no `Engine` interface or voice allocator (Phases 3–4), no mod matrix (Phase 3), no FX rack (Phase 6), no preset system (Phase 7), and the engine-view host is only partly built (Phase 5). | Stages 1 and 2 (DSP plus tests) are self-contained DSP-library work and can run now if you approve the reorder. Stages 3, 4 and 5 are **blocked** until Phases 3–4, 5 and 7 respectively; §10 marks each dependency. Running them earlier would mean inventing the interfaces those phases exist to design. |
| C3 | "Each engine's panel swaps into the existing layout when selected in the MODEL dropdown" | ARCHITECTURE §2: a view may include its engine's *descriptor* header and nothing else. Its data must come through gui-kit interfaces. The CBCB shell has no slot for engine-specific displays or editors. | Add three extension points to the GUI kit: a left-column panel, an optional page in the centre display, and an optional overlay over the centre frame. Add an `EngineDataAccess` boundary modelled on `ParameterAccess`/`AudioTap`. These extend the engine abstraction for every engine and are not special cases for these two. They need an ADR (proposed ADR-020, §9). |
| C4 | "Capture a few seconds of **any** Relic engine's output into a buffer" (for the granular engine) | ADR-004: exactly one engine is active per instance. The granular engine cannot hear another engine that is not running. | Make capture a **plugin-level** feature. It records the plugin's output, whichever engine is active, to a WAV in the user library, and the granular engine then loads that file like any other sample. No ADR-004 change. A live cross-engine capture would need ADR-004 reopened; rejected here for the reasons that ADR gives. |
| C5 | Per-chop settings (gain, pitch, reverse, fine start/end, loop, weight, lock, exclude) and "each new control is a parameter" | ADR-002: the host parameter list is fixed for a project's lifetime and every parameter costs host-list length. At 64 chops × 8 fields, that is 512 parameters whose meaning shifts whenever the chop list changes. | Per-chop data is **engine state** (the engine blob, ARCHITECTURE §9), edited through the undo manager, never host parameters. The global chop and selection controls are parameters (§5.3). |
| C6 | Continuous chop-analysis settings (sensitivity, minimum length, swing, silence threshold) are mod-matrix destinations | CLAUDE.md rules 1 and 5: no allocation and no unbounded work on the audio thread. Each of these settings re-runs onset or silence analysis, which is off-thread and takes from milliseconds to seconds. Modulating them per block would queue re-analysis continuously. | Keep them as parameters with `automatable = false` and `isModDestination = false`. They are stored and undoable and shown on the panel. They take effect when you press RE-CHOP, or live while no markers have been hand-edited. |
| C7 | "Both engines go through the existing … envelopes" | ARCHITECTURE §5.1 has shared per-voice sources `env.1..3`, but §4.1 has **no parameter namespace** for modulator-source parameters (envelope times, LFO rates). It also does not say how an engine's VCA uses a shared envelope. | Do not invent the namespace here. Phase 3 has to decide it for every engine, and this plan uses whatever Phase 3 settles. The working assumption is `env.1` for amp and `env.2` for filter, as the CBCB ENVELOPES panel labels them. See Q7. |
| C8 | MODEL names that are "descriptive and trademark-safe, matching the project pattern" | There are **two** patterns, and they disagree. ADR-001 and the brief use codenames (`Dream80`, `Matrix VC`). The GUI handoff uses `Relic <circuit letter>-<yy> · <year> <architecture>` (`Relic L-70 · 1970 Ladder Mono`), and its circuit letters and years assume a vintage original. Neither engine has an original. | The handoff defers to the project ("project decisions win"), so codenames per ADR-001. See Q3 for candidates. Neither pattern can be cleared from here: a trademark clearance search is a legal step I cannot do. |
| C9 | Unison of 1–8 voices per oscillator | ARCHITECTURE §6: the voice allocator already has a whole-voice **unison** mode (`global.voiceMode` = Unison). | Both are useful and not the same thing: oscillator unison stacks cheap oscillator copies inside one voice, while allocator unison stacks whole voices. Keep both, label the oscillator one "UNISON" in the oscillator panel only, and state in the manual that the two multiply. See Q15. |
| C10 | Window shapes, warp modes, chop modes and selection modes as choice lists | CLAUDE.md: IDs are never "retyped". A choice parameter's normalised mapping depends on its length, so adding an entry later moves every automated value. | Each choice list in §5 is **final at release**. A later addition would be a new parameter. The lists below are complete for that reason. |

---

## 2. Scope summary

Two engines added through the pluggable engine path (ARCHITECTURE §3, ADR-010), plus the shared
capabilities both need:

- **Wavetable engine** (`engine.wavetable.*`): two wavetable oscillators and a sub. Each oscillator
  has Position, Warp (Bend, Sync, PWM, Mirror, FM from the other oscillator), Unison of 1–8 with
  Detune, Spread and Blend, and Phase with Randomize. Tables are band-limited per octave at load
  time, with interpolation between frames and between mip levels. No FFT runs on the audio thread.
- **Granular engine** (`engine.granular.*`): a source sample, or a capture saved to the library.
  Controls: Position, Spray, Size (1–500 ms), Density (Hz or tempo-synced), Pitch with per-grain
  random, Pan Spread, Window (Hann, Tukey, Trapezoid, Exponential), Reverse probability and Freeze.
  Grains come from a preallocated pool of up to 64 per voice. Chops have automatic and manual
  editing and seven selection modes.
- **Shared sample capability** (`relic_samples`, new core module): decode, background resampling,
  the user library (tags, favourites, relative path + content hash), analysis (onsets, tempo, key,
  per-chop features), the chop model and auto-chopping, and the WAV/multi-frame table reader.
- **Shared voice tail**: both engines feed the existing filter models (Ladder 24, Snarl 12,
  Morph 12, OTA 24, the four filters already built and measured in Phase 2). After that come the
  shared envelopes (C7), the mod matrix, and the FX rack, which is engine-agnostic by design.
- **Plugin-level capture**: records the output of whichever engine is active to the library (C4).

Not in scope: layering two engines (ADR-004), dynamic parameter lists (ADR-002), and any new
effect units.

---

## 3. Class structure

### 3.1 Where each piece lives

| Target | New code | Why there |
|---|---|---|
| `relic_dsp` (core) | `WavetableData`, `WavetableBuilder`, `WavetableOscillator`, `PhaseWarp`, `GrainWindowTables`, `GrainVoice` / `Grain`, `GrainScheduler` | Generic DSP blocks, reusable by any engine, testable alone. This is the shared library's job (Phase 2). Adding blocks to it is not the "changing core to add an engine" that CLAUDE.md forbids. |
| `relic_samples` (**new core module**, `source/core/samples`) | `SampleBuffer`, `SampleLoader`, `Resampler`, `SampleRef`, `SampleLibrary`, `ContentHash`, `OnsetDetector`, `TempoEstimator`, `KeyEstimator`, `ChopFeatures`, `ChopDocument`, `ChopMap`, `AutoChopper`, `TableFile` | Two engines and the GUI need it, so it cannot live in either engine. It needs `juce_audio_formats` (decoders) and `juce_cryptography` (SHA-256), which ADR-003 does not list for core. Needs ADR-019 (§9). |
| `relic_engine_base` | `SubtractiveTail` (filter choice + filter + VCA hook), `ShellRoles` (maps shell panels to an engine's params), `EngineCommand` (load asset, audition, arm capture), `EngineAssets` (asset references in engine state) | Engine-abstraction additions every engine can use. They go in when the `Engine` interface is designed in Phase 4, as an ADR (ADR-020), not as special cases. |
| `relic_engine_wavetable` | `WavetableDescriptor.h`, `WavetableEngine`, `WavetableVoiceLanes`, `WavetableAssets`, `FactoryTables` | The engine, per ARCHITECTURE §3 |
| `relic_engine_granular` | `GranularDescriptor.h`, `GranularEngine`, `GranularVoiceLanes`, `ChopSelector`, `GranularAssets` | The engine |
| `relic_gui_kit` | `EngineView` (interface), `EngineDataAccess` (interface), `WaveformView`, `ChopEditor`, `TableStackView`, `GrainCloudView`, `AssetBanner`, `SampleBrowser` | Shared, reusable components |
| `relic_view_wavetable`, `relic_view_granular` | `WavetableView`, `GranularView` | Engine views, built only from the kit (ARCHITECTURE §11) |
| `Relic` (plugin) | `OutputCapture`, `EngineDataBridge` (implements `EngineDataAccess`), worker-thread wiring | The only place processor and GUI meet, as with `HostParameterAccess` and `OutputTap` today |
| `tools/` | `relic_table_gen` | Builds the factory tables offline from Relic's own DSP (§8) |

### 3.2 Wavetable DSP

```
WavetableData            immutable, ref-counted, shared between instances by content hash
  frames: up to 256, each 2048 samples (the import format)
  levels[11]: per-octave band-limited copies; level k keeps harmonics ≤ 1024 >> k
              stored length min(2048, max(256, 4 × highest harmonic)) + 3 guard samples, so
              linear interpolation inside a level stays at ≥ 4× oversampling of its top harmonic
              (levels 0–1 are capped at the 2048-sample frame: 2× for level 0, which only plays
              below about 23 Hz at 48 kHz). Per frame: 7 424 samples over the 11 levels, ≈ 3.6×.
  name, frameCount, contentHash, source (factory id | user SampleRef)

WavetableBuilder         worker thread only: frames → DC removal → FFT → band-limit per level →
                         inverse FFT → normalise. Uses juce::dsp::FFT. Never runs on the audio thread.

WavetableOscillator      audio thread; SoA over unison lanes (xsimd, 4 lanes, ADR-008)
  per sample: phase → PhaseWarp → read 2 adjacent frames × 2 adjacent mip levels (linear inside a
  level) → frame crossfade (position) → mip crossfade (pitch) → sum lanes with detune, spread, blend
  mip level chosen from the *effective* frequency: f0 × warp bandwidth factor (Sync ratio,
  FM peak deviation), so warp modes push towards duller levels instead of folding back

PhaseWarp                Bend (power curve), Sync (phase × ratio, wrapped), PWM (piecewise phase
                         squeeze), Mirror (triangle-fold of phase), FM (phase += index × other osc)
SubOscillator            the existing PolyBLEP/PolyBLAMP Oscillator (Phase 2) at −1 or −2 octaves
```

FM between the two oscillators: osc 2 reads osc 1's current sample, and osc 1 reads osc 2's previous
sample. That is a one-sample delay on one side, which breaks the algebraic loop. It is documented and
tested.

### 3.3 Granular DSP

```
Grain                    trivially copyable: start (absolute sample index into a SampleBuffer
                         generation), increment (pitch × rate ratio, signed for reverse), age,
                         length, window id, gain L/R, buffer generation
GrainVoice               fixed array of 64 Grain, active count, scheduler state, per-voice Rng
GrainScheduler           density (Hz or tempo division) → onset times inside the block; position +
                         spray inside the active region (chop or whole sample); at most `limit`
                         grains alive; when the pool is full a new grain is skipped and counted
                         (telemetry), never allocated
GrainWindowTables        built once at prepare(): Hann, Tukey, Trapezoid and Exponential at 1024
                         points, with Window Shape interpolating between two precomputed variants per
                         type, so the audio thread only does table reads
Grain read               4-point Hermite on the mip level that matches the grain's pitch ratio (an
                         octave-down copy is used above +12 st, two octaves above +24 st), so
                         transposing up does not alias
```

Swapping sources without clicks: a new `SampleBuffer` or `ChopMap` is published by atomic pointer
swap. Grains already playing keep the buffer generation they started on. The engine holds the
previous generation until no grain refers to it, then retires it through the `ReleasePool`. Only new
grains see the new source. Because every grain is windowed, a source change is inaudible as a
discontinuity.

### 3.4 Samples and chops (`relic_samples`)

```
SampleLoader      worker thread: decode (WAV, AIFF, FLAC; MP3 per Q9) → resample to the session
                  rate (windowed-sinc, off-thread so quality can be high) → optional normalise and
                  trim silence → build pitch mips → SampleBuffer. On a session rate change the
                  sample is re-resampled in the background; until then grains read the old buffer
                  with a corrected increment, so playback never stops.
SampleRef         { libraryRelativePath, sha256 (file bytes), displayName, lastKnownAbsolutePath }
SampleLibrary     user folder; index of path → hash; tags and favourites in the same user-side
                  database as preset favourites (ARCHITECTURE §9). Resolve order: relative path →
                  same file name anywhere in the library with a matching hash → any file with a
                  matching hash → "missing".
Analysis          off-thread, cancellable, progress-reporting:
                  OnsetDetector (spectral flux, sensitivity, minimum length),
                  TempoEstimator (onset autocorrelation), KeyEstimator (chroma + key profiles),
                  ChopFeatures (spectral centroid, RMS loudness, YIN pitch, spectral flatness)
AutoChopper       Transient | Beat grid (1/4–1/32, swing) | Equal (2–64) | Silence (threshold);
                  every boundary snapped to the nearest zero crossing, with a 2 ms fade applied at
                  read time
ChopDocument      message thread: markers, per-chop settings, lock/exclude, weights, detected
                  tempo and key (editable). Every edit is a juce::UndoableAction.
ChopMap           compiled from ChopDocument: an immutable, RT-readable table plus precomputed
                  feature rankings for the Similarity mode. Published by pointer swap.
TableFile         reads single-cycle and multi-frame WAV with 2048-sample frames, honouring a
                  "clm " chunk when present (the de-facto multi-frame marker written by a popular
                  wavetable synth; named in code comments only, never in the UI)
```

### 3.5 Data flow between threads

```
GUI (message)      ── ParameterAccess ──▶ parameter atomics
                   ── EngineCommand ────▶ CommandFifo (SPSC) ─▶ engine (load request ids, audition)
                   ◀─ EngineDataAccess ── previews (table stack, waveform peaks, chop document):
                                          immutable snapshots, polled at 30 Hz
                   ◀─ TelemetryFifo ───── per-block playheads and grain dots (lossy SPSC)
Worker             SampleLoader / WavetableBuilder / Analysis → build object → message thread
                   publishes → audio thread swaps → retired via ReleasePool (ARCHITECTURE §8)
Audio              engines read the published WavetableData / SampleBuffer / ChopMap only
```

---

## 4. Shared voice tail

Both engines hand their voice signal to a `SubtractiveTail`, so the shell's FILTER panel works
unchanged:

| Parameter ID (`<e>` = `wavetable`, `granular`) | Type and range | Default | Smoothing | Mod destination |
|---|---|---|---|---|
| `engine.<e>.filter.type` | Choice: Ladder 24, Snarl 12, Morph 12, OTA 24 | Ladder 24 | none | no (final list, C10) |
| `engine.<e>.filter.cutoff` | Float 20–20 000 Hz, Frequency mapping | 8 000 Hz | per-sample multiplicative, 20 ms | per-voice, audio |
| `engine.<e>.filter.resonance` | Float 0–100 % | 0 % | per-sample linear, 20 ms | per-voice, control |
| `engine.<e>.filter.drive` | Float 0–100 % | 0 % | per-sample linear, 20 ms | per-voice, control |
| `engine.<e>.filter.keyTrack` | Float 0–100 % | 50 % | block | per-voice, control |

Amp and filter envelopes are the shared `env.1` and `env.2` (C7). Env 2 reaches cutoff through a
default mod-matrix route in each engine's Init preset, not through a hidden hard-wired amount. That
way the routing is visible, editable, and drawn in the node graph.

`ShellRoles` maps the shell's FILTER panel controls to these IDs per engine. The panel then binds to
the active engine's parameters, which is how "each model shares the same parameter layout" (handoff)
stays true while IDs stay per-engine (ADR-002).

---

## 5. Parameters

Rules applied: namespaced `engine.<id>.<section>.<leaf>`, camelCase leaves. Every ID is new and
appended; no existing ID moves. Each has a formatter and a parser, a smoothing time and an explicit
`modScope`/`modRate` (CLAUDE.md). `versionHint` is the release they ship in. The manifest
(`resources/param_manifest.json`) is updated in the same commit. Every continuous parameter is a mod
destination unless the table says why not.

### 5.1 Wavetable engine: 39 parameters (34 + the 5 tail parameters)

Repeated for `N` = 1 and 2:

| ID | Type and range | Default | Smoothing | Mod |
|---|---|---|---|---|
| `engine.wavetable.oscN.on` | Bool | osc1 On, osc2 Off | none | no |
| `engine.wavetable.oscN.octave` | Int −3…+3 | 0 | none | no (discrete) |
| `engine.wavetable.oscN.semitone` | Int −12…+12 | 0 | none | no (discrete) |
| `engine.wavetable.oscN.fine` | Float −100…+100 cents | 0 | per-sample linear, 20 ms | per-voice, audio |
| `engine.wavetable.oscN.level` | Float 0–100 % | 80 % | per-sample linear, 10 ms | per-voice, audio |
| `engine.wavetable.oscN.pan` | Float −100…+100 % | 0 | block | per-voice, control |
| `engine.wavetable.oscN.position` | Float 0–100 % (of the table's frames) | 0 % | per-sample linear, 20 ms | per-voice, audio |
| `engine.wavetable.oscN.warp.mode` | Choice: Off, Bend, Sync, PWM, Mirror, FM | Off | none | no (final list) |
| `engine.wavetable.oscN.warp.amount` | Float 0–100 % | 0 % | per-sample linear, 20 ms | per-voice, audio |
| `engine.wavetable.oscN.unison.voices` | Int 1–8 | 1 | none | no (discrete) |
| `engine.wavetable.oscN.unison.detune` | Float 0–100 cents | 12 cents | block | per-voice, control |
| `engine.wavetable.oscN.unison.spread` | Float 0–100 % (stereo width) | 50 % | block | per-voice, control |
| `engine.wavetable.oscN.unison.blend` | Float 0–100 % (centre ↔ detuned lanes) | 50 % | block | per-voice, control |
| `engine.wavetable.oscN.phase.start` | Float 0–360° (degree formatter) | 0° | none (read at note start) | per-voice, control |
| `engine.wavetable.oscN.phase.random` | Float 0–100 % | 0 % | none (read at note start) | per-voice, control |

Sub oscillator:

| ID | Type and range | Default | Smoothing | Mod |
|---|---|---|---|---|
| `engine.wavetable.sub.on` | Bool | Off | none | no |
| `engine.wavetable.sub.octave` | Choice: −1, −2 | −1 | none | no |
| `engine.wavetable.sub.shape` | Choice: Sine, Triangle, Square | Sine | none | no |
| `engine.wavetable.sub.level` | Float 0–100 % | 50 % | per-sample linear, 10 ms | per-voice, audio |

The table each oscillator plays is an **asset reference in engine state**, not a parameter (Q6): it
is a file, and loading it is structural.

### 5.2 Granular engine: grain section (16 parameters)

| ID | Type and range | Default | Smoothing | Mod |
|---|---|---|---|---|
| `engine.granular.grain.position` | Float 0–100 % of the active region | 0 % | per-sample linear, 20 ms | per-voice, control (read at each grain's start) |
| `engine.granular.grain.spray` | Float 0–100 % of the active region | 5 % | block | per-voice, control |
| `engine.granular.grain.size` | Float 1–500 ms, Time mapping | 80 ms | block | per-voice, control |
| `engine.granular.grain.density` | Float 0.5–200 grains/s, Frequency mapping | 20 /s | block | per-voice, control |
| `engine.granular.grain.densitySync` | Bool | Off | none | no |
| `engine.granular.grain.densityDivision` | Choice: 1/1, 1/2, 1/4, 1/8, 1/16, 1/32, 1/2T, 1/4T, 1/8T, 1/16T, 1/32T, 1/2., 1/4., 1/8., 1/16. | 1/16 | none | no (final list) |
| `engine.granular.grain.pitch` | Float −48…+48 st | 0 | block | per-voice, control |
| `engine.granular.grain.pitchRandom` | Float 0–24 st | 0 | block | per-voice, control |
| `engine.granular.grain.panSpread` | Float 0–100 % | 30 % | block | per-voice, control |
| `engine.granular.grain.window` | Choice: Hann, Tukey, Trapezoid, Exponential | Hann | none | no (final list) |
| `engine.granular.grain.windowShape` | Float 0–100 % (Tukey taper, trapezoid ramp, exponential decay) | 50 % | block | per-voice, control. **Proposed, not requested** (Q12) |
| `engine.granular.grain.reverse` | Float 0–100 % (probability per grain) | 0 % | block | per-voice, control |
| `engine.granular.grain.freeze` | Bool | Off | none | no |
| `engine.granular.grain.scan` | Float −200…+200 % of real-time playhead speed | 0 % | block | per-voice, control. **Proposed, not requested** (Q8) |
| `engine.granular.grain.limit` | Int 1–64 grains per voice | 32 | none | no. **Proposed, not requested**: the CPU control the budget in §7 relies on |
| `engine.granular.grain.level` | Float 0–100 % | 80 % | per-sample linear, 10 ms | per-voice, audio |

### 5.3 Granular engine: chop and selection (14 parameters)

The user asked for Manual (pick one chop) and Modulated (scan with Chop Select) as two separate
modes. They are the same mechanism, a single `select.chop` value that you set by hand or modulate,
so they are one mode here. That leaves seven modes, and the list is final (C10).

| ID | Type and range | Default | Automatable | Mod |
|---|---|---|---|---|
| `engine.granular.chop.mode` | Choice: Off, Transient, Beat Grid, Equal, Silence | Off | no | no |
| `engine.granular.chop.sensitivity` | Float 0–100 % | 50 % | no (C6) | no (C6) |
| `engine.granular.chop.minLength` | Float 10–2 000 ms | 50 ms | no (C6) | no (C6) |
| `engine.granular.chop.gridDivision` | Choice: 1/4, 1/8, 1/16, 1/32 | 1/16 | no | no |
| `engine.granular.chop.swing` | Float 0–100 % (0 = straight, 100 = 2:1) | 0 % | no (C6) | no (C6) |
| `engine.granular.chop.equalCount` | Int 2–64 | 8 | no | no |
| `engine.granular.chop.silenceThreshold` | Float −80…−20 dB | −50 dB | no (C6) | no (C6) |
| `engine.granular.select.mode` | Choice: Chop Select, Keys, Sequential, Random, Round Robin, Velocity, Similarity | Chop Select | yes | no |
| `engine.granular.select.chop` | Float 0–100 % across the available chops, displayed "Chop 5 / 12" | 0 % | yes | per-voice, control |
| `engine.granular.select.rootKey` | Int 0–127 (note-name formatter) | 36 (C1) | yes | no |
| `engine.granular.select.advance` | Choice: Per Note, Per Grain | Per Note | yes | no (applies to Sequential, Random and Round Robin) |
| `engine.granular.select.noRepeat` | Bool | On | yes | no |
| `engine.granular.select.feature` | Choice: Brightness, Loudness, Pitch, Noisiness, Closest to Last | Brightness | yes | no |
| `engine.granular.select.target` | Float 0–100 % (0 = darkest/quietest/lowest/most tonal, 100 = the opposite) | 100 % | yes | per-voice, control |

Not parameters (engine state, C5): markers, per-chop gain, pitch, reverse, start/end fine-tune,
loop, weight, lock and exclude; the sample reference; detected tempo and key; import options; and
the editor's snap toggles and zoom.

### 5.4 Totals

The wavetable engine adds 39 parameters and the granular engine 35 (16 + 14 + 5 tail), **74 in
all**. ADR-002 forecasts 1 200–1 600 parameters for eight engines; these two add about 5 % to that.
None of the existing 6 parameters changes.

---

## 6. Connections to the shared systems

### 6.1 Mod matrix

- Destinations: every parameter marked as a destination in §4–§5, with the scope and rate given there.
  The matrix resolves per-voice versus global automatically (ARCHITECTURE §5.2).
- **New engine-native sources** (per-voice, declared in each descriptor):

  | Source ID (Q5) | Meaning | Range |
  |---|---|---|
  | `engine.wavetable.out.osc1Position` | Osc 1's position after modulation | 0–1 |
  | `engine.wavetable.out.osc2Position` | Osc 2's position after modulation | 0–1 |
  | `engine.granular.out.grainTrigger` | High for one control period at each grain onset | 0/1 |
  | `engine.granular.out.grainCount` | Active grains ÷ `grain.limit` | 0–1 |
  | `engine.granular.out.playhead` | The voice's playhead in the active region | 0–1 |
  | `engine.granular.out.chop` | Current chop index ÷ chop count | 0–1 |

- **Latency, stated up front.** ARCHITECTURE §3 delivers engine-native sources **one block late** to
  avoid a circular evaluation order. `grainTrigger` therefore arrives about 2.7 ms late at
  48 kHz / 128 samples. It suits clocking an S&H or an envelope, but it cannot shape the grain that
  fired it. Per-grain variation is done inside the engine (`pitchRandom`, `reverse`, `spray`), where
  there is no latency.
- MPE and per-voice modulation are designed (ARCHITECTURE §5–§6) but not built (Phase 3). Neither
  engine handles MPE itself: pressure, slide and bend reach them as per-voice sources like every
  other engine.

### 6.2 Effects chain

There is nothing engine-specific to connect: the FX rack sits after whichever engine is active
(ARCHITECTURE §7, §10). The granular engine reports a tail long enough for its longest grain
(≤ 500 ms) through the engine tail hook that `getTailLengthSeconds` will gain in Phase 6.

### 6.3 Presets and host state

The engine blob (ARCHITECTURE §9) carries the engine's own `stateVersion`:

```json
"wavetable": { "stateVersion": 1,
  "tables": [ { "source": "factory", "id": "ladder-sweep-01" },
              { "source": "user", "path": "Tables/Glass.wav", "sha256": "…", "name": "Glass" } ] }

"granular": { "stateVersion": 1,
  "sample": { "path": "Captures/2027-01-04 Dream80 pad.wav", "sha256": "…", "name": "…" },
  "detected": { "tempo": 92.0, "key": "F minor", "edited": true },
  "chops": [ { "start": 0, "end": 22050, "gain": 0.0, "pitch": 0.0, "reverse": false,
               "fineStart": 0, "fineEnd": 0, "loop": false, "weight": 1.0,
               "locked": false, "excluded": false } ] }
```

- **Existing presets and projects load unchanged.** They contain no blob for either engine, so the
  new parameters take their defaults and nothing existing moves. An older Relic that opens a newer
  preset whose active engine it does not know fails loudly with a message, as §9 already requires,
  and never half-loads.
- **Missing files.** Resolution follows §3.4. If a file cannot be found, the engine plays a
  documented neutral source: the built-in sine table for the wavetable engine, silence for the
  granular engine. The view shows an `AssetBanner` reading "Sample not found: Glass.wav —
  LOCATE…". LOCATE opens an asynchronous file chooser; there are no modal loops
  (`JUCE_MODAL_LOOPS_PERMITTED=0`). The reference is kept, so the next save does not silently drop
  it.
- **Captures** are written to `Captures/` in the library at the moment they are taken (C4), so a
  preset can always refer to them by path and hash. Audio is never embedded in host state, which
  keeps projects small.

---

## 7. CPU and memory budgets

### 7.1 CPU

The brief's budget covers one engine: ≤ 8 % of one Apple M1 core at 48 kHz, 128 samples, 2×
oversampling, full polyphony, 8 mod slots and 4 effects. ADR-013 applies: this container is Linux
x86_64, so the numbers reported per stage are **local-tier** numbers, labelled as such. The M1
figure stays `unverified` until it runs on Apple hardware.

Allocation within the 8 %: engine voices ≤ 5 %, and the mod matrix plus 4 effects ≤ 3 %.

| Engine | Voices | Default oversampling | Budget patch (what the 5 % covers) | Per-voice target | Stress patch (measured and reported, not budgeted) |
|---|---|---|---|---|---|
| Wavetable | 8 native, 32 Extended | 2× (aliasing headroom, §7.3) | 2 oscillators with 2 unison lanes each, sub on, Ladder 24 filter | ≤ 0.6 % | Unison 8 on both oscillators, warp FM on both |
| Granular | 8 native, 16 Extended | 1× (grains are linear playback; the filter's drive aliasing at 1× is already measured, −91 dB at drive 1) | Density 40 /s, size 100 ms (about 4 grains alive per voice), Ladder 24 filter | ≤ 0.6 % | `grain.limit` 64 on all 8 voices: 512 grains |

These are rough estimates, to be measured in stages 1 and 2. A wavetable lane costs about 3–5 ns per
sample scalar and about 1.5 ns with 4-lane SIMD, so the budget patch should fit with room to spare. A
grain costs about 5 ns per sample (Hermite stereo read, window, pan), so the stress patch is about
12 % on its own and **will exceed the budget**. That is why `grain.limit` exists (§5.2), and the
stress number will be reported as an exceedance, not hidden.

### 7.2 Memory

| Item | Size | Notes |
|---|---|---|
| One 256-frame table with mip levels | ≈ 7.6 MB | 2 MB of frames × ≈ 3.6 for the levels in §3.2. Smaller tables scale down linearly. |
| Wavetable engine instance, worst case | ≈ 15 MB | Two different 256-frame tables. Identical tables are shared between instances by content hash. |
| Granular sample cap | 60 s per sample (Q11) | Float at the session rate, plus pitch mips (×1.75): ≈ 40 MB stereo at 48 kHz, ≈ 81 MB at 96 kHz |
| Capture buffer | ≤ 16 s stereo, ≈ 6 MB at 48 kHz | Allocated on the message thread only when capture is armed |
| Grain pools | ≈ 6 KB per voice | 64 grains × about 96 bytes |
| Factory tables on disk | about 20 MB as 16-bit WAV | Installed content, not embedded in the binary (Q11). Sine, saw, square and triangle are built in code at start-up, so a preset never lacks a table. |

### 7.3 Aliasing criterion (needs your confirmation, Q10)

"Inaudible on a C7 saw sweep at 48 kHz" needs a number to be testable. Proposed, measured with the
existing harness (`tests/dsp/DspTestUtils.h`), which already reports alias suppression relative to
the fundamental:

- Unwarped saw table swept C1 → C7: the worst aliased partial is **≤ −90 dB relative to the
  fundamental** below 16 kHz at 2× oversampling, and ≤ −80 dB at 1×. Both numbers are reported.
- Warp modes are measured and reported per mode, with no "inaudible" claim until measured. Sync, FM
  and Mirror create content the mip choice can only reduce by biasing towards duller levels.

---

## 8. Factory tables

Original content, generated offline by `relic_table_gen` from Relic's own DSP, so it fits the suite's
sound:

- **From the Phase 2 library, available now.** These are single-cycle captures of the PolyBLEP saw,
  pulse and triangle run through each filter at stepped cutoff and resonance. Examples are "Ladder
  Sweep" (64 frames, cutoff from closed to open), "Snarl Scream" (Sallen-Key resonance sweep), "OTA
  Glide", "Morph LP→HP" (state-variable outputs crossfaded) and "PWM Walk".
- **From the vintage engines, as each one lands.** These are steady-state single cycles of each
  engine's voice at frame-exact pitch (f = sr / 2048), so every frame is periodic and needs no
  windowing. They cannot be made before those engines exist (Phases 4 and 8).
- Names are generic and descriptive and go through the trademark guard. The guard gains patterns for
  well-known wavetable and granular product names (Q3). Ambiguous everyday words are left out, since
  the guard matches substrings.

---

## 9. ADRs this needs (written only after approval)

| ADR | Decision |
|---|---|
| ADR-018 | GUI/plugin boundary (`ParameterAccess`, `AudioTap`, polling). Already pending from the GUI work. |
| ADR-019 | `relic_samples` core module. Allow `juce_audio_formats` and `juce_cryptography` in core (amends ADR-003), and allow `relic_gui_kit` to depend on its data types (amends ARCHITECTURE §2). |
| ADR-020 | Engine abstraction additions: `EngineCommand`, asset references in engine state, `ShellRoles`, and engine-view extension points (left panel, display page, overlay). These are designed into the Phase 4 `Engine`, not bolted on. |
| ADR-021 | Plugin-level output capture to the library (C4) |
| ADR-022 | Brief amendment: product scope extended beyond analog emulation (C1), if you approve it |

---

## 10. Build stages (after approval)

Each stage ends with a build on both GCC and clang (`ci-linux-asan`, `-Werror`), all tests,
clang-format and clang-tidy over `git ls-files`, the naming guard, and the manifest check. Every stage
that touches the plugin also runs pluginval at strictness 10 on the Linux VST3, and clap-validator
once available (RELIC-008). Each stage reports per-voice CPU against §7, then stops for review.

| Stage | Deliverable | Tests | Can start |
|---|---|---|---|
| 1. Wavetable DSP | `WavetableData`, `WavetableBuilder`, `WavetableOscillator`, `PhaseWarp`, `TableFile` (WAV and clm reading) in `relic_dsp`/`relic_samples`; first `relic_bench` entry | Harmonic content per mip level; DC removed; frame-sweep and mip-crossfade continuity (largest sample-to-sample step); C7 sweep aliasing against §7.3; per-warp-mode measurements; unison detune and spread; seeded phase randomness is deterministic; clm and multi-frame fixtures; RtGuard (no allocation in render); per-voice benchmark | **Now**, if C2 is approved |
| 2. Granular DSP | Grain pool, scheduler, windows, Hermite read with pitch mips; `relic_samples` loader, resampler, analysis, AutoChopper, ChopDocument/ChopMap | Window endpoints and normalisation; density accuracy over 10 s; tempo-synced onset placement; pitch accuracy (sine grains); reverse probability and spray bounds with a fixed seed; pool exhaustion with no allocation; largest step across a sample swap and a chop swap; onset, tempo and equal/grid/silence chopping on synthetic fixtures; zero-crossing snap; feature ordering (sine vs noise, dark vs bright); loader off the audio thread | **Now**, after stage 1 |
| 3. Parameters and mod wiring | Descriptors, parameter tables and manifest; engines registered; native sources; `SubtractiveTail`; `ShellRoles`; engine blobs and missing-file fallback; capture | Manifest test; state round-trip with and without assets; missing-file fallback; 1-block source latency; processor-level RT fuzz (RELIC-009); pluginval | **Blocked**: Phase 3 (matrix, allocator, MPE) and Phase 4 (`Engine` interface) |
| 4. GUI panels | Left panels, TABLE and SAMPLE display pages, chop editor overlay, library browser, asset banner, drag-and-drop, telemetry | Binding and gesture tests as for the shell; editor undo and redo; snapshot renders at every scale step; accessibility names | **Blocked**: Phase 5 engine-view host (partly built today) and stage 3 |
| 5. Factory tables and presets | `relic_table_gen` tables; ≥ 25 presets per engine (brief §9) | Every preset loads, round-trips byte-identically and renders non-silent audio; golden renders | **Blocked**: Phase 7 presets; tables from vintage engines also wait for Phases 4 and 8 |

The brief also requires `docs/DSP_NOTES/<Engine>.md` per engine, and CLAUDE.md requires
`docs/ADDING_AN_ENGINE.md` to exist before any engine is added. Both are written before stage 3.

---

## 11. GUI layout (1200 × 760, CBCB style)

Everything is drawn in code from the existing tokens: knobs, LEDs, plates, and glow strokes for live
data. Selecting an engine in MODEL swaps three areas. Everything else stays: header, LFO, VOICE,
FILTER and ENVELOPES (bound through `ShellRoles`), the mod matrix and the effects.

1. **Left panel**: the OSCILLATORS slot, 22–303 × 77–377 (281 × 300 base px).
2. **Centre display page**: a fourth tab after SCOPE, FFT and PHASE (TABLE or SAMPLE). It is drawn in
   the scope screen, 333–597 × 138–261 (264 × 123), or across the whole top row if you prefer (Q14).
3. **Overlay**: the centre frame, 312–888 × 85–567 (576 × 482), for the chop editor and the sample
   library. Opened from the left panel; ESC or CLOSE returns to the node graph.

### 11.1 Wavetable panel

The 281 × 300 slot cannot hold 2 × 15 controls at the shell's knob size, so it shows one oscillator
at a time (view-state page tabs, like the scope's tabs):

```
┌──────────── OSCILLATORS ────────────┐
│  [ OSC 1 ][ OSC 2 ][ SUB ]           │ page tabs (view state, not a parameter)
│  (●) TABLE [ Ladder Sweep 01    ▾ ]  │ LED = oscN.on; table chooser opens the library
│   OCT    SEMI    FINE   LEVEL   PAN  │ knob row 1
│   POS   [WARP ▾] AMOUNT  PHASE  RAND │ knob row 2: warp.mode is a small dropdown
│   UNI    DETUNE  SPREAD  BLEND       │ knob row 3: UNI is a stepped knob 1–8
└──────────────────────────────────────┘
SUB page: (●) ON · OCTAVE lever (−1/−2) · SHAPE lever (sine/tri/square) · LEVEL
```

TABLE display page: frames drawn as stacked, offset polylines receding upward, older frames dimmer.
The frame at each oscillator's position is drawn with the accent glow, with a playhead marker on the
stack's edge. With several voices sounding, the last-triggered voice's playhead is bright and the
others are faint ticks (telemetry, 30 Hz).

### 11.2 Granular panel

```
┌──────────── GRANULAR ───────────────┐
│  [ GRAIN ][ SOURCE ][ CHOPS ]        │
│ GRAIN:  POS  SPRAY  SIZE  DENSITY(●SYNC) │
│         PITCH  P.RAND  PAN  REVERSE      │
│         WINDOW [HANN|TUKEY|TRAP|EXP] SHAPE  (●) FREEZE  LIMIT │
│ SOURCE: [ sample name plate ] [BROWSE] [LOAD]                 │
│         CAPTURE (●) ARM  LENGTH  · rate, length, tempo, key   │
│ CHOPS:  MODE ▾  [RE-CHOP]  SELECT ▾  CHOP SELECT  ROOT        │
│         FEATURE ▾  TARGET  (●) NO REPEAT  ADVANCE ▾  [EDIT CHOPS] │
└──────────────────────────────────────┘
```

SAMPLE display page: the waveform (min/max columns), chop regions as alternating bands with their
numbers, and grains as glowing dots at their playback positions. A dot's size follows grain
amplitude and its brightness follows the window's phase, so a grain visibly blooms and fades. Grain
data arrives through telemetry: at most 128 dots per frame, newest first, lossy.

### 11.3 Chop editor overlay

```
┌ SAMPLE EDITOR ─ [TRANSIENT|BEAT|EQUAL|SILENCE] settings…  [RE-CHOP]  ↶ ↷  [CLOSE] ┐
│ SNAP (●)ZERO (●)TRANSIENT (●)GRID      TEMPO [ 92.0 ]  KEY [ F min ]   zoom −/+    │
│ ┌──────────────────────── waveform, numbered chop bands ──────────────────────┐  │
│ │ click adds a marker · drag moves · double-click or Delete removes           │  │
│ │ click inside a chop auditions it                                            │  │
│ └──────────────────────────────────────────────────────────────────────────────┘  │
│ ▕▔▔▔▔▔▔ scroll bar ▔▔▔▔▔▔▏                                                        │
│ CHOP 5:  GAIN  PITCH  (●)REV  START±  END±  (●)LOOP  WEIGHT  (●)LOCK  (●)EXCLUDE │
└───────────────────────────────────────────────────────────────────────────────────┘
```

- Every marker and per-chop edit is undoable (§3.4). Detected tempo and key are shown and editable.
- **Colour.** The CBCB palette is monochrome pink, and the brief requires colour-blind-safe coding
  that does not rely on hue alone. Chops therefore alternate between `accent`, `accentMid` and
  `accentDeep` bands, each carrying its number, with a hatch on every other band. There are no extra
  hues (Q13).
- Drag-and-drop of audio files onto the left panel, the SAMPLE page or the editor. The file loads off
  the audio thread with a progress indicator; the GUI never blocks.

---

## 12. Open questions

Each has a recommendation, which this plan assumes until you answer.

1. **Scope (C1).** Amend the brief so Relic can include non-emulation and sample-based engines? If
   so, are these v1 engines or post-v1? *Recommended: amend by ADR; post-v1, after Phase 8.*
2. **Order (C2).** Approve stages 1 and 2 now, before Phase 2 finishes and ahead of Phases 3–8? Or
   finish Phase 2 first (the diode ladder, ADAA, oversampling, envelopes and benchmarks remain)?
   *Recommended: finish Phase 2 first. Stage 1 depends on oversampling for its 2× measurement, and
   stage 2's filter tail on the remaining Phase 2 blocks.*
3. **Names (C8).** Engine IDs are permanent, because they appear in every parameter ID. *Recommended
   IDs: `wavetable` and `granular`, plain technical terms that keep automation lanes
   self-explanatory.* Display codenames per ADR-001. Candidates, none cleared: wavetable "Facet
   Scan", "Stratum", "Frameshift"; granular "Dustfall", "Grainfield", "Mica". A trademark search is
   needed before release, and I cannot do one from here.
4. **Core additions (§9).** Approve `relic_samples` in core with `juce_audio_formats` and
   `juce_cryptography`, and the engine-abstraction additions in ADR-020?
5. **Source ID convention.** ARCHITECTURE shows `engine.dream80.ribbon` but fixes no rule.
   *Recommended: `engine.<id>.out.<name>`*, so a source can never collide with a parameter ID.
6. **Tables as state, not parameters.** You cannot automate a table change from the host. *That is
   recommended, since a table change is a structural file load.*
7. **Envelope parameter namespace (C7).** Fixed in Phase 3 for every engine, with this plan following
   it. Anything you want to say now?
8. **Freeze semantics.** "Freeze" implies the source otherwise moves. *Recommended:* add
   `grain.scan` (playhead speed, default 0 so Position alone places grains). Freeze then holds the
   playhead, and on a live capture it also stops recording.
9. **MP3 import, and file access on macOS.** JUCE's MP3 decoder is an optional module with its own
   patent caveat in JUCE's documentation; the platform decoders on macOS and Windows avoid it.
   Separately, the AU is declared sandbox-safe, and a sandboxed AU can only read files the user has
   granted. *Recommended: WAV, AIFF and FLAC everywhere; MP3 through the platform decoders only; and
   a security-scoped bookmark per library folder on macOS. Verify the latter in CI (RELIC-007).*
10. **Aliasing threshold (§7.3).** −90 dB at 2× and −80 dB at 1× relative to the fundamental, below
    16 kHz?
11. **Sample-length cap and factory content.** A 60 s cap? Factory tables as installed content rather
    than embedded in the binary?
12. **Window Shape** (`grain.windowShape`). Not requested, but Tukey, Trapezoid and Exponential each
    need a shape value to mean anything. Keep it?
13. **Chop colours.** Shades of the accent plus numbers and hatching (§11.3), rather than a
    multi-hue palette that breaks the CBCB look?
14. **Display page size.** The TABLE and SAMPLE pages in the 264 × 123 scope screen, or across the
    whole top row (551 × 184, hiding the FILTER display while selected)? *Recommended: the whole top
    row, since 123 px is tight for a stacked table.*
15. **Two kinds of unison (C9).** Keep both?
16. **Granular playback of whole chops.** The Keys mode reads like a drum-pad sampler. Should a key
    play its chop as grains (as specified), or should there also be a one-shot mode that plays the
    chop straight through? *Recommended: grains only now; a one-shot mode would be a new parameter
    later, since choice lists are final.*
17. **Wavetables from samples.** Raw consecutive 2048-sample windows from a chop (simple,
    predictable), or pitch-synchronous single cycles (cleaner tables, needs reliable pitch
    detection)? *Recommended: raw windows first, pitch-synchronous later.*
18. **Key detection.** It is the least reliable analysis here. Ship it as a shown, editable
    suggestion as requested, or defer it? *Recommended: ship it, labelled "detected".*
