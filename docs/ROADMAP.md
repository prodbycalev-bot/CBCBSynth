# Relic — Roadmap

Legend: `[ ]` not started · `[~]` in progress · `[x]` done and verified · `[!]` blocked / deferred (see
§Deferred).

Each phase ends with: build green on all CI platforms, tests green, pluginval 10 green, docs updated, a
commit, and a short written status (done / measured numbers / known issues / next).

Current position: **Phase 7 (presets) has its format, library, browser and the Dream80 bank;
Phase 6 is partly done.** Phases run in the user's chosen order
(a playable build first): Phase 2 (the DSP library) is complete; Dream80 plays in all formats with
the mod matrix wired through it and editable from the editor (ADR-025, ADR-026); Phase 6 has the
8-slot rack with its 144 host parameters, the swap protocol, saved slot types, and three units (BBD
chorus, tape delay, plate) driven by the editor's CHORUS, DELAY and REVERB panels (ADR-027), plus
the other twelve units of the brief, the last four with ADR-029's note-on context, and the panels'
type menus and SYNC (ADR-030). Still open: the parallel split
and reorder (RELIC-037 to RELIC-039). The brief's budget case
(8 voices, 8 mod slots, 4 effects, 2x) is now about 92 % of the budget on both the local tier and
the macOS runner, down from 103 % and 101 % (RELIC-033, closed). Phase 7 has the preset format
and library, the header's preset controls and browser, and 25 Dream80 factory presets embedded in
the plugin (ADR-028); randomize, A/B and undo of a load are open (RELIC-040 to RELIC-042). 474 tests pass in the GCC, clang ASan+UBSan and release builds, warning-free, clang-format
and clang-tidy clean. CI on push is macOS-only: the universal build, all tests, pluginval 10 (VST3
and AU), `auval -strict`, clap-validator and the benchmark. Linux, Windows and the lint jobs run on
manual dispatch; Windows needs RELIC-020 first.

---

## Phase 1 — Foundation

*Exit: an empty plugin passes pluginval strictness 10 on macOS, Windows and Linux in CI.*

### 1a. Planning docs
- [x] `docs/ARCHITECTURE.md` — system design, module boundaries, threading, data flow
- [x] `docs/ROADMAP.md` — this file
- [x] `docs/DECISIONS.md` — ADR-001 … ADR-015
- [x] `CLAUDE.md` — conventions, build commands, rules of the audio thread
- [x] `docs/PROJECT_BRIEF.md` — the brief, kept in-repo for future sessions

### 1b. Build system
- [x] `CMakeLists.txt` root: C++20, project version from `cmake/Version.cmake`
- [x] `cmake/CPM.cmake` vendored (v0.43.2); exact pins in `cmake/Dependencies.cmake` — JUCE
      8.0.18-security, Catch2 v3.16.1, xsimd 14.3.0, clap-juce-extensions 0.26.0; melatonin
      blur/inspector pinned but gated behind `RELIC_WITH_GUI_TOOLING` until Phase 5
- [x] `juce_add_plugin` targets: VST3, AU (macOS), Standalone; CLAP via `clap_juce_extensions_plugin`
- [x] AAX-ready structure: target stanza present, guarded off, documented (no SDK committed)
- [x] Per-module static library targets as `ARCHITECTURE.md` §2 lists — `relic_util`,
      `relic_params`, `relic_presets`; helper `relic_add_module` enforces the dependency rules
- [x] `.gitattributes` — eol=lf, binary markers so no text filter touches a byte-compared file
- [x] Warning policy: `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion`
      (+ `-Wfloat-equal` on non-test targets), `-Werror` in CI only
- [x] `.clang-format`, `.clang-tidy`, `.gitignore`
- [x] `cmake --preset` set: `dev-debug`, `dev-release`, `ci-release`, `ci-linux-asan`
- [x] `scripts/setup-linux.sh` — the X11/ALSA/freetype packages JUCE's configure step needs

### 1c. Plugin shell
- [x] `RelicProcessor` : `juce::AudioProcessor` — buses (stereo out + optional sidechain in), no DSP yet
- [x] `RelicEditor` — placeholder, correct resize constraints (ADR-015 geometry)
- [x] `get/setStateInformation` round-trip through `StateStore` (schema v1, params only), with 9
      tests. These found a real bug: `writeToBlock` truncated its payload to the 8-byte header, and
      pluginval's own state test passed over it both before and after the fix
- [x] `HostParameter` — the only class aware of JUCE parameter types; its `NormalisableRange`
      delegates to `ParamRange` so "normalised" has one definition
- [x] Standalone app launches and stays up (verified headless under Xvfb)

### 1d. Parameters
- [x] `ParamSpec`, `ParamRange` (linear / centred-skew / integral), formatter + parser pairs
- [x] `ParameterRegistry`: validated build order, flat atomic table, sorted id index, non-movable
- [x] `ValueSmoother` (linear ramp, one-pole exponential, block, none) and `ParamFrame` subset
      snapshot, so inactive engines' parameters cost nothing per block
- [x] Global params: `global.master`, `global.age`, `global.unit`, `global.voiceMode`,
      `global.extendedVoices`, `global.modDivisor`
- [x] `resources/param_manifest.json` snapshot, `relic_param_manifest` generator,
      `scripts/update_param_manifest.sh`, and a test comparing the two byte-for-byte
- [x] `Migrations.cpp`: `StateValues`, migration chain, refusal of future versions and reporting of
      chain gaps, with tests (table is empty at schema v1 — the plumbing is live, not stubbed)

### 1e. RT-safety tooling
- [x] `RtGuard`: thread-local audio-thread depth, `Scope`, `ScopedBypass`, violation counter
- [x] Debug/test global `operator new` / `delete` replacements that report under the flag
- [x] `RtMutex` / `ScopedRtLock` that report on a lock taken from the audio thread
- [x] `relic_util` primitives: `SpscFifo`, `ReleasePool`, `Denormals`, `RtLog`, `Rng` (xoshiro128+)
- [x] Unit tests: 23 tests passing — FIFO under concurrent load, `ReleasePool` no-leak-when-full,
      RNG known-answer vectors, `RtGuard` fires on a deliberate violation and stays silent otherwise
- [x] `Scope` marker installed in `processBlock`

### 1f. CI
- [x] `.github/workflows/ci.yml` matrix: macOS universal, Windows x64, Linux x64
- [x] Steps: configure, build, ctest, pluginval 10 (VST3/AU), clap-validator (CLAP), upload artifacts
- [x] Linux extra jobs: ASan+UBSan, clang-tidy, clang-format check
- [x] Caches for CPM downloads
- [x] Two gates the brief implies but did not list: parameter-manifest drift, and the ADR-001
      trademark grep (`scripts/check_naming.sh`)
- [x] `scripts/validate.sh` — the validator runner, shared by CI and local use, which exits
      non-zero if no validator ran at all rather than reporting a pass
- [!] **Never executed.** Written against the documented runner images and verified only as far as
      Linux allows. The macOS and Windows legs, the AU format and the clap-validator step are
      unverified until this is pushed to GitHub and Actions runs. Build-tree caching was left out
      deliberately: a stale CMake tree across a dependency bump is a worse failure than a slow job

---

## Phase 2 — Core DSP library

- [x] `Rng` (xoshiro128+), `AgeModel` (tolerance / drift / noise / crosstalk scaling)
- [x] Measurement harness (`tests/dsp/DspTestUtils.h`), validated against known-good and known-bad
      signals before being trusted on real DSP; numbers in `docs/DSP_MEASUREMENTS.md`
- [x] Oscillators: PolyBLEP saw/pulse, PolyBLAMP triangle, sine, PWM, through-zero FM
- [x] Oscillators: hard sync and reversing soft sync, each band-limited at the sync event with its own
      PolyBLEP/PolyBLAMP placed between samples; 25 to 78 dB less aliasing than a naive sync
- [ ] Optional minBLEP path behind a compile/runtime switch; measured against PolyBLEP (RELIC-010)
- [x] Drift model: each oscillator's own slow wander plus a shared temperature-style wander, on top of
      AgeModel's per-voice tuning tolerance; bounded, seeded per unit, identical at any block size (ADR-023)
- [x] Filters (ZDF/TPT): transistor ladder 4-pole with per-stage tanh — in-sample feedback solve,
      self-oscillation tracking the cutoff within 0.41 cents
- [x] Filters (ZDF/TPT): state-variable 12 dB — all outputs per evaluation, both bandpass
      conventions, corner gain matching Q to a thousandth of a dB
- [x] Filters (ZDF/TPT): OTA cascade (two/four pole, separate feedback limiter)
- [x] Filters (ZDF/TPT): Sallen-Key (K = 3 threshold, gain-up passband, clipper in the bootstrap path)
- [x] Filters (ZDF/TPT): diode ladder — coupled stages, tanh per coupling, 4-D Newton solve; matches its
      analog prototype to 0.016 dB; cutoff is the self-oscillation frequency (ADR-024)
- [~] Self-oscillation correct where the original self-oscillated; pitch tracking test for each
      (done for the transistor ladder)
- [~] Nonlinearities: ADAA 1st order (tanh, hard clip, diode, triode, wavefolder); 2nd order where measured
      worthwhile — first and second order done, with tanh (first order only: its second antiderivative
      needs the dilogarithm), hard clip and triangle wavefolder (both orders); tolerances chosen by a
      measured sweep. Diode and triode deferred to Phase 6 (RELIC-017)
- [x] Oversampling: polyphase IIR (live) + linear-phase FIR (HQ), 1/2/4/8×, click-free switching with
      crossfade. Own stages, JUCE-designed filters (ADR-020); Live rejects ≥ 100 dB, HQ ≥ 121 dB with
      exact whole-sample latency per path (DSP_MEASUREMENTS.md). Wiring the swap into an engine chain:
      RELIC-021
- [x] Envelopes: RC-curve ADSR, DAHDSR, per-segment curve control, trapezoid (VCS3), CS-80-style
      initial/attack levels. Attack by rate, decay and release by time (ADR-021); timings exact to
      the sample (DSP_MEASUREMENTS.md). Per-engine voicing is checked in Phases 4 and 8
- [x] Smoothers: linear, geometric (equal ratios, for frequency), one-pole, per-block and none, each
      with per-sample and skip() paths (ADR-022). Interpolating control-rate modulation to the sample
      rate belongs to the mod buffers (ARCHITECTURE §6) and is tested in Phase 3
- [ ] Tests per block: frequency response, stability under audio-rate modulation, DC behaviour, aliasing
      below threshold, denormal behaviour
- [x] Benchmarks per block; first `docs/PERFORMANCE.md` numbers. `relic_bench` (release builds), run
      locally and on every macOS CI push. Finding: the transistor ladder (259 ns/sample) and OTA
      cascade (310 ns) dominate everything else: RELIC-023

---

## Phase 3 — Voice and modulation system

- [x] `VoiceAllocator` (ADR-025), brought forward with Dream80: poly/mono/legato/unison (2/4/8 per
      note, detune and pan spread), steal order silent → released same note → released → held,
      oldest first; the engine fades a stolen or killed voice over 3 ms. `global.voices`,
      `global.glide`, `global.unison`, `global.unisonDetune`. 10 tests including a 100,000-event
      fuzz under `RtGuard`. Quietest-voice stealing needs engine levels and is not done
- [x] MIDI and MPE input (`MidiRouter`, ADR-019), brought forward from Phase 3 at the user's request:
      notes with release and high-resolution velocity, sustain and sostenuto, channel-mode messages,
      RPN 0, MCM zones with the overlap rule, per-note bend/pressure/slide, non-MPE fallback with poly
      aftertouch, global MIDI sources. `global.mpe`, `global.bendRange`, `global.mpeBendRange`;
      `supportsMPE()`. 39 tests, including a 200,000-message random stream under `RtGuard`.
- [ ] Mod sources: envelopes ×3, voice LFOs ×2, global LFOs ×2, macros ×8, MIDI (wheel/bend/AT/CC learn —
      the values exist in `MidiRouter::sources()`; the sources that read them do not),
      transport ramps, sidechain follower, Lorenz, MSEG ×2 (32 breakpoints, loop, per-segment curves),
      step sequencer (32 steps, glide, probability)
- [~] Sources so far (ADR-026): the engine's Env 1, Env 2 and LFO 1, velocity, key, MPE pressure,
      slide and bend, note random, unison spread, macros ×8, mod wheel, pitch bend, channel
      aftertouch. The rest arrive with their modulators (RELIC-031)
- [x] `ModMatrix` (`core/modulation`, ADR-026): 32 slots with source/via/dest/amount/curve/lag/
      polarity/clamp/bypass; offsets in normalised units of the destination; `mod.slotNN.amount`,
      `mod.slotNN.bypass` and `macro.1`–`macro.8` host parameters
- [x] `compileModPlan`: index resolution, meta-modulation, loop detection per slot with the slot it
      loops through, Kahn sort, per-voice scope propagation, flat evaluation list. Rate selection
      is control rate only (RELIC-032)
- [~] Mod buffers: offsets per voice per control tick rather than SoA sample buffers (ADR-026). An
      untargeted destination costs one read of a per-block flag. Audio-rate buffers are RELIC-032
- [x] Atomic plan publication + `ReleasePool` retirement (ADR-026): the message thread compiles and
      publishes by pointer exchange; the audio thread adopts the plan only when the pool has room to
      retire the old one. Tested under `RtGuard` with plans republished every few blocks
- [x] ~~`DebugEngine`~~ The whole path is proven through Dream80 instead: an empty plan is
      bit-identical to no matrix, and macro, velocity, mod wheel and Env 2 routings each change the
      sound as predicted (`Dream80ModulationTests`, `ProcessorTests`)
- [x] Routing saved with the state as a `modulation` section, written only when a slot is routed:
      a state from before the matrix loads with an empty matrix, and saving it again gives the same
      bytes
- [ ] Tests: per-voice vs global resolution, meta-modulation, cycle rejection, control-rate interpolation
      accuracy, 1-block engine-source latency

---

## Phase 4 — Engine 1: Dream80

- [x] Engine interface, factory and generated registration (ADR-025); `addHostParameters()` builds
      the one host layout for the plugin, the manifest tool and the tests
- [x] First playable scope (ADR-025): three oscillators, noise, series HPF, four filter models,
      amp and filter envelopes, velocity, per-note pressure, LFO, vibrato, bend, glide, Age and
      drift, 2x live oversampling, sample-accurate MIDI. 41 parameters; 14 engine tests and 6
      processor tests (the plugin's own `processBlock`, closing RELIC-009)
- [x] `docs/DSP_NOTES/Dream80.md`: CS-80 topology, what is modelled, what is approximated
- [x] Dual-layer voice: layer 2 with its own oscillator, tuning, low-pass, brilliance and envelope (ADR-032)
- [x] HPF → LPF in series, with HPF resonance (ADR-031); per-layer brilliance (ADR-032)
- [x] Polyphonic aftertouch → filter, level and pitch (per-note pressure, MPE or poly aftertouch; ADR-031)
- [x] Ring modulator with its envelope (ADR-032); the two-layer detune thickening is layer 2's fine tune
- [~] Ribbon controller: a pitch parameter with a range (ADR-031); as a mod-matrix source, RELIC-046
- [x] CS-80-style envelopes: the filter envelope's initial and attack levels (ADR-031); glissando
- [x] 8 native voices, Extended to 32; SIMD lanes of 4 where topology allows: the transistor ladder (RELIC-030), the OTA cascade (RELIC-024) and the diode ladder (RELIC-026); the two 12 dB models are cheap enough scalar
- [~] Benchmark: ≤ 8 % of one core (M1, 48 kHz, 128 samples, 2× OS, 8 mod slots, 4 FX) — see ADR-013 on
      where that number can actually be measured. Whole-engine rows exist (RELIC-022 closed); the
      engine is at 148 % of the budget on the local tier (PERFORMANCE.md), RELIC-030
- [x] Listening checklist written into DSP_NOTES
- [ ] Golden-file regression renders

---

## Phase 5 — GUI framework

Brought forward: the CBCB editor from the GUI handoff (`docs/design/gui_handoff/`) is built as
`relic_gui_kit` (ADR-018). What it covers is marked below; what it leaves open is in
`docs/GUI_PARAMETER_REVIEW.md`, including where the reference design and this phase's shell disagree.

- [~] Tokens (dark set done; light set is Phase 9), `RelicLookAndFeel` done; `AccentPalette` not yet
- [x] Bundled OFL fonts (sans + mono) with licences in `resources/fonts/`; embedded, and a test checks
      each embedded copy against its file and its licence
- [~] Component library per `ARCHITECTURE.md` §11, all bound through `ParamBinding`: knobs, LED
      toggles, lever and segmented switches, dropdowns, value popup. Mod rings, source handles and the
      envelope/MSEG/LFO editors are not built
- [x] Knob behaviour: drag, shift-fine, double-click reset, alt-click type-in, scroll, arrow keys,
      tooltip, one host gesture per edit, all tested (`tests/gui/BindingTests.cpp`)
- [~] Shell: HeaderBar done. EngineView host, BottomDock tabs and MacroStrip are not in the reference
      design (`GUI_PARAMETER_REVIEW.md`, open questions 1 and 2)
- [x] Resizing 75–200 %, fixed aspect, per-user persistence (Phase 1 editor, ADR-015), now scaling
      the full editor as one transform; renders crisp at 2× (`relic_gui_tests`)
- [ ] Mod creation paths: matrix table (sortable/filterable), drag source→knob, right-click → "Modulate with…"
- [ ] Mod rings with live modulated-value indicators from the telemetry FIFO
- [~] Editors: filter response (tested against the filter prototypes), scope, analyzer (FFT tested), all
      done; envelope, MSEG and LFO shape editors not built
- [~] Accessibility: keyboard focus and arrow keys on knobs, focus rings, screen-reader names and
      values, unavailable controls announced as such. Colour-blind-safe source coding waits for mod rings
- [~] Performance: parameters polled at 30 Hz and displays at 60 Hz from one timer, silent scope
      frames skip repainting; OpenGL decision recorded (ADR-009). Not yet profiled
- [ ] Dream80 engine view

---

## Phase 6 — Effects rack

- [~] `FxRack`: 8 slots, serial, per-slot bypass and mix ramped per sample (ADR-027). The A∥B
      parallel split is RELIC-039
- [x] Self-registration (`RELIC_REGISTER_EFFECT`, generated `registerAllEffects()`),
      `EffectDescriptor` → 16 generic slot params (`fx.slot<N>.bypass`, `.mix`, `.p01`–`.p16`)
- [~] Units: **done:** BBD Chorus/Ensemble (5 modes, compander-scaled hiss), Tape Delay (wow/flutter,
      saturation, head bump; multi-head is RELIC-038), Plate (Dattorro), Phaser (4/6/8/12 stages,
      Classic and Deep voicings), Flanger (through-zero), Drive (tube/tape/transistor/diode/fold,
      ADAA), Compressor (opto/VCA/FET; sidechain input is RELIC-043), BBD Delay (clock-tied band,
      darkening repeats), Spring Reverb (dispersive allpass chain, drip, tank shake), Hall (8-line
      FDN), Vintage EQ (program shelves and atten, 3-band console), Bit Reducer (linear and mu-law,
      S&H rate, converter filters), Stereo Imager (M/S width, bass mono), Rotary (two rotors with
      inertia), Ducker (MIDI-keyed, ADR-029; sidechain input is RELIC-043). All 15 units of the
      brief are built; the tape delay's multi-head mode is RELIC-038
- [~] Every FX param is a mod destination (done); FX export sources (`gr`, `env`) are RELIC-039
- [~] Type change via the swap protocol, click-free (done); reorder is RELIC-039
- [x] Tests per unit + rack tests; CPU numbers per unit in PERFORMANCE.md
- [~] Editor: the CHORUS, DELAY and REVERB panels drive slots 1–3, in the effects' own units, with
      DELAY TYPE and REVERB TYPE menus (undoable) and the delay's SYNC (ADR-030); the full rack view
      and effect-aware host names are RELIC-037

---

## Phase 7 — Presets

- [x] JSON schema v1 + writer/reader, pretty-printed and stable key order (ADR-011, ADR-028)
- [ ] Migration framework + tests (v0 fixtures → v1). The chain exists (`core/params/Migrations.h`)
      and is empty at v1; fixtures arrive with the first schema change
- [x] Metadata: name, author, engine, tags (category/character/genre), description; favourites in
      `favourites.json` in the user folder
- [x] Browser: search, tag filter, favourites, factory/user filters, audition, keyboard navigation
      (Enter keeps, Escape restores). User subfolders are scanned but not shown as a tree (RELIC-041)
- [ ] Randomize (per section, temperature) (RELIC-042) and Init per engine ([x] Init: the INIT
      button and `loadInitPreset`)
- [x] 25 Dream80 factory presets, several modulation- and FX-heavy, generated by
      `tools/relic_factory_presets` from `tools/presets/Dream80Bank.h`. Voiced by measurement, not
      yet by ear: to audition with the listening checklist in `docs/DSP_NOTES/Dream80.md`
- [x] Test: every factory preset loads, round-trips byte-identically, renders non-silent audio
      (`tests/plugin/PresetProcessorTests.cpp`)

---

## Phase 8 — Engines 2 and 3

- [x] `docs/ADDING_AN_ENGINE.md` written **before** starting Matrix VC
- [x] Engine switching and engine state (ADR-033): every engine built up front, faded index swap,
      `activeEngine` and `engineState` in saved state
- [~] Matrix VC: pin-matrix patching, diode ladder with self-oscillation, unstable oscillators, trapezoid
      envelope, ring mod (engine and tests done, ADR-033, DSP notes); spring reverb from the FX rack;
      25 factory presets (`tools/presets/MatrixVCBank.h`), voiced by measurement; its editor view
      (ADR-034): MODEL chooses the engine, Matrix VC's own panels and joystick, the pin matrix page
- [x] Sixteen Steps: matrix-switch architecture, 4012-style filter, 1004-style oscillators, sequencer module. Engine, pattern state (ADR-035), tests, DSP notes and benchmark done; 25 factory presets, 12 of them with a step pattern (`tools/presets/SixteenStepsBank.h`). Editor view: panels, a sequencer display, and an engine page with the pin matrix and the step pattern editor
- [ ] ≥ 25 factory presets each; DSP notes each; benchmarks each
- [ ] **Abstraction audit:** if core code had to change, fix the abstraction and record it in DECISIONS.md

---

## Phase 9 — Polish

- [ ] Performance pass against PERFORMANCE.md targets
- [ ] GUI pixel polish at 75 / 100 / 125 / 150 / 175 / 200 %
- [ ] Light theme from tokens
- [ ] Fuzz suite in CI (block sizes 1–4096, 44.1–192 kHz, random automation + MIDI)
- [ ] `docs/QA.md` manual checklist
- [ ] State round-trip test across every factory preset

---

## Phase 10 — Release prep

- [ ] Code signing / notarization scripts with credential placeholders (no secrets committed, ever)
- [ ] Installers: macOS `.pkg`, Windows Inno Setup, Linux tarball
- [ ] Versioning + `CHANGELOG.md`
- [ ] User manual stub

---

## Deferred / TODO log

Every `// TODO(phase-N):` that defers work on code which already exists must have a row here, with
its ID named in the comment. Markers that only reserve a future directory or test target
(`// TODO(phase-2): source/core/dsp`) need no row: the phase's own section above is the record.

| ID | Item | Deferred to | Reason |
|---|---|---|---|
| RELIC-001 | Melatonin Blur / Inspector are pinned in `Dependencies.cmake` but not fetched (`RELIC_WITH_GUI_TOOLING=OFF`) | Phase 5 | The editor exists now, but needs neither yet: the handoff's glow is a wide translucent stroke under a crisp one, drawn with `juce::Path` (`theme/Paint.cpp`). Blur is worth fetching only if profiling or the light theme calls for real shadows; Inspector is debug tooling to add when layout work on the shell starts |
| RELIC-002 | ~~`StateStore` JSON encoding lives in `source/plugin`~~ **Closed in Phase 1.** Moved to `source/core/presets` as `relic_presets` | — | It only ever needed `juce_core`, and moving it made the round-trip gate testable without an `AudioProcessor` |
| RELIC-003 | ~~`ReleasePool` is constructed in `RelicProcessor` but has no users~~ **Closed:** replaced mod plans are retired through it (ADR-026); the engine swap is its next user (RELIC-028) | Phase 3 | — |
| RELIC-004 | ~~13 global parameters and Dream80's 41 are registered (54); mod, macro and FX parameters are absent~~ **Closed:** the modulation block (ADR-026) and the FX rack's 144 slot parameters (ADR-027) are appended in `addHostParameters()` after the engines | Phases 3, 6 | Each block registers its own, appended in `addHostParameters()` after the engines; the union in ADR-002 is assembled as they land |
| RELIC-005 | No AAX target. The stanza and docs are in place but guarded off | Phase 10 | Avid's SDK cannot be committed and needs a developer account (ADR-017) |
| RELIC-006 | ~~`processBlock` renders nothing; MIDI note events are dropped~~ **Closed in Phase 4 (ADR-025).** Notes go through the `VoiceAllocator` to Dream80, rendered sample-accurately between MIDI messages. `getTailLengthSeconds` still returns 0 | Phase 6 (tail) | The tail is the effects': a synth's release ends with its notes, and the host keeps calling `processBlock` while it plays |
| RELIC-007 | CI has never executed. The macOS and Windows legs, the AU format and the clap-validator step are unverified | When a GitHub remote exists | This container is Linux only and nothing has been pushed; see ADR-013 |
| RELIC-008 | `clap-validator` was not run locally against the built `.clap` | When a validator binary is available | Building it from source in this session was declined by the sandbox; CI installs it from a pinned tag |
| RELIC-009 | ~~No test instantiates `RelicProcessor`~~ **Closed in Phase 4.** `tests/plugin/ProcessorTests.cpp` links the plugin's shared-code target and runs `processBlock` under the unit suite and ASan/UBSan | — | It takes the plugin target's include paths and definitions rather than relinking JUCE |
| RELIC-010 | No minBLEP path. The PolyBLEP oscillator's alias suppression near Nyquist is only ~8 dB, against ~31 dB in the midrange | Phase 2, after filters | A two-sample PolyBLEP's correction has nulls at multiples of the sample rate, so it helps least where the ear notices least. Measured in `DSP_MEASUREMENTS.md`; the brief lists minBLEP as optional, so it is sequenced after the blocks with no alternative |
| RELIC-011 | `StateVariableFilter` is linear: no saturation anywhere | Phase 4 | The ladder saturates inside its loop because that is the original's character. Inventing a curve for the 12 dB section before an engine's voicing asks for one would be guessing; the decision gets made against something audible when Dream80 needs its filter pair to colour. `TODO(phase-4)` is in the header |
| RELIC-012 | Changing `OtaCascadeFilter`'s slope steps the output | Phase 4 | The two-pole and four-pole taps are different signals, so no state handling inside the filter makes them equal; the step is inherent to changing the tap. A click-free slope change is a crossfade between the two taps, which belongs to whatever modulates the slope rather than to the filter. Measured bounded at 0.159 peak-to-peak in `DSP_MEASUREMENTS.md`; `TODO(phase-4)` is in the test |
| RELIC-013 | `SallenKeyFilter`'s clipper is a `tanh`, not a diode-pair curve | When an engine voices it | A back-to-back diode pair has an exponential V-I curve and a harder knee. The position of the nonlinearity is modelled; its exact shape is not, and guessing it before a voicing asks for it would be inventing character. Swapping it means replacing the clip function and its derivative, nothing else |
| ~~RELIC-014~~ | ~~Right-click on a knob does nothing~~ | Closed | Right-click on a knob whose parameter is a modulation destination opens "Modulate with" (a new slot at +25 %, or remove an existing route), and a dotted ring shows how far the routes reach. Dragging a source onto a knob is RELIC-035 |
| RELIC-015 | The node graph draws the routing but does not edit it; the list cannot edit a slot's output range; the graph's list and load buttons do nothing | Phase 5 | The list edits everything else through `gui::ModMatrixModel` (ADR-026 addendum). Cable dragging, a clamp editor, a list/graph toggle and loading a routing (Phase 7, presets) are left. `TODO(phase-5)` is in `ModViews.cpp` and `CentrePanels.cpp` |
| RELIC-016 | Parameter edits from the editor do not go through an `UndoManager` | Phase 5 | Brief §8.4 puts every state change through one. Edits already arrive as host gestures (ADR-018), and `ParamBinding` is the single place an undo transaction per gesture goes; it waits for the undo/redo buttons, which the reference design does not have (`docs/GUI_PARAMETER_REVIEW.md`, open question 1) |
| RELIC-017 | No diode or triode saturator curve | Phase 6 (Drive effect) | Their shape is the circuit's: which diode, what series resistance, one diode or an antiparallel pair; which tube stage at what bias. Choosing one before the Drive effect's voicing would be inventing character, the same reason as RELIC-013. The ADAA operators take them unchanged: the resistor-diode clipper's output and both antiderivatives have closed forms in the Wright omega function. `TODO(phase-6)` is in `Saturator.h` |
| RELIC-018 | No CLAP native note expressions; no VST3 `INoteExpressionController` | Phase 9, or sooner if a target host needs it | MPE arrives as MIDI: AU through `supportsMPE()`, CLAP through the MIDI-MPE dialect, VST3 through JUCE's per-channel controller emulation. A host that sends per-note expression only in its native form (VST3 note expression in Cubase) delivers notes without it. Supporting CLAP's form means `supportsNoteDialectClap` and translating `CLAP_EVENT_NOTE_EXPRESSION` into `NoteSink` calls, beside the router rather than through MIDI |
| RELIC-019 | The MPE and bend-range parameters have no control in the editor | Phase 5 (settings panel) | The reference design has no settings or keyboard/MPE view (`docs/GUI_PARAMETER_REVIEW.md`). The host's generic parameter list shows them meanwhile |
| RELIC-020 | Windows CI is off, and its release build fails on MSVC warning C4723 | When Windows CI is re-enabled | CI runs only the macOS build on push for now (the user's call; Linux, Windows and the lint jobs still run by manual dispatch). The last Windows run stopped on C4723 "potential divide by 0" at `ParamRange.h:50,101` and `Saturator.h:222,234`: divisions already guarded against zero that MSVC's optimiser flags once Release builds use `/fp:precise` instead of `/fp:fast`. Restructure the guards so the division is unreachable on the zero path, then restore the matrix entries in `ci.yml` |
| RELIC-021 | An oversampling factor or mode change is not yet swapped into a running chain | Phase 4 (first engine) | `Oversampler` and `Crossfade` exist and a crossfaded 1x to 2x change measures no click (DSP_MEASUREMENTS.md). Nothing runs at the oversampled rate until an engine does, so the swap protocol (build off-thread, `CommandFifo`, 20 ms crossfade, `ReleasePool`) is wired when Dream80's chain exists |
| RELIC-022 | ~~No whole-engine benchmark~~ **Closed in Phase 4.** `relic_bench --filter engine` measures Dream80 with 8 voices at 2x through the allocator and downsampler (PERFORMANCE.md). Mod slots and effects join it when they exist | — | |
| RELIC-023 | The transistor ladder (259 ns/sample) and OTA cascade (310 ns) are too slow for the budget at full polyphony | Phase 4, before Dream80 is benchmarked | Measured on the local tier (PERFORMANCE.md): 8 tanh evaluations in series per sample are latency-bound. Step 1 done: `fastTanh`, within 1.3e-6, took the ladder to 146 ns and the OTA to 176 ns with no measurable change to their sound. Step 2 done: `LadderFilterLanes`, four voices per SIMD batch, bit-identical to the scalar ladder, 41 ns per voice; 8 voices at 2x now take 39 % of the budget on the local tier and 51 % on the macOS runner. Closes once a whole engine is measured (RELIC-022). Each step re-measured; the accuracy tests in DSP_MEASUREMENTS.md must still pass |
| RELIC-024 | ~~The OTA cascade (176 ns/sample) has no four-voice SIMD version~~ **Closed:** `OtaCascadeFilterLanes` (four-pole tap only, which is what Dream80 uses), 3.5x cheaper per voice; Dream80's OTA patch went from 247 % to 111 % of the budget on the local tier, the same as the ladder patch with the same oscillators (PERFORMANCE.md) | Done | Each lane matches the scalar filter with a difference of 0 (OtaCascadeFilterLanesTests); 52 render hashes bit-identical before and after. The two-pole tap stays scalar until something uses it. |
| RELIC-025 | On the macOS runner, `fastTanh` made the scalar ladder, OTA cascade and Sallen-Key 4 to 27 % slower than with the platform's `std::tanh` (4.3 ns there, 13 ns on Linux) | Before the first engine that uses a scalar nonlinear filter is benchmarked | One run on a virtual machine (PERFORMANCE.md). Compare on more runs, and against `xsimd::tanh` in the lane version, before choosing the tanh per platform. The lane version is unaffected: four voices per batch are 2.5 to 2.9x faster there too. |
| ~~RELIC-026~~ | ~~`DiodeLadderFilter` has no four-voice SIMD version~~ **Closed:** `DiodeLadderFilterLanes`, 3.4 to 3.8x cheaper per voice, bit-identical per lane; Matrix VC's voice loop now runs its filters four voices at once. 8 voices went from 218 % to 123 % of the budget on the local tier, 2 voices from 60 % to 48 % (PERFORMANCE.md) | Done | 101 render hashes (every factory preset, and Matrix VC's at 12 and 6 voices with a 10-note chord) bit-identical before and after |

---

## Known risks

| Risk | Impact | Mitigation |
|---|---|---|
| M1 CPU budget unverifiable in this container | Phase 4 exit criterion can't be fully closed locally | Benchmark on Linux x64 with a documented scaling caveat; confirm on macOS CI runner; ADR-013 |
| Scope: 15 FX units + 8 engines | Schedule | Ship 3 engines per the brief; FX units land in priority order with the rack proven first |
| Union parameter list grows large with 8 engines | Host parameter list bloat, DAW UI noise | ADR-002 records the trade-off and the rejected alternatives; measure count at Phase 8 and revisit if it exceeds a host-practical ceiling |
| Faithfulness claims ("sounds like the original") are subjective | Can't be unit-tested | Listening checklists in DSP_NOTES + golden-file renders to catch regressions, not to prove authenticity |
| pluginval 10 is strict about state/automation edge cases | Late CI surprises | Run it from Phase 1 on the empty shell, not at the end |
| pluginval can pass over a broken state path | False confidence in the gate that matters most for user projects | Demonstrated in Phase 1: a save that lost its entire payload passed strictness 10, because pluginval sets values, saves, restores and compares, and a restore that silently fails leaves the values already in place. Our own round-trip tests scramble the registry between save and load. Keep both |
| clang-tidy explanations written inside a folded YAML `Checks: >` block are read as check globs, not comments | Checks silently not applied; a gate that reports clean while doing less than it says | Both `.clang-tidy` files carry a warning above the key, and the config is asserted to contain no entry with whitespace or `#` |
| RELIC-027 | ~~Engines take an `EngineBlockContext`, not a `ModulationContext`~~ **Closed:** `ModulationContext` carries the matrix; Dream80 ticks it, feeds it Env 1, Env 2 and LFO 1, and applies its offsets per voice (ADR-026). The mod wheel and channel pressure are still read at the block start, so a change lands one block late at most | Phase 3 | — |
| RELIC-028 | ~~One engine, created in `prepareToPlay`; no engine selector, no engine swap~~ **Engine switching done (ADR-033); MODEL chooses the engine in the editor (ADR-034).** Still open: the `global.oversampling` parameter (rebuilds the oversampler for every engine at once, with RELIC-021's crossfade) | Phase 8 (second engine) | With one engine there is nothing to switch. The swap (build off-thread, atomic pointer, `ReleasePool`, ARCHITECTURE.md §8) and the oversampling setting (with RELIC-021's crossfade) arrive with Matrix VC. MODEL names the engine and stays unbound |
| ~~RELIC-029~~ | ~~Dream80 is one layer~~ | Phase 4 | **Closed** by ADR-031 and ADR-032: the second layer, ring modulator, brilliance, HPF resonance, the filter envelope's levels, touch, glissando and the ribbon. What is approximated is in docs/DSP_NOTES/Dream80.md |
| RELIC-030 | ~~Dream80 runs its voices through the scalar ladder~~ **Closed:** voices are grouped four to a register, 2.5 to 3.1 times cheaper, 48 to 59 % of the budget on the local tier (PERFORMANCE.md). The OTA cascade is grouped the same way since RELIC-024 | Done | Bit-identical per voice to the scalar ladder; the one behaviour change, a silent voice's filter decaying instead of freezing, is measured in PERFORMANCE.md |
| RELIC-031 | Mod sources not yet built: Env 3, voice LFO 2, global LFOs ×2, MIDI CC learn, transport ramps, sidechain follower, Lorenz, MSEG ×2, step sequencer | Phase 3 (rest of) | ADR-026: a source exists only once something computes it. Each adds an entry to `ModSource` and a string id; saved routing is unaffected |
| RELIC-032 | The matrix evaluates at the engine's control rate only; no audio-rate path for `ModRate::Audio` destinations | Phase 3 (rest of) | Dream80 has no audio-rate destination yet. When one arrives, the evaluator fills a per-sample buffer for it instead of an offset per tick |
| RELIC-033 | 8 per-voice mod slots cost about 550 ns per host sample over the default patch on the Linux container, putting the budget case (without effects) at 101–103 % | Phase 6 (before it closes) | docs/PERFORMANCE.md "With the mod matrix" and "Effects": the rack with four effects on adds about 430 ns per host sample on the same machine, so the full budget case is about 129 %. Candidates: evaluate four voices per SIMD batch as the ladder does; cache each destination's range conversion where its range is linear; recompute an envelope only when its modulated value moved by more than a threshold. Measure each; keep only what the numbers support. **2026-12-30:** per-tick cached base conversions (bit-identical) and linear plate taps bring the case from about 103 % to about 92 % on the local tier, measured side by side (PERFORMANCE.md "RELIC-033"); the envelope threshold and three other candidates measured within noise and were dropped. **Closed 2026-12-30:** the macOS runner measures the budget case at about 1534 ns, 92.0 % (run 52669160081, PERFORMANCE.md "RELIC-033") |
| RELIC-034 | A knob's modulation ring shows the routes' reach, not the live modulated value | Phase 5 | Brief §6.3 asks for the live value. Per-voice values exist only on the audio thread, so this needs a telemetry FIFO of the last voice's offsets, throttled for the GUI. `RotaryKnob::paintModulationRing` is the one place it goes |
| RELIC-035 | No drag-and-drop from a source to a knob | Phase 5 | Brief §6.3's second way to make a route. Sources have no on-screen handles in the reference design; the menu covers the function meanwhile |
| RELIC-036 | Matrix rows are not reachable by keyboard or screen reader | Phase 9 | Brief §8.3 accessibility. The list paints its rows rather than making a component per row; each needs an accessibility handler with its source, amount and destination |
| RELIC-037 | FX in the host and the rack view: the host's automation list and the matrix's destination menu show generic "FX 1 Param 3" names and 0–100 % values, and there is no bottom-dock rack view of all 8 slots and their other parameters (the editor's panels show slots 1–3, with type menus and SYNC since ADR-030) | Phase 6 | ADR-027, ADR-030. The editor presents each slot's effect in its own units; the host side needs the slot layout at the processor's parameter objects, swapped as the layout changes |
| RELIC-038 | The tape delay's multi-head mode (all 15 units of the brief are built) | Phase 6 | Brief §7. Each follows `source/core/fx/units/<Name>/` and one `relic_add_effect` line; the shared tests in `tests/fx/EffectUnitTests.cpp` cover it as soon as it registers |
| RELIC-039 | Rack routing: no parallel A∥B split with crossfade, no slot reorder, no FX-exported mod sources (`gr`, `env`) | Phase 6 | ARCHITECTURE.md §10. Reorder goes through the same swap protocol; exported sources need a global source slot per slot in the matrix |
| RELIC-040 | No undo of a preset load, no A/B compare, no "modified" marker on the preset name | Phase 9 | Brief §8.4. All three are state snapshots; the browser's capture/restore (ADR-028) is the shared piece. The header's A, B and swap buttons stay disabled until then |
| RELIC-041 | The browser lists user presets flat; subfolders are scanned but not shown as folders, and there is no "reveal in Finder" or import | Phase 9 | ADR-028 |
| RELIC-042 | Randomize (per section, with a temperature) | Phase 9 | Brief §9 |
| RELIC-043 | No external sidechain input: the compressor can only key from the signal in its own slot, and the ducker from MIDI note-ons (ADR-029) but not from audio. Needs a sidechain bus from the host through the processor to the rack | Phase 6 | Brief §7. `Effect::process` takes stereo in place; a sidechain needs a second, read-only span and a host bus layout change (pluginval re-run on every format) |
| RELIC-044 | Drive runs at the host rate with first-order ADAA only; the Fold mode at high drive on high notes still aliases audibly (the saturator measurements: the folder at ×16 on a 4 kHz note stays at −15 dB with first order even at 2x) | Phase 9 | `docs/DSP_MEASUREMENTS.md`, saturator section. Oversample the unit (the `Oversampler`'s Effect use) when profiling allows |
| ~~RELIC-045~~ | ~~Dream80 parameters with no editor control~~ | Phase 5 | **Closed**: the engine page, opened by the header's ENGINE button, has the 30 that had none (the filter envelope's amount among them, which the review had missed). A test fails if a Dream80 parameter is added without a control |
| RELIC-046 | The ribbon is not a mod-matrix source | Phase 8 | Engine-supplied sources are three fixed slots (Env 1, Env 2, LFO 1). Engine-named native sources (the ribbon, Matrix VC's joystick) need a generic core extension, an ADR, and the picker to show the engine's names; Matrix VC needs it too, so it is built with that engine |
| RELIC-047 | Dream80's panels are the editor's built-in panels, not an engine view like Matrix VC's | Phase 9 | ADR-034: moving them into `gui/engine_views/Dream80` makes no engine special, but moves 13 files and every Dream80 GUI test for nothing a user sees. Until then an engine with no view gets Dream80's panels |
| RELIC-048 | Matrix VC and Sixteen Steps at 8 voices are still over the budget on the local tier (Sixteen Steps about 131 %, 207 % for the sequenced patch; Matrix VC (about 123 %; 91 % on the macOS runner, 127 % for the busy patch there) | Phase 9 (performance pass) | What remains is spread across the voice (PERFORMANCE.md, RELIC-026 section): the per-voice code around the filter, pin sums, oscillators, control-rate work. The likely fix is running the oscillators and the pin sums four voices at once as the filters are. The brief's budget is for an engine at its own polyphony, two voices here, which is at 48 % |
| RELIC-050 | A synced sequencer follows the host's tempo but not its song position: its first step is not locked to a bar | Phase 9 | `ModulationContext` carries `bpm` and `hostPlaying`, not the PPQ position. Passing the position is a processor and context change (an ADR), useful to every tempo-synced source |
| RELIC-052 | 31 parameter IDs are longer than the 31 characters JUCE allows for AAX (26 Sixteen Steps, 4 Matrix VC, 1 Dream80; the longest, `engine.sixteensteps.seq.gatesEnvelopes`, is 38). VST3, AU, CLAP and Standalone are unaffected, and no two IDs share their first 31 characters | Phase 10, before the first release | Decide before v1 ships, while IDs can still change at no cost to users: shorten them (the engine id, or section names), or keep them and give the AAX target its own short IDs. After release the IDs are frozen (CLAUDE.md, "Parameters — the rules that bite") |
| RELIC-053 | The step pattern editor and the sequencer display do not show which step is playing | Phase 9 | The audio thread knows the step (`SixteenStepsEngine::currentStep()`); showing it needs the engine's position published to the editor through the telemetry FIFO, as a generic engine value, not a Sixteen Steps special case |
