# Relic — Architecture

Status: **Phase 1 design**. This file is the source of truth for module boundaries, threading and data
flow. If code and this file disagree, either the code is wrong or this file needs an update plus an ADR in
`DECISIONS.md`.

Companions: `ROADMAP.md` (what, when, what's deferred) · `DECISIONS.md` (why) · `../CLAUDE.md` (working
rules) · `PROJECT_BRIEF.md` (the original brief).

---

## 1. System at a glance

```
                     ┌──────────────────────── source/plugin (juce::AudioProcessor) ───────────────────────┐
 Host ─ MIDI/MPE ──▶ │ MidiRouter ─▶ VoiceAllocator ─▶ ActiveEngine (1 of N, from EngineFactory)           │
      ─ audio in ──▶ │  (sidechain)        │                   │ renderVoices(ModulationContext&, out)      │
      ─ params ────▶ │ ParameterRegistry ──┼──▶ ModMatrix ─────┘   reads global + per-voice mod buffers     │
                     │   (atomics)         │        ▲                                                       │
                     │                     │        └── ModSources: env ×3, LFO ×4, MSEG ×2, seq, Lorenz,   │
                     │                     │            macros ×8, MPE, MIDI CC, transport, FX-exported     │
                     │                     ▼                                                                │
                     │              FxRack (8 slots, serial + optional A|B parallel) ─▶ OutputStage ─▶ Host  │
                     │                                                                                      │
                     │  StateStore ◀──▶ PresetManager (JSON + migration)    UndoManager / A-B (msg thread)   │
                     └─────────────▲───────────────────────────────────────────────────┬────────────────────┘
                                   │ atomics + SPSC FIFOs only                         │ telemetry FIFO
                     ┌─────────────┴──────────── source/gui (Editor, message thread) ──▼────────────────────┐
                     │ Shell: HeaderBar · EngineView (per engine) · BottomDock (tabs) · MacroStrip          │
                     └──────────────────────────────────────────────────────────────────────────────────────┘
```

One binary, one active engine at a time (ADR-004). Everything except an engine's voice DSP and its engine
view is shared and engine-agnostic.

---

## 2. Module boundaries

Dependencies point **downward only**. Each module is its own static library target; CMake links only what is
listed. A link that is not in this table is a bug.

| Target | Path | May depend on | Must NOT depend on |
|---|---|---|---|
| `relic_util` | `source/core/util` | `juce_core`, `juce_audio_basics` | anything else in-repo |
| `relic_dsp` | `source/core/dsp` | `relic_util`, `juce_dsp`, `xsimd` | params, modulation, engines, GUI |
| `relic_params` | `source/core/params` | `relic_util` | JUCE processor/GUI, engines |
| `relic_modulation` | `source/core/modulation` | `relic_util`, `relic_dsp`, `relic_params` | engines, fx, GUI |
| `relic_voice` | `source/core/voice` | `relic_util`, `relic_modulation` | engines, GUI |
| `relic_fx` | `source/core/fx` | `relic_dsp`, `relic_modulation`, `relic_params` | engines, GUI |
| `relic_presets` | `source/core/presets` | `relic_params`, `juce_core` | engines (engine state is an opaque blob + ID) |
| `relic_engine_base` | `source/engines/EngineBase` | all of `core/*` | concrete engines, GUI |
| `relic_engine_<id>` | `source/engines/<Id>` | `relic_engine_base` + core | other engines, GUI |
| `relic_gui_kit` | `source/gui/{theme,components,panels}` | `juce_gui_*`, `relic_params`, modulation **descriptors** | concrete engines, DSP internals |
| `relic_view_<id>` | `source/gui/engine_views/<Id>` | `relic_gui_kit` + that engine's descriptor header | engine DSP implementation |
| `Relic` | `source/plugin` | everything; engines/views via `relic_link_engines` (ADR-025) | — |

Hard rules:

- **No JUCE GUI in `core/`.** `juce_dsp` and `juce_audio_basics` are allowed there (ADR-003).
- Engines register through `registerAllEngines()`, which CMake generates from `source/engines/engines.cmake`
  (`relic_add_engine` per engine): each engine's `.cpp` has one `RELIC_REGISTER_ENGINE` line. ADR-025 replaced
  the original whole-archive self-registration, which duplicated JUCE module objects at link time.
- A GUI engine view may include its engine's *descriptor* header (param IDs, ranges, metadata) and nothing else.
  It never includes the engine's DSP headers.

---

## 3. The Engine abstraction

```cpp
namespace relic {

struct EngineDescriptor {                 // static; built at namespace scope, no runtime allocation
    std::string_view id;                  // "dream80" — stable forever; appears in param IDs and presets
    std::string_view displayName;         // "Dream80" — shown in UI
    std::string_view inspiredBy;          // internal docs only; never rendered in the product UI
    int  nativeVoices;                    // 8 for Dream80
    int  maxVoices;                       // Extended ceiling (32 typical; PS-33 wants 48)
    int  stateVersion;                    // engine-local, for engine-blob migration
    std::span<const ParamSpec>     params;       // engine.<id>.* — consumed by ParameterRegistry
    std::span<const ModSourceSpec> modSources;   // engine-native sources (ribbon, joystick X/Y, ...)
    std::span<const ModDestSpec>   modDests;     // which params modulate, and at which scope/rate
    OversamplingCaps               oversampling; // allowed factors + default
};

class Engine {
public:
    virtual ~Engine() = default;
    virtual const EngineDescriptor& describe() const noexcept = 0;

    // ---- Non-RT (message or worker thread). May allocate. ----
    virtual void prepare (const PrepareSpec&) = 0;   // sampleRate, maxBlock, osFactor, maxVoices, unitSeed
    virtual void reset() noexcept = 0;
    virtual EngineState getState() const = 0;        // non-parameter state only: pin matrix, seq pattern, ...
    virtual void setState (const EngineState&) = 0;  // carries stateVersion; migrates or rejects

    // ---- RT (audio thread). See CLAUDE.md §"Rules of the audio thread". ----
    virtual void startVoice   (VoiceSlot, const NoteOnEvent&) noexcept = 0;
    virtual void releaseVoice (VoiceSlot, const NoteOffEvent&) noexcept = 0;
    virtual void killVoice    (VoiceSlot) noexcept = 0;             // steal: short fade, then free
    virtual void updateVoiceExpression (VoiceSlot, const NoteExpression&) noexcept = 0;
    virtual void renderVoices (const ModulationContext&, VoiceRenderList, AudioBlock out) noexcept = 0;
    virtual VoiceActivity voiceActivity (VoiceSlot) const noexcept = 0;  // steal-quietest + auto-free

    // Optional engine-wide, non-per-voice stage (VCS3 spring tank, ARP sequencer clock, ...).
    virtual void processGlobal (const ModulationContext&, AudioBlock) noexcept {}
};
} // namespace relic
```

Refinements versus the brief's sketch, and why:

- **Engines never see notes.** The shared `VoiceAllocator` owns note→voice mapping (poly / mono / legato /
  unison; steal oldest / quietest / same-note) and calls `startVoice` / `releaseVoice` / `killVoice`.
  Engines only ever deal in voice slots. This is what keeps allocation policy out of eight engine
  implementations.
- **Modulation arrives pre-computed.** `ModulationContext` hands the engine read-only spans:
  `param(idx)` (smoothed base value), `globalMod(destIdx)` and `voiceMod(slot, destIdx)` — each a
  block-length buffer (audio rate) or a value + ramp (control rate). Engines never query the matrix,
  so rate decisions and meta-modulation stay in one place.
- **Compile-time param indices.** Each engine's `ParamSpec` table has a matching `enum class` so
  `ctx.param (Dream80Param::Layer1Cutoff)` is an array index, not a string lookup.
- **Engine-native sources are written back, one block late.** An engine writes its native sources
  (`ctx.writeSource (id, buffer)`); the matrix consumes them on the *next* block. This is a deliberate
  1-block latency to avoid a circular evaluation order between engine and matrix. Documented and tested.
- **Registration** is two lines total for a new engine:
  ```cpp
  RELIC_REGISTER_ENGINE (Dream80Engine);               // in Dream80Engine.cpp
  RELIC_REGISTER_ENGINE_VIEW ("matrixvc", MatrixVCView); // in MatrixVCView.cpp (ADR-034)
  ```
  plus `relic_add_engine (Dream80)` in `source/engines/engines.cmake` — the brief's "one registration line".

---

## 4. Parameters

### 4.1 ID scheme — stable forever

| Namespace | Examples | Notes |
|---|---|---|
| `global.*` | `global.master`, `global.age`, `global.unit`, `global.voiceMode`, `global.extendedVoices` | engine-agnostic |
| `engine.<id>.*` | `engine.dream80.layer1.vcf.cutoff` | union over all registered engines (ADR-002) |
| `mod.slot<NN>.*` | `mod.slot07.amount`, `mod.slot07.bypass` | only continuous/automatable fields are host params |
| `fx.slot<N>.*` | `fx.slot3.mix`, `fx.slot3.bypass`, `fx.slot3.p05` | 16 generic params per slot (ADR-007) |
| `macro.<N>` | `macro.1` … `macro.8` | 1-based in IDs and UI |

Append-only. Never renamed, reordered, reused, or retyped after a release. `ParameterRegistry` asserts at
startup that the live registry still matches the checked-in snapshot `resources/param_manifest.json`; a CI
test fails the build if a released ID vanishes or changes range/type. Intentional changes go through
`source/core/params/migrations.cpp` with a table entry.

Slot indices are zero-padded (`slot07`) so lexical and numeric order agree — small thing, but it keeps
manifests and diffs readable.

### 4.2 ParamSpec contents

Stable ID · display name · range (min/max/interval) · skew (or a named mapping: `Frequency`, `Time`,
`Decibels`, `Linear`) · default · unit · formatter + parser pair · smoothing time (ms) and mode (per-sample
linear / per-sample geometric / per-sample one-pole / per-block / none) · `isModDestination` · `modScope`
(global | per-voice) · `modRate` (control | audio) · `automatable`.

### 4.3 Runtime path

- Host and GUI write JUCE parameter objects. The registry builds, once, a flat
  `std::vector<std::atomic<float>*>` that never resizes afterwards.
- Per block the processor snapshots **only** the active engine's params plus the shared sections into a
  preallocated `ParamFrame`, then feeds smoothers. Inactive engines' parameters cost nothing per block.
- Automation aimed at an inactive engine is accepted and stored; it simply does not sound until that engine
  is selected.

---

## 5. Modulation system

### 5.1 Sources

`ModSourceRegistry`, each source with a stable ID and a scope:

- **Per-voice** — `env.1..3` (ADSR / DAHDSR, curve controls), `lfo.v1`, `lfo.v2`, `vel`, `relVel`,
  `keyTrack`, `mpe.pressure`, `mpe.slide`, `mpe.bend`, `noteRandom`, `voiceIndex`, `unisonSpread`.
- **Global** — `lfo.g1`, `lfo.g2`, `macro.1..8`, `modWheel`, `pitchBend`, `chAftertouch`,
  `midi.cc<N>` (MIDI-learn), `transport.ramp`, `sidechain.env`, `lorenz.x/y/z`, `mseg.1`, `mseg.2`,
  `seq.1`, plus FX-exported sources (`fx.slot<N>.gr`, `fx.slot<N>.env`).
- **Engine-native** — declared by the `EngineDescriptor` (`engine.dream80.ribbon`,
  `engine.matrixvc.joyX` …).

MSEGs and the step sequencer are global by default, with a per-voice "retrigger per note" mode that promotes
them to per-voice evaluation.

### 5.2 Matrix

32 slots: source · via · destination · amount (bipolar) · curve (lin / exp / log / S / step-quantize) ·
lag (ms) · polarity (uni | bi) · clamp min/max · bypass.

**Compilation — message thread.** Any routing change rebuilds an immutable `ModPlan`:

1. Resolve source / via / destination to indices. Slot scope = per-voice if source **or** via is per-voice,
   else global.
2. Build the dependency graph. Edges include meta-modulation (`mod.slotN.amount` as a destination makes
   slot N depend on the modulating slot) and source-parameter modulation (modulating an LFO's rate makes
   that LFO depend on the slot driving it).
3. Topological sort (Kahn). A routing that would close a cycle is **rejected at creation time** with a
   human-readable reason for the GUI. A cycle arriving from an old or hand-edited preset gets the offending
   slots disabled and flagged rather than silently mis-evaluated.
4. Choose a rate per destination: audio rate if the destination is flagged `audio` (pitch, FM index, cutoff,
   amp) or the source is audio-rate; otherwise control rate at `global.modDivisor` (default 32 samples) with
   linear interpolation to sample rate.
5. Emit a flat, branch-light evaluation list (no virtual calls, no pointer chasing per sample).

**Publication.** The finished plan is published by an atomic pointer swap. The audio thread hands the
retired plan to a `ReleasePool` over an SPSC FIFO; the message thread frees it. No allocation or
deallocation on the audio thread.

**Evaluation — audio thread, once per block:**

1. Tick global sources → global source buffers.
2. Evaluate global slots in topological order → `globalMod[dest]` (contributions summed).
3. Per active voice: tick per-voice sources → evaluate per-voice slots → `voiceMod[slot][dest]`.
4. Engine renders; FX rack reads `globalMod` for FX destinations.

A per-voice source routed to a global-only destination (an FX parameter, say) follows the most recently
triggered voice. That is the conventional behaviour in comparable synths; it is documented in the UI tooltip
rather than silently dropped.

Modulation is **non-destructive**: host parameter values never move. The GUI learns modulated values from
the telemetry FIFO (§8), not by reading DSP state.

### 5.3 Buffer layout

Mod buffers are allocated in `prepare()` for `maxVoices × perVoiceDests × maxBlock`, structure-of-arrays,
64-byte aligned. Only destinations the current plan actually targets are written; every untargeted
destination reads a single shared zero buffer, so an empty matrix costs almost nothing.

---

## 6. Voices and SIMD

- `MidiRouter` (`source/core/voice`, built): raw MIDI 1.0 in; note events and per-note expression out,
  through a `NoteSink`, keyed by a router-assigned note id. It owns pedals, RPN 0, MPE zones (lower/upper,
  configured by MCM), and per-note bend, pressure and slide, with channel-wide expression for non-MPE input.
  It also owns the global MIDI sources. Settings are `global.mpe`, `global.bendRange` and
  `global.mpeBendRange`. See ADR-019.
- `VoiceAllocator` (Phase 3): the `NoteSink`. A fixed pool sized `maxVoices`. Modes poly / mono / legato /
  unison (1–8 voices per note with detune and stereo spread). Steal policies oldest / quietest / same-note
  (same note *id*: in MPE one note number can sound on several channels). A stolen voice gets a 2–5 ms fade
  before reuse — no clicks.
- Engines process voices in **lanes of 4** (`xsimd::batch<float, 4>` → SSE2 / NEON; wider lanes later if
  benchmarks justify them) where topology allows. Voice state is SoA per lane. An engine with heavy
  per-voice branching may run scalar; the benchmark decides, not taste (ADR-008).
- **Analog variance.** Each voice gets `ComponentTolerances` derived from
  `hash (global.unit, engineId, voiceIndex)` and scaled by `global.age`. All randomness comes from a seeded
  `relic::Rng` (xoshiro128+) — never `std::rand`, never time-seeded — so offline renders are bit-reproducible
  and golden-file tests are meaningful.

---

## 7. Signal flow and oversampling

```
voices (OS rate) ─▶ voice sum ─▶ engine global stage (OS rate) ─▶ downsample ─▶ FX rack (host rate;
                                                                                FX oversample internally) ─▶ out
```

- Factor 1× / 2× / 4× / 8× per engine. Live mode uses polyphase IIR (minimum latency, 0 reported);
  HQ/offline mode uses linear-phase FIR with its latency reported to the host, switched only when the
  transport is stopped or for offline render.
- `relic::dsp::Oversampler` (ADR-020) is built for one use. **Source**: voices render straight into
  a high-rate block and it only downsamples. **Effect**: it upsamples, the effect processes, and it
  downsamples. The two paths have different delays, and HQ reports the exact delay of the path in
  use, padded to a whole number of host samples.
- Factor changes are click-free: build and `prepare()` the new chain off-thread, then the audio thread
  crossfades old → new over 20 ms and retires the old chain through the `ReleasePool`.
- Saturators and folders use first-order ADAA (second-order where measurement justifies the cost), which is
  what lets the default factor stay at 2×.

---

## 8. Threading model

| Thread | Owns | Reaches audio state via |
|---|---|---|
| **Audio** (host callback) | voices, DSP state, active `ModPlan`, active engine, FX chain | — |
| **Message** (JUCE) | GUI, `UndoManager`, A/B snapshots, `ModMatrixCompiler`, preset browser | parameter atomics, `CommandFifo` (SPSC GUI→audio), `TelemetryFifo` (SPSC audio→GUI), atomic pointer swaps |
| **Worker** (`juce::ThreadPool`, 1 thread) | preset decode, engine construction + `prepare()`, oversampler and FX unit construction | builds objects, hands them to the message thread to publish |
| **Host non-RT** (`get/setStateInformation`) | state serialize / deserialize | same publish path as presets |

**Swap protocol** (preset load, engine switch, FX slot type change, oversampling change):

1. Build and `prepare()` the new object off the audio thread.
2. Push `SwapCommand{ptr}` into `CommandFifo`.
3. Audio thread pops at block start, crossfades (engine switch: 30 ms out / reset / in), swaps pointers.
4. Audio thread pushes the retired pointer to `ReleaseFifo`; the message thread deletes it.

**Telemetry** (audio → GUI, lossy, 30–60 Hz): output and per-slot meters, CPU load, scope and analyzer
blocks, modulated values for *visible* controls only, active voice count. Lossy by design — a full FIFO
drops frames rather than blocking the audio thread.

---

## 9. State, presets, undo

- **Plugin state**: `{ schemaVersion, global params, activeEngineId, non-default param values for every
  engine, engine-local blobs keyed by engineId (+ stateVersion), 32 mod slots, FX rack (order, types,
  params, routing), macros (value + user name), MIDI-learn map, UI state (size, theme, dock tab) }`.
- **Host state** is that JSON, compact, inside a binary wrapper (magic + version + zlib).
- **Presets** are the same JSON minus UI state, plus metadata (name, author, engine, tags, description).
  The favourite flag lives in a user-side database, so factory preset files stay byte-identical and
  read-only.
- **Migration**: chained `schemaVersion` N → N+1 functions for the envelope; engine-local blobs migrate via
  the engine's own `stateVersion`. Loading a preset from an unknown *newer* version fails loudly with a
  message, never half-loads.
- **Undo**: every user mutation is a `RelicAction : juce::UndoableAction` — parameter gestures (coalesced per
  gesture), mod slot create/delete/edit, FX reorder and type change, pin-matrix edits, preset load.
- **A/B**: two full state snapshots; switching is an ordinary (undoable) state load.

---

## 10. FX rack

- 8 slots, each `{ effectTypeId, bypass, mix, p01..p16 }`. Routing is serial, or a split: slots `1..k`
  serial, then chain A ∥ chain B with a crossfade, then the remainder serial.
- Effects self-register exactly as engines do (`RELIC_REGISTER_EFFECT`). An `EffectDescriptor` maps its named
  parameters onto the 16 generic slot params and declares any mod sources it exports (`gr`, `env`).
- Reorder and type change go through the §8 swap protocol with a short per-slot crossfade.
- The rack runs at host rate; individual effects oversample internally where their nonlinearities need it.
- It sits after the engine's downsampler and before the master gain. Each slot owns its dry path and
  blends the effect's 100 %-wet output by mix, with bypass as a mix of zero; mix, bypass and type
  changes all ramp per sample over 10 ms. Every slot starts bypassed, and which effect a slot holds
  is saved state (an `fx` section), not a parameter (ADR-027).

---

## 11. GUI architecture

- `gui/theme` — `Tokens` (colour roles, type scale, spacing, radii, shadow, motion) in a Dark and a Light
  set. `RelicLookAndFeel` reads tokens only; no literal colours or sizes in components. Engine views add an
  `AccentPalette` overlay.
- `gui/components` — `RelicKnob`, `RelicSlider`, `ModRing`, `SourceHandle`, `ValuePopup`, `EnvelopeEditor`,
  `MsegEditor`, `LfoShapeEditor`, `FilterResponse`, `Scope`, `Analyzer`, `PinMatrix`, `TagChip`. Every
  control binds through a `ParamBinding` that handles host gesture begin/end and undo, so correct behaviour
  is the default rather than per-control discipline.
- `gui/panels` — `HeaderBar`, `MacroStrip`, `BottomDock` (ModMatrix · Modulators · FxRack · Macros ·
  Keyboard/MPE), `PresetBrowser`, `SettingsPanel`.
- `gui/engine_views/<Id>` — built only from the kit, self-registered by engine ID (ADR-034). A view
  takes some of the canvas regions (left column, filter display, right column) and may bring an
  engine page; MainView shows it while its engine is selected. Dream80's panels are still the
  built-in default for an engine with no view (RELIC-047).
- The kit never sees the processor. It reads and writes parameters through `gui::ParameterAccess`,
  pulls display audio through `gui::AudioTap`, and selects engines and edits their pins through
  `gui::EngineAccess`; the plugin implements each (ADR-018, ADR-034).
- Base size 1200 × 760 logical px (aspect 30:19). Scale 75–200 % in steps plus free drag at fixed aspect,
  applied as a root `AffineTransform`; size persisted per user in a settings file.
- Repaint discipline: static layers cached per scale, one 60 Hz `juce::Timer` (ADR-018; not a
  `VBlankAttachment`, which would follow the monitor's refresh rate) repainting only dirty
  components, meters throttled to 30 Hz, analyzer FFT on the message thread from a lock-free FIFO. Software
  renderer by default; OpenGL only where profiling shows a win (ADR-009).

---

## 12. Testing and tooling

- `tests/unit`, `tests/dsp` (Catch2 v3) — one file per DSP block. Measurements use a shared
  `relic::test::Analysis` helper: FFT, THD, aliasing energy in fold-back bins, DC offset, pitch estimation.
- `tests/regression` — headless `relic_render` CLI links the processor without the editor and renders
  MIDI + preset + seed to WAV, compared against `tests/regression/golden/*.wav` within tolerance.
  `--update-golden` is the only path that rewrites them, and it is never run as part of a normal build.
- `tests/benchmarks` — Catch2 benchmarks plus a `relic_bench` CLI reporting % of one core at a given
  sample rate / block / OS factor; feeds `PERFORMANCE.md`.
- `relic_fuzz` — random automation + MIDI across block sizes 1–4096 (including odd sizes) and 44.1–192 kHz,
  asserting no NaN/inf, no clicks above threshold, no RT-safety violations.
- **RT-safety sanitizer** — debug and test builds install `RtGuard`: a thread-local "inside audio callback"
  flag, with global `operator new` / `delete` and lock wrappers that assert when the flag is set.
- **CI** — GitHub Actions matrix: macOS (universal), Windows x64, Linux x64 → configure, build, ctest,
  pluginval strictness 10 on VST3/AU, clap-validator on CLAP, upload artifacts. Extra Linux jobs:
  ASan+UBSan, clang-tidy, format check.

Verification reachable from this development container is Linux-only; macOS/AU and Windows coverage comes
from CI, and the M1 performance figure in the brief can only be confirmed on Apple hardware (ADR-013).
