# Relic — Decision Record

ADR style: context → decision → alternatives rejected → consequences. Append only; supersede rather than
edit. Status values: Accepted · Superseded by ADR-NNN · Revisit at Phase N.

---

## ADR-001 — Codenames only in anything user-facing

**Date** 2026-12-10 · **Status** Accepted

**Context.** The engines model specific, identifiable hardware. The brief forbids manufacturer trademarks,
logos and copies of panel art in the product.

**Decision.** `EngineDescriptor` carries both `displayName` (shown) and `inspiredBy` (never rendered — a
compile-time string used only by internal docs tooling). Product UI, preset names, preset tags and any
marketing copy use codenames and generic descriptive language ("eight-voice dual-layer polysynth"). Panel
layouts are original designs with era-appropriate motifs, not traced hardware. Original-hardware references
live in `docs/DSP_NOTES/*` and code comments, which do not ship.

**Rejected.** (a) Original names in the UI — legal exposure, non-starter. (b) Omitting hardware references
from code comments too — would make the DSP unmaintainable; the engineering rationale genuinely needs
"this models the CS-80's dual HPF/LPF chain".

**Consequences.** A CI grep guards against trademark strings leaking into GUI source, preset JSON and
resource files. DSP_NOTES and code comments are explicitly exempt.

---

## ADR-002 — Expose the union of all engines' parameters to the host

**Date** 2026-12-10 · **Status** Accepted · **Revisit at Phase 8**

**Context.** Engines have different parameter sets, but hosts require a plugin's parameter list to be fixed
and stable for the lifetime of a project file. VST3 allows dynamic parameter lists in theory; in practice
host support is poor and automation lanes break.

**Decision.** Expose a static union: `global.*` + `engine.<id>.*` for **every registered engine** +
`mod.slot<NN>.*` + `fx.slot<N>.*` (16 generic params per slot) + `macro.1..8`. Parameters belonging to
inactive engines remain present, automatable and stored; they simply have no audible effect until that
engine is selected. Per-block work touches only the active engine's params, so the cost is memory and host
list length, not CPU.

**Rejected.**
- *(a) Dynamic parameter lists per engine.* Correct in the abstract; in practice VST3 hosts handle
  `kParamTitlesChanged` inconsistently, AU barely supports it, and switching engines would orphan existing
  automation. Rejected as a correctness risk at the host boundary.
- *(b) One plugin binary per engine.* Clean parameter lists and smaller products, but it duplicates the
  shared shell, breaks "switch engine inside one instance", multiplies installer and CI surface by eight,
  and contradicts the brief's single-plugin premise.
- *(c) A fixed bank of N generic engine params remapped per engine* (the approach used for FX slots).
  Keeps the list small and bounded, but host automation lanes and preset diffs become meaningless
  (`engine.p27` with a meaning that changes per engine), and it caps engine complexity at N. Accepted for
  FX slots (ADR-007), where units are small and interchangeable; rejected for engines, where
  self-documenting automation matters most.

**Consequences.** The parameter count grows roughly linearly with engines — Dream80 alone is on the order of
120 params, so eight engines plus shared sections plausibly reaches 1200–1600. Some DAW parameter lists will
be long. Mitigations: hosts receive parameter groups per engine so UIs can collapse them; the count is
measured at Phase 8 and this ADR is revisited if it crosses a host-practical ceiling. Documented here with
the alternatives as the brief requires.

---

## ADR-003 — `juce_dsp` and `juce_audio_basics` are allowed in `core/`; no JUCE GUI

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief says `core/` has "no JUCE GUI dependency, pure DSP and data". Taken literally as "no
JUCE at all", core would need its own buffer, FFT, and oversampling types.

**Decision.** `core/` may use `juce_core`, `juce_audio_basics` and `juce_dsp`. It may not use
`juce_gui_basics`, `juce_gui_extra`, `juce_audio_processors` or `juce_audio_utils`. CMake enforces it: core
targets simply do not link those modules, so a violation is a link error, not a review comment.

**Rejected.** A fully JUCE-free core — reimplementing `AudioBlock`, FFT, and FIR/IIR design to no benefit,
when JUCE 8 is already a hard dependency of the product. The real goal is *testability without a GUI or a
host*, which this achieves: core tests build and run headless.

**Consequences.** `tests/unit` and `tests/dsp` link core targets only and need no display. The oversampling
layer wraps `juce::dsp::Oversampling` for the IIR path, with our own FIR path for HQ mode.
*Amended by ADR-020:* the oversampler does not wrap `juce::dsp::Oversampling` after all. It uses
`juce::dsp::FilterDesign` for the coefficients and runs its own stages, for both modes.

---

## ADR-004 — One active engine per plugin instance

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief describes "one plugin that hosts multiple engines" and the user "picks an engine". It
does not call for layering engines against each other. Synthex is noted as 4-part multitimbral in the
roster, which is multitimbrality *within* one engine.

**Decision.** Exactly one engine instance is active at a time. Engine switching uses the §8 swap protocol
with a 30 ms crossfade. Multitimbrality, where an engine's original had it, is implemented inside that
engine.

**Rejected.** A general multi-engine layering host (two engines + split/layer keyboard). It multiplies voice
budget, mod-matrix scoping and GUI complexity for a feature the brief does not request. The architecture
does not foreclose it: `ActiveEngine` could become a small array later, since engines already own no global
state.

**Consequences.** Simpler voice allocation, mod scoping and CPU budgeting. Stated here so a later "layer two
engines" request is recognised as an architectural change, not a feature toggle.

---

## ADR-005 — Modulation routing is compiled off-thread into an immutable plan

**Date** 2026-12-10 · **Status** Accepted

**Context.** 32 slots with meta-modulation form a dependency graph that must be evaluated in a correct
order. Doing graph work on the audio thread would mean sorting, allocation and branching per block.

**Decision.** The message thread compiles routing into an immutable `ModPlan` — resolved indices,
topologically sorted, rate decisions baked in, flat evaluation list. Publication is an atomic pointer swap;
the retired plan goes back over an SPSC FIFO to a `ReleasePool` that frees it on the message thread.

**Rejected.** (a) Evaluating the matrix directly per block with a visited-set — allocation-free only with
awkward fixed scratch, and still sorting per block. (b) A lock around the routing data — forbidden on the
audio thread.

**Consequences.** Routing changes have a one-block latency, which is inaudible and acceptable. Every routing
edit allocates on the message thread, so rapid GUI edits are coalesced. The audio thread's evaluation loop
contains no graph logic at all, which is also what makes it benchmarkable.

---

## ADR-006 — Modulation cycles are rejected at creation time

**Date** 2026-12-10 · **Status** Accepted

**Context.** Meta-modulation (a slot modulating another slot's amount, or an LFO's rate) makes cycles
possible. Options are to reject them, or to allow them with a one-block delay as a feedback path.

**Decision.** Reject. The compiler detects a cycle and refuses the edit, returning a reason the GUI shows
("slot 7 → slot 3 would close a loop through slot 3 → LFO 2 rate"). A cycle arriving from a hand-edited or
future-version preset does not fail the load: the offending slots are disabled and flagged in the UI.

**Rejected.** Allowing cycles with an implicit one-block delay. It is expressive — chaotic modulation is
musically interesting — but the result depends on block size, so the same project renders differently at
different buffer settings, and golden-file tests become meaningless. The Lorenz source exists to serve the
musical want for chaos deterministically.

**Consequences.** `ModMatrix::trySetRouting` returns a result type, and every GUI path that creates a slot
handles failure. Loading never silently mis-evaluates.

---

## ADR-007 — FX slots use 16 generic parameters remapped per effect type

**Date** 2026-12-10 · **Status** Accepted

**Context.** 8 slots × ~15 effect types × up to 16 params each would be ~1900 additional host parameters if
every type in every slot had dedicated params — on top of ADR-002's engine union.

**Decision.** Each slot exposes `fx.slot<N>.bypass`, `.mix` and `.p01`…`.p16`. The slot's `effectTypeId`
(state, not an automatable param) determines what each `pNN` means; `EffectDescriptor` provides the mapping,
names, ranges and formatters, and the GUI shows proper names. The host sees `fx.slot3.p05`; the plugin UI
and any mod-matrix entry show "Tape Delay · Flutter".

**Rejected.** (a) Dedicated params per (slot, type) — parameter explosion, as above. (b) Dynamic parameter
lists per slot — same host-support problem as ADR-002(a).

**Consequences.** Host automation lanes for FX read as `p05` unless the host displays our supplied display
names (many do). Changing a slot's effect type reinterprets existing automation for that slot — documented
behaviour, warned about in the UI when automation exists on that slot. 16 params is the hard ceiling per
effect; the Tape Delay is the tightest fit and still fits.

---

## ADR-008 — xsimd for voice-parallel DSP, lanes of 4

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief offers xsimd or `juce::dsp::SIMDRegister`. Targets are arm64 (NEON, 4×float) and
x86_64 (SSE2 baseline, 4×float; AVX2 available on most but not all target machines).

**Decision.** xsimd, fixed at `batch<float, 4>` for voice lanes. Voice state is SoA per lane. Engines that
benchmark no better under SIMD (heavy per-voice branching) may stay scalar — the benchmark decides, and the
choice is recorded in that engine's DSP notes.

**Rejected.** (a) `SIMDRegister` — adequate, but xsimd has better mathematical function coverage (`tanh`,
`exp`, `log` as vectorised approximations), which matters for ladder filters and ADAA saturators. (b)
Runtime dispatch to AVX2 lanes of 8 — deferred; it doubles the test surface for a gain we have not yet
measured. Revisit if Phase 4 misses the CPU budget.

**Consequences.** One more dependency via CPM. SIMD lane width is a compile-time constant, so a voice count
not divisible by 4 wastes up to 3 lanes; 8 native voices (Dream80) is exactly 2 lanes, and the 48-voice
PS-33 is 12.

---

## ADR-009 — Software renderer by default; OpenGL only on evidence

**Date** 2026-12-10 · **Status** Accepted · **Revisit at Phase 9**

**Context.** The brief asks for 60 fps and says to enable OpenGL only if profiling shows a clear win. JUCE's
OpenGL context has known platform quirks (plugin-window interactions on Windows, deprecation on macOS,
driver variance on Linux).

**Decision.** Ship with the software renderer. Build in the measurement first: a frame-time telemetry
counter and a debug HUD. Add `juce::OpenGLContext` behind a user setting only if Phase 9 profiling shows the
software path missing 60 fps on a reasonable baseline machine, and then only on platforms where it measures
better.

**Rejected.** OpenGL on by default — the usual cause of "plugin window flickers in this one host" bug
reports, and it hides unoptimised painting rather than fixing it.

**Consequences.** Painting discipline (cached static layers, dirty-region repaint, 30 Hz meters) is mandatory
rather than optional. The Phase 9 measurement and resulting choice get written into this ADR as an update.

---

## ADR-010 — CMake 3.25 minimum; this container has 3.28

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief requires CMake ≥ 3.25. `$<LINK_LIBRARY:WHOLE_ARCHIVE,...>`, which the engine
self-registration depends on, needs 3.24+.

**Decision.** `cmake_minimum_required(VERSION 3.25)`. The development container has 3.28.3, and CI pins
3.28.x on all three platforms so generator behaviour matches.

**Superseded in part by ADR-025:** engines no longer link whole-archive; they register through a
generated `registerAllEngines()`. The CMake minimum stays.

**Consequences.** None expected. Noted because whole-archive linking is load-bearing for self-registration —
if it is ever unavailable, the fallback is an explicit `registerAllEngines()` call, which would violate the
brief's "one registration line" rule and so needs a superseding ADR.

---

## ADR-011 — Presets are JSON; host state is the same JSON, binary-wrapped

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief requires human-readable, versioned JSON presets. Host state has different pressures:
`getStateInformation` can be called often (some hosts call it per GUI change), so size and parse speed
matter, and humans never read it.

**Decision.** One serializer. Presets are pretty-printed JSON with stable key order, on disk. Host state is
the same JSON tree, compact, wrapped as `magic | schemaVersion | zlib(payload)`. Both paths run through the
same migration chain, so a preset and a host state from the same version migrate identically.

**Rejected.** (a) JSON for presets and `juce::ValueTree` binary for host state — two serializers, two
migration paths, double the bug surface. (b) Pretty JSON for host state too — wasteful in large sessions for
no benefit.

**Consequences.** A debug build flag writes host state uncompressed, so it can be inspected during
development. Only non-default parameter values are stored, which keeps presets small and readable and makes
diffs meaningful.

**Addendum (2026-12-29): host state also stores exact normalised values.** Plain values in six
decimals could not hold what a host can set near the bottom of a steeply skewed range: the bottom 1
to 2 % of an envelope time's travel (skew 0.197) lies within a few float steps of its minimum, so it
was saved as the minimum and a reloaded project changed. clap-validator's state-reproducibility
tests found it once the FX parameters moved its random sequence onto Filter Release. Host state now
writes `"n"`, the normalised value in text that parses back to the same float, beside each
`"value"`, and stores every value that is not exactly its default. A load of a state at the current
schema version restores `n`; any other state, or an entry without `n`, uses the plain value, since a
migration may have rewritten it. Preset files do not write `n`, so a hand-edited `value` is never
overridden. States written before this load exactly as before.

---

## ADR-012 — Voice allocation lives in shared code; engines see only slots

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief routes `noteOn`/`noteOff`/`mpeUpdate` "through a shared `VoiceAllocator`", which
leaves open whether engines also receive note events.

**Decision.** They do not. The allocator owns note→slot mapping and calls `startVoice(slot, note)`,
`releaseVoice`, `killVoice`, `updateVoiceExpression`. An engine reports `voiceActivity(slot)` so the
allocator can implement steal-quietest and free finished voices.

**Rejected.** Passing note events to engines and letting each manage its own voices. It would duplicate
unison, glide, steal policy and MPE handling across eight engines and guarantee behavioural drift between
them.

**Consequences.** An engine whose original had genuinely unusual allocation (the PS-3300's divide-down,
fully polyphonic architecture is the known case) must express it through `nativeVoices`/`maxVoices` and its
own internal structure. Flagged now as the most likely source of pressure on this abstraction at Phase 8+;
if it breaks, the fix is an allocator *policy* hook, not per-engine note handling.

---

## ADR-013 — Where performance is measured, and what the M1 budget means here

**Date** 2026-12-10 · **Status** Accepted

**Context.** The budget is "≤ 8 % of one core on Apple M1, 48 kHz, 128 samples, 2× OS, full polyphony, 8 mod
slots, 4 FX". Development happens in a Linux x86_64 container with 4 cores and no Apple hardware; an M1
figure cannot be measured here. Reporting a number from this container as if it were an M1 number would be
false.

**Decision.** Three tiers, all reported in `PERFORMANCE.md` and clearly labelled:
1. **Local (Linux x86_64 container)** — the working number, used for optimisation and regression tracking.
2. **CI runners** (macOS arm64, Windows x64, Linux x64) — recorded per commit; the macOS arm64 runner is the
   closest available proxy to the M1 target and is treated as the budget check.
3. **Apple M1 hardware** — the brief's actual criterion; marked `unverified` until measured on such a
   machine.

A phase exit is never reported as meeting the M1 budget on the strength of a proxy measurement. The
benchmark harness records CPU model, clock, SR, block size, OS factor, voice count, active mod slots and FX
count with every result, so numbers stay comparable.

**Rejected.** Scaling a Linux number by a fudge factor to "estimate" the M1 figure — invented precision.

**Consequences.** Phase 4's exit criterion has a locally-closable part (proxy budget met, no regressions)
and a part that stays open until it runs on target hardware. Called out in ROADMAP §Known risks.

---

## ADR-014 — Bundled typefaces: Inter (UI) and JetBrains Mono (values)

**Date** 2026-12-10 · **Status** Accepted

**Context.** The brief wants one well-licensed OFL sans and one mono, bundled.

**Decision.** Inter (SIL OFL 1.1) for UI text; JetBrains Mono (SIL OFL 1.1) for numeric values and readouts.
Subset to Latin + the symbols the UI actually uses, committed under `resources/fonts/` with full licence
texts alongside. Both are known-good at small sizes and have true tabular figures, which matters for value
readouts that must not jitter as digits change.

**Rejected.** (a) System fonts — three platforms, three metrics, unpredictable layout. (b) A display
typeface for engine titles — adds weight and a third licence for little gain; weight and letter-spacing of
Inter carry the engine titles instead.

**Consequences.** Licence files ship with the product. A CI check asserts the licence files exist next to the
font binaries, so they cannot be dropped by accident.

---

## ADR-015 — Base window 1200 × 760, fixed aspect 30:19

**Date** 2026-12-10 · **Status** Accepted

**Context.** The layout needs a header, a main engine panel, a tabbed bottom dock and a persistent macro
strip, resizable 75–200 % at a fixed aspect ratio.

**Decision.** 1200 × 760 logical pixels at 100 %. Vertical budget: header 56, macro strip 64, bottom dock
220 (collapsible), engine panel the remainder (~420). At 75 % that is 900 × 570, which fits a 1366 × 768
laptop with host chrome; at 200 %, 2400 × 1520 fits a 4K display. Scaling is a root `AffineTransform`, so
every vector control scales exactly and stays crisp.

**Rejected.** (a) A taller 16:10 base — the bottom dock plus macro strip made the engine panel cramped at
75 %. (b) Free aspect resizing — engine panels are dense and hand-laid; reflowing them per aspect ratio
multiplies layout work and pixel-polish surface across eight engines for marginal benefit.

**Consequences.** Engine views get a fixed design canvas (~1200 × 420 at 100 %), which makes panel design
and the Phase 9 pixel-polish pass tractable. Any engine needing more room collapses the bottom dock rather
than changing the window's aspect.

---

## ADR-016 — Custom parameter layer instead of AudioProcessorValueTreeState

**Date** 2026-12-10 · **Status** Accepted

**Context.** `juce::AudioProcessorValueTreeState` (APVTS) is the conventional JUCE answer for
parameters, and the JUCE best-practice guidance recommends it. It provides a parameter layout, GUI
attachments, `getRawParameterValue()` returning an `std::atomic<float>*`, and undo integration. We
are not using it.

**Decision.** `relic_params` owns `ParamSpec`, `ParamRange`, `ParameterRegistry` (a flat array of
atomics plus a sorted id index) and `ParamFrame`. The plugin layer adds a thin
`juce::RangedAudioParameter` adapter whose value *is* the registry's atomic. State serialisation is
our own JSON (ADR-011).

**Why.**

- **State format.** APVTS keeps its state in a `ValueTree` and is designed to be saved as such.
  ADR-011 settled on JSON for presets *and* host state through one serializer. Using APVTS would
  mean either a second serializer or converting a ValueTree to JSON on every save, which is the
  same work with an extra representation in between.
- **Scale.** ADR-002's parameter union is on the order of 1500 parameters. APVTS synchronises its
  ValueTree with parameter changes through listeners on the message thread; that is designed for
  tens of parameters, not thousands, and the per-change cost is proportional to the tree, not to
  the one parameter that moved.
- **Metadata.** Every parameter needs a modulation-destination flag, a modulation scope, a
  modulation rate, a smoothing mode and a formatter/parser pair. That lives naturally in a
  `ParamSpec` table; with APVTS it would be a parallel structure keyed by id, which then has to be
  kept in step with the layout — exactly the kind of duplication that drifts.
- **Attachments.** APVTS's attachments do not cover what our controls need (modulation rings,
  drag-to-modulate, live modulated-value display), so the GUI gets a `ParamBinding` of its own
  regardless. The attachment convenience is not a benefit we would collect.
- **Core independence.** ADR-003 keeps `core/` free of `juce_audio_processors`. APVTS lives in that
  module, so the parameter description layer would have to move out of core and stop being
  testable headless.

**Rejected.** APVTS, for the reasons above. Also rejected: APVTS for the parameter objects with our
own metadata table alongside — it keeps the scale and duplication problems while adding a second
source of truth about ranges.

**Consequences.** We own more code: roughly 700 lines of parameter layer, covered by 38 tests. We
also give up anything that APVTS gains in future JUCE versions. In exchange the layout is frozen and
checkable (`resources/param_manifest.json` is compared byte-for-byte in CI), parameter reads on the
audio thread are a single relaxed atomic load from a flat array, and `relic_params` builds and tests
with no JUCE processor module at all. The adapter in `source/plugin` is the only place that knows
about JUCE's parameter classes, so a future move to APVTS would be confined to it.

---

## ADR-017 — JUCE licensing is a release decision, not a build flag

**Date** 2026-12-10 · **Status** Accepted (supersedes this ADR's own first draft) · **Revisit before
release**

**Correction.** The first version of this ADR added a `RELIC_JUCE_SPLASH` option defaulting to ON,
on the premise that the AGPL requires JUCE's splash screen and that
`JUCE_DISPLAY_SPLASH_SCREEN=0` needs a paid licence. That premise does not hold for the version we
pinned. `juce_gui_basics.cpp` in JUCE 8.0.18 reads:

```cpp
#ifdef JUCE_DISPLAY_SPLASH_SCREEN
 JUCE_COMPILER_WARNING ("This version of JUCE does not use the splash screen, "
                        "the flag JUCE_DISPLAY_SPLASH_SCREEN is ignored")
#endif
```

It warns on the flag being *defined at all*, whatever its value. There is no splash screen in this
JUCE to display or suppress, so the option controlled nothing and cost a warning per build — which
is fatal under CI's `-Werror`. The option and the define are both removed.

**Decision.** Define neither `JUCE_DISPLAY_SPLASH_SCREEN` nor `JUCE_USE_DARK_SPLASH_SCREEN`. Which
JUCE licence this product ships under stays an open release-prep item, tracked in the Phase 10
checklist, because it is a commercial decision with no build-system expression at this JUCE version.
I am not recording a reading of JUCE's current licence terms here: they are not in the repository,
they change, and the choice is the owner's to make against the terms in force at release.

**Consequences.** One less build option. The licence question does not disappear — it moves to the
Phase 10 checklist as something to confirm against JUCE's then-current terms, alongside AAX needing
Avid's SDK and a developer account (RELIC-005).

**Lesson applied.** The first draft was written from recollection of JUCE 7-era licensing rather
than from the pinned source. Claims about a dependency's behaviour now get checked against the
dependency we actually pinned before they become an ADR.

---

## ADR-018 — The editor sees two interfaces: parameters and an audio tap

**Date** 2026-12-13 · **Status** Accepted · **Revisit at Phase 3** (modulation routing) **and Phase 5**
(the shell)

**Context.** The GUI handoff (`docs/design/gui_handoff/GUI_HANDOFF.md`) asks for the editor to be
"separate from the DSP: the GUI reads and writes parameters only, and the displays pull data from
lock-free FIFOs fed by the audio thread", repainting from a 30–60 Hz timer. The editor was built
from that handoff ahead of Phase 5, while the project has six parameters and no engine, mod matrix,
FX rack or preset system. So most of its controls have nothing to attach to yet, and the boundary
has to hold now and still hold when those systems arrive.

**Decision.**

1. **The GUI kit (`relic_gui_kit`, `source/gui`) depends on `relic_params` and `juce_gui_basics`
   only.** It never sees the processor. It sees two interfaces, both in the kit:
   - `gui::ParameterAccess`: find a parameter by its stable ID, then read its `ParamSpec`, read its
     normalised value, and write inside a begin/set/end gesture.
   - `gui::AudioTap`: pull up to *n* of the newest output samples and read the sample rate. It never
     blocks.
2. **The plugin implements both, and the editor's `.cpp` is the only file that joins them.**
   `HostParameterAccess` maps each registry entry to its `HostParameter`, so a gesture becomes the
   host's `beginChangeGesture` / `setValueNotifyingHost` / `endChangeGesture` and is recorded as
   automation. `OutputTap` is an SPSC FIFO of 64-sample chunks, 255 deep (16,320 samples, 340 ms at
   48 kHz). `processBlock` pushes into it. The push returns at once while no editor is attached, and
   drops the rest of a block when the FIFO is full: the display misses a frame, the audio thread
   never waits. The adapter from `OutputTap` to `AudioTap` is private to `RelicEditor.cpp`, so
   `RelicProcessor.h` includes no GUI header.
3. **Controls poll; nothing listens.** Each control keeps its parameter's last normalised value
   and compares it with the parameter's atomic at 30 Hz. Displays pull audio at 60 Hz. A
   `juce::AudioProcessorParameter::Listener` would be called on whichever thread changed the value,
   which for automation is the audio thread, and would then have to hand off to the message thread.
   Polling has no cross-thread callback at all. It costs one atomic load per control per poll: 72
   controls at 30 Hz.
4. **A `juce::Timer`, not a `VBlankAttachment`.** This amends ARCHITECTURE.md §11, which named the
   VBlank callback. A VBlank callback fires at the monitor's refresh rate, so on a 144 Hz display it
   would run the 30 Hz poll at 72 Hz and the scope at 144 Hz, for no visible gain. A timer gives the
   handoff's fixed rates on any monitor. `MainView::tick()` is public, so tests and the snapshot tool
   run frames without a timer or a message loop.
5. **A control with no parameter is drawn, disabled and listed, never faked.** It keeps its place in
   the layout, fades to `tokens::alpha::kUnbound`, shows an em dash instead of a value, tells screen
   readers it is not available, and writes nothing. Each one is listed in
   `docs/GUI_PARAMETER_REVIEW.md` with what it needs, and tests fail if that list and the editor
   disagree. No parameter ID is invented by the GUI: binding a control later is one line in
   `ControlCatalogue.h`, once the owning system registers the ID.
6. **JUCE's own sources get relaxed warnings; ours do not.** A target that links a JUCE module
   compiles that module's `.cpp` files with the target's flags, and JUCE's GUI sources are not clean
   under GCC's `-Wconversion`, `-Wsign-conversion`, `-Wshadow` and `-Wfloat-equal`. `ci-release` is
   GCC with `-Werror`. `_relic_relax_juce_module_sources` (`cmake/RelicHelpers.cmake`) turns those
   four off for JUCE's translation units only. It finds them through JUCE's own
   `INTERFACE_JUCE_MODULE_SOURCES`, not a hard-coded list, so a JUCE upgrade is followed
   automatically. Every file we write keeps the full set.
7. **The naming guard skips third-party licence texts** (`scripts/check_naming.sh`). The SIL OFL must
   ship unmodified with the fonts, and its legal text contains substrings the trademark patterns
   match. Fonts and every other resource are still scanned.
8. **Generated code stays out of the lint scope.** The embedded assets are declared in
   `resources/CMakeLists.txt`, so JUCE writes `RelicAssets.h` under `build/<preset>/resources/`.
   Declared in `source/gui`, it would land under `build/<preset>/source/gui/`, match `.clang-tidy`'s
   `HeaderFilterRegex`, and fail CI on JUCE's own naming. The CI clang-tidy job builds that one
   target first, because the header is generated at build time and the job only configures.

**Rejected alternatives.**
- *`AudioProcessorValueTreeState` attachments.* ADR-016 already chose a custom parameter layer, and
  attachments would tie the kit to the processor's parameter classes, which is what the handoff rules
  out.
- *Parameter listeners with `AsyncUpdater`.* This works, but it crosses threads on every automation
  step and needs care around editor teardown. Polling makes the same guarantee with less to get
  wrong.
- *Adding the missing parameters so the controls work now.* That would invent IDs ahead of the
  systems that own them, and IDs are permanent once released (ARCHITECTURE.md §4.1).

**Consequences.**
- The kit builds and is tested without the plugin, a host or a display: `relic_gui_tests` renders
  the editor into images headless, and `relic_gui_snapshot` writes PNGs for comparison with the
  reference.
- Undo is not wired. ARCHITECTURE.md §11 says `ParamBinding` handles host gestures *and undo*;
  gestures are done, and `ParamBinding` is the single place the `UndoManager` will go (RELIC-016).
- Modulation routing (the node graph and matrix list) has no backing yet: `gui::ModRouting` is empty
  and read-only in the plugin (RELIC-015). Right-click "Modulate with…" waits for the matrix too
  (RELIC-014).
- The reference design and the brief's editor shell disagree. The reference has no macro strip,
  bottom dock, meters or undo/redo, and it shows one fixed layout, where §11 has per-engine views and
  an eight-slot FX rack. The editor follows the reference, as the handoff asked. Those conflicts are
  open questions 1, 2 and 6 in `docs/GUI_PARAMETER_REVIEW.md`, to be settled before Phase 5 closes.

---

## ADR-019 — Our own MIDI and MPE layer, and where its settings live

**Date** 2026-12-15 · **Status** Accepted · **Revisit at Phase 3** (when the `VoiceAllocator` consumes
it) **and if a host is found that sends per-note expression only natively** (RELIC-018)

**Context.** The brief asks for "full MPE support (per-note pitch bend, pressure, slide) routed into the
mod matrix", and ARCHITECTURE §1 puts a `MidiRouter` in front of the `VoiceAllocator`. JUCE offers
`juce::MPEInstrument`, which already does zone tracking and per-note dimensions. It also takes a
`juce::CriticalSection` on every message (`juce_MPEInstrument.h`), which breaks rule 2 of the audio
thread, and it reports through a listener list. It also does not cover what a synthesiser needs beyond
MPE: sostenuto, CA-031 high-resolution velocity, RP-015's reset list, or global sources for the
matrix.

**Decision.**

1. **`relic::MidiRouter` in `source/core/voice`, JUCE-free.** It takes raw MIDI 1.0 bytes and calls a
   `NoteSink` (the allocator, from Phase 3) synchronously: `noteOn`, `noteOff`, `noteKill`,
   `noteExpression`. Notes are keyed by an id the router assigns, never by note number, because in
   MPE the same note number sounds on several channels at once. All state is inline and fixed-size
   (16 × 128 key slots); every call is `noexcept`, allocates nothing and does bounded work. The
   caller provides sample accuracy by handing each message over after rendering up to its sample
   position, so the router needs no event queue and has nothing to overflow.
2. **What it implements.** Note-on and note-off with release velocity; velocity 0 as note-off; CC 88
   high-resolution velocity; retrigger of a key that is still sounding (the old note is released
   first). Sustain and sostenuto, zone-wide when sent on an MPE master channel. CC 120 kills, CC 121
   resets RP-015's list, and CC 123–127 are all-notes-off, which pedals still hold. RPN 0 with cents;
   NRPN tracked so its data entry is not misread. MPE zones from MCM with the spec's overlap rule:
   the newer zone wins and the older one shrinks. A member note's bend is its own plus its master's.
   Per-note pressure and CC 74 slide. Outside MPE, a channel's bend applies to that channel's notes,
   and polyphonic aftertouch is per-note pressure. The global sources are a 14-bit mod wheel, bend,
   channel pressure and every CC. In MPE only master channels and channels outside every zone feed
   them.
3. **Three parameters, all non-automatable:** `global.mpe` (off by default),
   `global.bendRange` (0–48, default 2) and `global.mpeBendRange` (0–96, default 48). They are in the
   global table rather than a voice-module table, because every registry (plugin, manifest tool,
   tests) is built from that one table, and a second table would be a second build order to keep in
   step. They are parameters rather than private state because they belong in a preset: a patch built
   for a ±48 controller is wrong on a ±2 one.
4. **Bend ranges: the most recent of parameter, RPN 0 and MCM wins.** A parameter change applies to
   every channel and zone. A later RPN 0 or MCM overrides it until the parameter next changes. An MCM
   resets its zone to 2 and 48 as the MPE spec requires, and a controller that wants a different
   range follows the MCM with RPN 0. The parameter is for controllers that send no configuration.
5. **MPE off by default.** With MPE on, channel 1 is a master and channels 2–16 bend ±48 semitones,
   so an ordinary keyboard on channel 2 would bend four octaves. MCMs received while MPE is off are
   kept and take effect when MPE is turned on. Turning MPE on or off releases every sounding note,
   because its channel no longer means what it did.
6. **Hosts.** `supportsMPE()` returns true. AU hosts then send MPE, and the CLAP wrapper advertises the
   MIDI-MPE dialect. VST3 has no MIDI events for controllers; JUCE's VST3 wrapper exposes per-channel
   CC, pressure and bend as hidden parameters (`JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS`, on by
   default), which is how MPE reaches a JUCE VST3. CLAP's native note expressions and VST3's
   `INoteExpressionController` are not implemented (RELIC-018).

**Rejected.**
- *`juce::MPEInstrument` on the audio thread*: it locks on every message.
- *Wrap `MPEInstrument` and accept the lock as uncontended*: an uncontended lock is still a lock,
  `RtMutex` asserts on it in debug builds, and "uncontended" stops being true the first time the GUI
  queries note state.
- *An event queue between router and allocator*: it needs a capacity, dense MPE streams can exceed
  any capacity, and dropping expression silently is worse than calling the sink directly.
- *MPE settings as plugin state outside the registry*: they would miss presets, automation snapshots
  and the manifest check, and would need their own migration path.

**Consequences.** Until the allocator exists, `RelicProcessor` hands events to a sink that drops them
(`TODO(phase-3)`, RELIC-006), so nothing is audible yet. Pedal, RPN, zone and controller state are
live from the first block, and the allocator plugs in without touching the MIDI path.
`relic_midi_tests` covers each rule above, plus a 200,000-message seeded random stream run under
`RtGuard` that checks the sink contract: every note-off, kill and expression names a sounding note,
no id is started twice, and nothing allocates.

---

## ADR-020 — Our own oversampling stages, with JUCE designing the filters

**Date** 2026-12-15 · **Status** Accepted · amends ADR-003's consequences

**Context.** ADR-003 planned to wrap `juce::dsp::Oversampling` for the live IIR path and write our own
FIR for HQ. Reading that class against what the plugin needs turned up three problems:

1. **It couples down to up.** Its stages hold the oversampled data in their own buffers, filled by
   `processSamplesUp`. Synth voices are generated at the high rate and only need downsampling, so
   every block would have to upsample a block of silence to obtain a buffer to render into.
2. **It reports one latency, for the round trip.** A source's path is down only, so in HQ mode the
   host would be told the wrong figure, and the class's integer-latency correction (a fractional
   delay sized for the round trip) would then misalign the source by the difference.
3. **Its stopbands are looser than this product wants.** Its best downsampler stops at 75 dB.
   Stages can be added with custom specifications, so this alone would not have decided it.

Its denormal handling was not a problem: `JUCE_DSP_ENABLE_SNAP_TO_ZERO` defaults to 1. It flushes once
per block where this project's rule 8 asks for a guard in the recursion itself, but that is a matter
of degree.

**Decision.** `relic::dsp::Oversampler` runs its own 2x halfband stages: a polyphase IIR allpass pair
(Live) and a linear-phase FIR (HighQuality), with coefficients from `juce::dsp::FilterDesign`.

- It is built for a use, `Source` or `Effect`, which fixes its path and so its latency.
- `sourceBlock()` hands out a zeroed high-rate buffer without upsampling anything.
- HighQuality pads the path with a short top-rate delay, at most 2^L − 1 samples, so the latency
  is a whole number of host samples. No fractional-delay filter is needed.
- Live reports 0, as ARCHITECTURE §7 specifies. Its real delay, 1.8–5.6 host samples, is exposed
  as `filterDelay()` and recorded in DSP_MEASUREMENTS.md.
- Every IIR register is flushed with `flushDenormal` as it is written.
- The specification is derived from the audio band (DSP_MEASUREMENTS.md): first-stage transition
  0.045, later stages 0.2, stopbands 96 dB Live and 120 dB HighQuality. The FIR is designed for
  123 dB, because the designer was measured to undershoot by up to 1.7 dB.

**Rejected.**
- *Wrapping `juce::dsp::Oversampling` with custom stages and upsampling silence for sources.* It
  works, but it costs an upsample per block for nothing, and it still cannot report a source's
  latency correctly.
- *Our own filter design (elliptic allpass or Parks-McClellan).* JUCE's designers are adequate once
  their shortfall is measured and compensated, and ADR-003 already allows them in core.

**Consequences.** About 400 lines we own instead of a wrapper, all covered by
`relic_dsp_tests "[oversampling]"`: rejection, flatness, exact latency, block-size independence,
denormals and no allocation. Changing factor or mode still means a new `Oversampler`, built off the
audio thread and crossfaded in (`Crossfade`, 20 ms). Wiring that swap into an engine's chain is
Phase 4 work (RELIC-021), since no engine runs at the oversampled rate yet.


---

## ADR-021 — Envelope timing: attack by rate, decay and release by time

**Date** 2026-12-15 · **Status** Accepted

**Context.** An envelope's time parameters are stored in every preset, so what "attack 50 ms" means
cannot change after release without changing how saved sounds play. Two meanings are common:

- *Fixed time.* Each segment takes its set time whatever distance it covers. A legato retrigger at
  0.9 takes as long to reach the peak as one from 0.
- *Fixed rate.* The time is how long the full distance takes; a shorter distance takes less.

An analog RC envelope is neither throughout. Its attack is a capacitor charging toward a voltage
beyond the peak, cut off by a comparator: started higher up, it gets there sooner. Its decay and
release are discharges toward a target, and an exponential covers the same fraction of the way in
the same time from any start: the time constant does not depend on the distance.

**Decision.** `relic::dsp::Envelope` follows the circuit:

- **Attack runs at a fixed rate.** It is the full-distance curve, startLevel to peakLevel, entered
  at the current level. A retrigger from 0.5 with a 100 ms attack reaches the peak in 66 ms
  (measured 3171 samples against 4800, as predicted to the sample).
- **Decay and release take their set time** from wherever they start, including a release from part
  way up the attack.
- **Curves** run from −1 to +1: `shape(k, x) = (1 − e^(−kx)) / (1 − e^(−k))` with `k = curve · ln 1000`.
  0 is a straight line, +1 an RC that would cover 60 dB of the way to its target in the segment's
  time and is aimed so that it lands exactly on the end level. The GUI's editor draws the same
  function, so what is drawn is what plays.
- **Sustain follows a changed level** at the decay's RC rate, with no step.
- **A time changed mid-segment** keeps the level and the fraction already done; the rest takes the
  new time's share. Modulating a time every block therefore neither stalls nor steps a segment.
- **A new gate continues from the current level** by default. `retriggerFromStart` restarts from
  startLevel, which steps the output, for the engines whose original did that.
- **Start, peak and end levels** are parameters, not constants, for the CS-80-style initial and
  attack levels. **Trapezoid mode** (VCS3-style) runs attack, on, decay, off, optionally looping, and
  ignores the end of the gate.

**Rejected.**
- *Fixed time for every segment.* Simpler to state, but a fast legato line would get the same full
  attack on every note, which is not how the instruments being modelled respond.
- *Fixed rate for every segment.* A release from a low sustain would end early, and a release time
  would mean different things at different sustain levels.
- *Linear segments with a separate curve table.* Cheaper per sample at no audible gain: the RC
  recursion is one multiply-add, and it is exact rather than interpolated.

**Consequences.** These meanings are part of the preset format from the first preset on. Engine
parameter specs (Phase 3/4) store times in seconds and curves as −1..+1, and must not rescale them
later. Whether the Dream80 and Matrix VC originals match these defaults in detail (attack overshoot
ratio, trapezoid timing ranges) is checked against their DSP notes in Phases 4 and 8; their per-engine
specifics are parameters, so no change to this envelope is expected.

---

## ADR-022 — A geometric smoother for frequency, and the one-pole called what it is

**Date** 2026-12-25 · **Status** Accepted

**Context.** Phase 1's `ValueSmoother` had a mode named `SampleMultiplicative`, documented as right for
gain and frequency because "equal ratios should take equal time". It was a one-pole approach on the
plain value, which does not do that. Measured on a sweep between 100 Hz and 10 kHz (6.64 octaves), a
10 ms one-pole covers 5.99 octaves in its first time constant going up and 1.42 going down. A cutoff
smoothed that way lurches up and crawls down. Nothing was affected yet: the only parameter using the
mode is master gain, which is smoothed in decibels, where a one-pole is a reasonable choice.

**Decision.**
- The one-pole mode is renamed `SampleOnePole`, with its behaviour unchanged and its documentation
  corrected. Smoothing modes are not stored in presets or the parameter manifest, so the rename breaks
  nothing saved.
- A new `SampleGeometric` mode ramps by a constant ratio per sample and lands exactly on its target in
  the configured time, like `SampleLinear`. Every octave takes the same time in both directions: a
  six-octave ramp stays within 1.7e-6 octaves of a straight line. The ratio is computed in double.
- The registry refuses `SampleGeometric` on a range that reaches zero, at startup. If the smoother meets
  a crossing anyway, it ramps linearly instead of producing NaN.

**Rejected.**
- *A one-pole on the logarithm of the value.* It has the right shape per octave, but costs a `log` and
  an `exp` per sample and never lands exactly, so `isSmoothing()` needs a tolerance again.
- *Keeping the old name for the new behaviour.* Master gain would silently change how it moves.

**Consequences.** Engine parameter specs (Phase 4) use `SampleGeometric` for cutoffs, rates and other
frequency-like values, `SampleLinear` for positions and amounts, and `SampleOnePole` where a value
must be able to approach zero smoothly.

---

## ADR-023 — Analog drift: bounded B-spline wanders, per oscillator and shared

**Date** 2026-12-27 · **Status** Accepted

**Context.** The brief asks for slow random pitch drift, per-voice tuning tolerance and a
temperature-style wander, all seeded. AgeModel already held the tolerance and the drift's depth and
rate, and a per-voice drift phase meant for a periodic drift oscillator that was never written.
Every preset and golden render will depend on what the drift does, so its shape and its seeding
cannot change after release.

**Decision.**
- A wander is a uniform cubic B-spline through points drawn uniformly from -1..1, one new point per
  segment (`DriftSource`). It never leaves -1..1, so a depth in cents is a ceiling, not a typical
  value; it is continuous in slope and curvature; and its RMS, autocorrelation and crossing rate
  are derived, then measured.
- A rate means upward centre crossings per second, which is what "one wander every 12 seconds" says.
  The segment length follows from a measured constant (0.19522 crossings per segment).
- Each oscillator of each voice has its own wander; one slower thermal wander is shared by the
  unit. `AnalogDrift::pitchOffsetCents` adds them to AgeModel's tolerance, with Age scaling all three.
- Position is an integer count of samples, and the wanders advance with time, from `prepare` or
  `reset`, whatever the voices are doing. A render is the same at any block size.
- Streams are seeded by name through `unitStreamSeed`, now shared by AgeModel and AnalogDrift, so
  adding a stream later changes none of the existing ones.
- Engines apply the offset once per block. At Age 100 it moves at most 0.0095 cents per 128-sample
  block at 48 kHz.
- AgeModel's per-voice drift phase is removed: seeded wanders already differ between voices, and
  an accessor nothing uses would only invite something to start depending on it.

**Rejected.**
- *A sine LFO per voice with a random phase.* Periodic, so a held chord's beating repeats exactly.
- *Filtered gaussian noise.* Unbounded, so a depth could only be a typical value, and occasional
  large excursions would sound like a fault.
- *Catmull-Rom through the random points.* It passes through them, but overshoots between them.
- *Warm-up after power-on.* A session's first take would sound different from its second.
- *The exponential converter's temperature dependence (high notes drifting more).* Physically
  right, but it needs a reference note and another invented magnitude; it can be added later as a
  further named stream without changing these.

**Consequences.** Engines call `advance` once per block and add `pitchOffsetCents` to each
oscillator's pitch. A whole 8-voice, 4-oscillator unit costs about 3.4 ns per host sample on the
local machine (docs/PERFORMANCE.md).

---

## ADR-024 — The diode ladder's cutoff is its self-oscillation frequency

**Date** 2026-12-27 · **Status** Accepted

**Context.** In the transistor ladder the section frequency, the -12 dB point and the
self-oscillation frequency are all the same frequency. In the diode ladder they are not: the
coupled stages spread the poles, the -180 degree point sits at sqrt(10/7) = 1.195 times the
section frequency, and the response there is 25.3 dB down. A "cutoff" control has to mean one of
them, and presets will store it.

**Decision.** Cutoff is the frequency the linear loop self-oscillates at. The section coefficient
is tan(pi fc / fs) / sqrt(10/7), which under the bilinear transform puts the linear oscillation
exactly at fc at any sample rate. Above the threshold the saturating loop runs flat of that, by an
amount set by the resonance and not by pitch or drive (docs/DSP_MEASUREMENTS.md).

**Rejected.**
- *Cutoff as the section frequency.* Simplest, but a resonant diode ladder would then play 3.1
  semitones sharp of its setting before saturation even starts.
- *Cutoff as the -3 dB point.* It moves with resonance, so it is not a property of the filter.
- *Correcting the saturated pitch.* The offset depends on how far past the threshold the
  resonance is, so correcting it would mistune the linear response everywhere below.

**Consequences.** The Matrix VC engine's resonance range decides how flat full resonance plays;
its DSP notes record the choice.

---

## ADR-025 — Engine interface v1, explicit generated registration, and Dream80's first scope

**Date** 2026-12-27 · **Status** Accepted

**Context.** The first engine needs the engine interface (ARCHITECTURE.md §3), a voice allocator to
drive it, a way for engines to register without core edits (brief §3), and the host parameter
layout that includes them (ADR-002). The user asked for a playable build as soon as possible, ahead
of the modulation system (Phase 3), so the interface has to work before a `ModulationContext`
exists.

**Decision.**

- *Voices.* `VoiceAllocator` (`core/voice`) is the `MidiRouter`'s `NoteSink` and drives a
  `VoiceTarget` by slot: poly with a steal order (silent, then released on the same note, then
  released, then held, oldest first within each), mono with last-note priority, legato, and unison
  with up to 8 voices per note spread in pitch and pan. A layout change (mode, voice count, unison)
  releases every note. Engines never see notes.
- *Engines.* `Engine` (`engines/EngineBase`) is a `VoiceTarget` plus `describe()`, `prepare()`,
  `reset()`, `beginBlock()` and `render()`, which adds into stereo spans at the engine's own
  (oversampled) rate. Until Phase 3 `beginBlock` takes an `EngineBlockContext` (tempo, transport,
  mod wheel, channel pressure) instead of a `ModulationContext` (RELIC-027).
- *Registration.* Each engine's `.cpp` has one `RELIC_REGISTER_ENGINE(<Name>Engine)` line, which
  defines a registration function; `relic_add_engine(<Name>)` in `source/engines/engines.cmake`
  records the engine, and `relic_finalise_engines()` generates `registerAllEngines()`, which calls
  each one. The plugin, the tools and the tests call it through `addHostParameters()`, the one
  function that builds the host parameter layout (globals, then each engine's parameters in id
  order).
- *Per-engine voice parameters.* An engine's own oscillators, filter, envelopes and voice LFO are
  `engine.<id>.*` parameters. The brief's shared modulation sources stay Phase 3.
- *Global voice settings.* `global.voices` (1 to 32, default 8), `global.glide`, `global.unison`
  (Off/2/4/8) and `global.unisonDetune` are appended to the global table.
- *Dream80, first scope.* One layer of the CS-80's voice: three oscillators (saw, pulse, sine, 32'
  to 1'), noise, a series high-pass, one of the four measured filter models, amp and filter
  envelopes, velocity, per-note and channel pressure to cutoff, one LFO to cutoff with mod-wheel
  vibrato, pitch bend, Age and drift. 2x oversampling, live mode. docs/DSP_NOTES/Dream80.md has
  what is modelled and what is not.

**Deviation from the brief.** Brief §4.1 asks for "a static registrar in each engine's .cpp file".
That was ADR-010's whole-archive plan, and it failed at the first engine: whole-archive linking
also forces in every object of the engine's library, including its copy of the JUCE module
objects, which collide with the consumer's own (duplicate `juce_audio_formats` symbols at the first
link). Static registrars also run in an unspecified order across translation units. The generated
call keeps what the brief wants, adding an engine without editing core code: one macro line in the
engine and one line in `engines.cmake`, which is the "one registration line" of ARCHITECTURE.md §3.
It needs no linker flags on any platform, and the parameter layout's order is fixed by the factory's
sort by id, not by link order.

**Rejected.**
- *Keep whole-archive and strip JUCE from the engine libraries.* Engines use `juce_dsp` (filter
  design), so the objects would still be pulled in through it.
- *A hand-written `registerAllEngines()` list in core code.* Every new engine would edit core code,
  which the brief forbids.
- *Dream80's dual layer, ring modulator, ribbon and the CS-80 envelope levels now.* The user asked
  for a playable build first; these are Dream80's own later scope (RELIC-029), and none of them
  changes the interface.

**Consequences.** ADR-010's whole-archive requirement no longer applies; CMake 3.25 stays. A new
engine's class must be named `<Name>Engine` for `relic_add_engine(<Name>)`, which the generated
call relies on; a mismatch fails at link time with the missing function's name.

---

## ADR-026 — The mod matrix: routing as state, offsets in normalised units, loops disabled per slot

**Date** 2026-12-27 · **Status** Accepted

**Context.** Phase 3's matrix (ARCHITECTURE.md §5) needs a host-parameter surface, a saved form for
routing, a unit for "amount" that means the same on every destination, and an answer to
meta-modulation loops. All four are hard to change once projects and presets exist.

**Decision.**

- *Host parameters.* Only the fields a user automates are host parameters: `mod.slotNN.amount`
  (-100 to 100 %, smoothed over 20 ms, itself a destination) and `mod.slotNN.bypass`, NN = 01 to 32,
  then `macro.1` to `macro.8` (0 to 100 %). They are appended after the engines' parameters. A slot's
  source, via, destination, curve, polarity, lag and clamp are routing, saved with the state by
  string id, never by enum value.
- *Units.* A slot's output is an offset in units of its destination's normalised range: amount
  100 % and a full-scale source move any destination from its bottom to its top, whatever its skew
  or unit. The modulated value is the host value plus the summed offsets, clamped to the range.
  Host values never move.
- *Shaping.* Polarity maps the source first (as-is, forced 0..1, or forced -1..1); the curve shapes
  the magnitude and keeps the sign; via multiplies; the clamp limits; the lag (a one-pole stepped
  per control tick) smooths what is left.
- *Meta-modulation.* A destination may be another slot's amount. Each slot targets at most one
  other, so a loop is found by following targets. A slot on a loop is disabled and reported with
  the slot it loops through; slots that only feed a loop, or that it feeds, keep working. The rest
  are ordered by Kahn's algorithm, lowest slot first among equals, so the same routing always
  compiles the same plan. The GUI refuses a loop as it is made (`wouldCreateCycle`); the compiler's
  check covers routing that arrives some other way, such as an old preset.
- *Scope.* A slot is per voice if its source or via is, or if a per-voice slot modulates its
  amount. A per-voice slot on a global destination follows the most recently started voice.
- *Rate.* Evaluation is at the engine's control rate (for Dream80, every 8 samples at the engine
  rate). Audio-rate destinations are RELIC-032.
- *Sources.* Only sources that compute a value exist: the engine's Env 1, Env 2 and LFO 1, velocity,
  key, MPE pressure, slide and bend, note random, unison spread, the 8 macros, mod wheel, pitch
  bend and channel aftertouch. The other sources in ARCHITECTURE.md §5.1 arrive with their
  modulators (RELIC-031) instead of sitting in a picker doing nothing.

**Alternatives rejected.** All slot fields as host parameters: about 300 automation entries, most
of them enums whose meaning changes when a preset loads. Amount in the destination's own unit
(cents, Hz): every slot would need a per-destination range, and one amount could not be moved to
another destination without rescaling. Rejecting the whole routing when it has a loop: one bad slot
in an old preset would silence the other 31.

**Consequences.** 72 host parameters are added (126 in all). Routing changes need no new host
parameters. Moving a slot to a destination with a narrower or skewed range changes what an amount
sounds like, which is the price of one unit for all destinations.

**Addendum (wiring, same date).** The engine owns the matrix's cadence: `ModulationContext` carries
a `ModMatrix*`, and at each control tick the engine calls `tick()`, writes its own sources into
each voice's `VoiceModSources`, calls `evaluateVoice()`, and applies the offsets to its own
parameters before using them. Core stays engine-agnostic: an engine decides which of its
parameters it applies offsets to, and every parameter it marks `isModDestination` must respond.
Two additive core changes came with it: `VoiceStart::unisonPosition` (the `unisonSpread` source,
independent of the pan spread) and `NoteExpression::bend` (the `mpe.bend` source, independent of
the bend range). The processor owns the routing, compiles it on the message thread, and hands the
plan over by pointer exchange; the audio thread adopts it only when the `ReleasePool` has room to
retire the plan it replaces, so a retirement can never fail after the swap. Saved state gains a
`modulation` section, written only when a slot is routed, so a state without one is byte-identical
to a state from before the matrix.

**Addendum (the matrix editor).** The editor reaches the routing through a third interface,
`gui::ModulationAccess` (routing, a change counter, each slot's problem, loop checks and the list of
destinations), beside `ParameterAccess` and `AudioTap`; the plugin implements it over the processor
in `HostModulationAccess`, and the GUI kit links `relic_modulation` only for the routing's plain
types and the loop check. One `gui::ModMatrixModel` is shared by the list, the node graph and the
knobs, so the three can never disagree. Decisions taken with it:

- *The list shows the slots in use, not 32 fixed rows.* The reference design has four rows; a
  scrolling list of the used slots keeps all 32 reachable without empty rows to step over, and the
  first empty row below them is where a new slot starts.
- *Routing edits are undoable; parameter edits are not yet.* Each edit records the routing and every
  slot's amount and bypass together, so one undo of CLEAR restores all of it. Undoing knob moves is
  the separate question of RELIC-016, and an amount drag is a host gesture, which the host's own
  undo already covers.
- *A route made from a knob starts at +25 %.* Audible at once, without throwing the sound across its
  range on the first click.
- *The ring shows reach, not the live value.* The live value needs audio-thread telemetry
  (RELIC-034).
- *An edit that would make a loop is refused in the editor* as well as disabled by the compiler, so
  the menu can show it greyed rather than let the user make a slot that does nothing.

---

## ADR-027 — The FX rack: slots that own the dry path, bypassed by default, effects as slot state

**Date** 2026-12-29 · **Status** Accepted

**Context.** Phase 6 needs the rack's host parameters, a saved form for which effect sits in which
slot, a click-free way to bypass, mix and swap effects, and a way for the editor's knobs to show an
effect's own units when the host sees only generic slot parameters (ADR-007). The parameter ids and
the saved form are permanent once projects exist.

**Decision.**

- *Host parameters.* For slots 1 to 8, in order: `fx.slot<N>.bypass` (bool), `fx.slot<N>.mix`
  (0 to 100 %) and `fx.slot<N>.p01` to `.p16` (each linear 0 to 100 %), appended after the
  modulation block, last. Every one but bypass is a global modulation destination. An effect maps
  its parameters onto `p01..` in descriptor order through its own ranges; the slot parameter's
  normalised value *is* the effect parameter's normalised value. Numbering from 1 follows
  ARCHITECTURE.md's own example (`fx.slot3.p05`).
- *Defaults.* Every slot starts bypassed, so a fresh plugin and every state from before the rack
  sound exactly as the engine alone. The default layout is BBD chorus, tape delay, plate, then five
  empty slots: the effects the editor's panels show. A slot's mix and `pNN` defaults are those of
  the effect it starts with (slots 4 to 8: 100 % and 50 %).
- *Effect types are state, not parameters.* Saved state gains an `fx` section listing the eight
  slots' effect ids, written only when the layout differs from the default, so an untouched state
  keeps the bytes it had before the rack. A state without the section loads the default layout; an
  id this build does not have leaves its slot empty.
- *The slot owns the dry path.* An effect processes a copy of the block and returns 100 % wet; the
  slot blends `dry + w (wet - dry)`, with `w` = mix x (not bypassed) x swap gain, each ramped per
  sample over 10 ms. Bypass is a mix of zero, not a separate switch, so turning it on and off never
  steps the output. A bypassed slot that has finished ramping out does no work, and its effect is
  reset before it is next heard, so it never replays a stale tail.
- *Changing an effect* is the §8 swap protocol: the message thread builds and prepares the new
  effect and hands it over by atomic pointer exchange; the audio thread adopts it at a block start,
  fades the old effect out and the new one in, and retires the old one and the hand-over box through
  a `ReleasePool`. It adopts only when the pool has room for every retirement the swap will cause,
  so a retirement can never fail after the exchange. A swap in a silent slot completes at once.
- *Placement.* The rack runs at the host rate after the engine's downsampler and before the master
  gain, so the gain scales the effects' tails. A mono output runs the rack on the output and a copy,
  then folds back.
- *The editor presents an effect parameter, not a slot parameter.* A control's catalogue entry may
  name an effect and one of its parameters; its binding then formats, parses, steps and lists
  choices with that parameter's range, unit and choices. Its "on" LED binds to bypass with an
  `inverted` flag. The GUI kit links `relic_fx` for the descriptors only.

**Consequences.** One host parameter list serves every effect, at the price of generic names in the
host's automation list and in the matrix's destination menu ("FX 1 Param 3"): making those
effect-aware needs the slot layout at the processor's parameter objects and is logged as RELIC-037,
with the editor's type menus, the delay's sync control and the bottom-dock rack view. While a swap
fades the old effect out, the slot's parameters may already hold the new effect's values, read
through the old effect's ranges, for up to 10 ms. The editor's panels assume slots 1 to 3 hold
their default effects until the type menus exist. Reordering, the parallel split and FX-exported
modulation sources are RELIC-039; the remaining units and the tape delay's multi-head mode are
RELIC-038.

**Rejected.** *Per-effect host parameters* (each effect's own named parameters): the list would grow
with every unit and every slot, and a project's automation would point at parameters that disappear
when a slot changes type; ADR-007 already rejected it. *Bypass as a hard switch with a fade in the
effect*: every effect would carry its own copy of the same ramp, and a slot with no effect would
have nothing to fade. *Constructing the new effect on the audio thread at adoption*: allocates and
runs constructors on the audio thread, which the rules forbid.

---

## ADR-028 — Presets: one format with host state, an embedded factory bank, favourites beside the user's files

**Date** 2026-12-30 · **Status** Accepted

**Context.** Phase 7 needs a preset file format, somewhere for the user's presets and favourites,
a factory bank that ships inside the plugin, and a way for the editor to load, save and browse
without seeing the processor (ADR-018). Preset files, their folder and the favourites file are
permanent once users have them.

**Decision.**

- *A preset is a saved state with a `preset` block.* The same JSON the host state carries
  (ARCHITECTURE.md §9, ADR-011): `schemaVersion`, `pluginVersion`, then `preset` (name, author,
  engine, category, character and genre tags, description), parameters, modulation and the effect
  layout. Presets are written pretty and always list all eight effect slots, so a preset's file
  says what it sounds like on its own. A host state carries the block too, so a project reopens
  with the preset's name; a state from before presets has none and loads as an unnamed sound
  ("Init" in the field). One serializer, one migration chain.
- *The factory bank is embedded in the binary* (`relic_factory_bank`, from
  `resources/presets/factory/<engine>/*.json`), so a plugin bundle cannot lose it and no installer
  step writes it. Keys are `factory:<engine>/<file>` and never change.
- *The factory files are generated, not hand-edited.* `tools/relic_factory_presets` builds each
  patch from `tools/presets/<Engine>Bank.h`, where settings are written in their own units (Hz,
  seconds, %), through the registry and the serializer the plugin uses. A test loads every factory
  preset and checks the plugin writes the identical file back, so a file cannot drift from what the
  plugin would save.
- *User presets are plain files* in a per-platform folder: `~/Library/Audio/Presets/Relic` on
  macOS (Apple's convention for audio presets), `Documents/Relic/Presets` on Windows,
  `~/.config/Relic/Presets` on Linux. Subfolders are scanned; a file that does not parse is
  skipped and reported, never half-loaded. Keys are `user:<relative path>`.
- *Favourites are a list of keys* in `favourites.json` in the user folder, so factory files are
  never written and a favourite survives a reinstall.
- *Loading a preset is a state load.* It goes through the same path as the host's
  `setStateInformation`, then tells the host which parameters changed, so automation lanes and the
  generic editor follow.
- *The editor reaches presets through `gui::PresetAccess`*, a fourth interface beside parameters,
  the audio tap and routing. Selecting in the browser loads at once (audition); cancelling restores
  the full state captured when it opened.

**Consequences.** Every preset change is a full state replacement, so a preset can never leave
part of the previous sound behind. A preset saved by a newer plugin with a higher `schemaVersion`
fails to load with a message rather than loading partly. Moving the user folder later needs a
one-time copy. Undo of a preset load and A/B compare (§8.4) are still to come: both are state
snapshots, and the capture/restore pair the browser uses is the piece they share (RELIC-040).

**Alternatives rejected.** *JUCE's program list as the preset mechanism*: hosts treat it
inconsistently, it has no tags or folders, and it would make every preset a host-visible program
change. *Factory presets as files installed beside the plugin*: one more thing an installer can
fail to do, and a user can edit or delete them. *Favourites as a flag in each preset file*: would
write to factory files, which then differ from the shipped bytes.

## ADR-029 — Effects hear the host block's note-ons

**Date** 2026-12-30 · **Status** Accepted

**Context.** The brief's Ducker is "MIDI- or sidechain-triggered". An effect sees only audio and
`EffectContext` (tempo, transport), so it cannot key from notes. The processor already walks the
block's MIDI in time order to split the engine's render; the rack splits a host block longer than
its prepared maximum into chunks, so a position within the block is not a position within the span
an effect is handed.

**Decision.** `EffectContext` gains `noteOns`, a span of the block's note-on positions in samples
from the block's start, ascending, and `blockOffset`, where the span handed to `process()` starts
within the block. The processor records every note-on (status `0x9n`, velocity above zero, any
channel) into a fixed 256-entry array it owns while it walks the MIDI, and the rack copies the
context per chunk with `blockOffset` advanced. An effect reads `noteOns[k] - blockOffset` and acts
on those that land in its span. Nothing is allocated; past 256 note-ons in one block the rest are
not seen by the effects (no engine plays that many at once).

**Consequences.** Effects key from notes sample-accurately at any host block size and any rack
chunking; a test compares a rack that takes a block whole with one that splits it into 64s. Every
existing effect ignores the new fields. A sidechain audio input remains RELIC-043, and note-offs,
velocities and channels are not passed until an effect needs them.

**Alternatives rejected.** *Pass the MIDI buffer itself* — JUCE types in the core rack, against
ADR-003, and every effect would re-parse it. *A per-effect MIDI queue filled by the processor* —
more storage and a second contract for the same information. *Trigger at block starts* — up to a
block late, audible at large buffers.

---

## ADR-030 — Effect type menus choose slot state; panel knobs follow the slot's effect by position

**Status:** accepted (Phase 6)

**Context.** The editor's DELAY and REVERB panels show FX slots 2 and 3. Which effect a slot holds
is state, not a host parameter (ADR-007, ADR-027), and until now the panels assumed each slot held
its default effect, with DELAY TYPE, REVERB TYPE and SYNC unbound (RELIC-037). With five delay and
reverb units built, the menus are how a user reaches them.

**Decision.**
- A fifth editor-to-plugin interface, `gui::EffectSlotAccess` (slot type, set it, a version to poll),
  beside the four of ADR-018. The plugin implements it over `RelicProcessor::setFxSlotType`, which
  already builds the effect off the audio thread and publishes it through the swap protocol.
- A type menu lists the effects of its panel's category (Delay, Reverb) in registration order, plus
  the slot's own effect when a preset put one of another category there. A change is one step on
  the editor's undo history, shared with the mod matrix, so Cmd/Ctrl+Z walks back through both.
- A control on `fx.slot<N>.pNN` presents parameter N of whatever effect the slot holds: the binding
  finds the effect parameter by position, not by name. The slot's parameters are not touched when
  the effect changes. This is why the delays and the reverbs keep a common order for the panel's
  knobs (Time, Sync, Feedback, Low Cut, high cut; Pre-Delay or Drip, Size or Length, Decay, Damping
  or Tone), chosen when they were built.
- SYNC is the slot's ten-step Sync parameter. Its LED is lit off the first step ("Off"); switching
  it on returns to the last note value, a quarter note the first time. While it is lit the TIME
  knob moves to the Sync parameter and sets the note value; it never moves mid-drag.

**Alternatives rejected.**
- A host parameter per slot for its type: ADR-007 already rejected it (a structural change by
  automation, and a type whose meaning shifts as units are added).
- Resetting a slot's parameters to the new effect's defaults on a type change: it would turn one
  menu change into many parameter writes the host records, and make undo restore them too. Keeping
  the values is also what the processor and presets already do.
- A separate note-value knob for SYNC: the design has one TIME knob and a SYNC LED; moving TIME
  between the two parameters gives both without a layout change.

**Consequences.** Every effect panel follows its slot within one poll of a preset load or a change
from elsewhere. The plain host automation names stay generic (RELIC-037). Effects of other
categories in slots 2 and 3 show their parameters 1, 3, 4 and 5 (and 2 on the reverb) on the
panel's knobs, under the panel's captions.

## ADR-031 — Dream80's touch, high-pass resonance, envelope levels, glissando and ribbon

**Status:** accepted (Phase 4, RELIC-029 first part)

**Context.** The first playable Dream80 (ADR-025) left out several of the original's
performance and voicing controls. Eight parameters add them. Existing projects and the factory
bank must sound exactly as before, and every new id is permanent once released.

**Decision.**
- Eight parameters appended to `dream80::params()`, after `lfo.wheelVibrato`:
  `hpf.resonance`, `fenv.initial`, `fenv.attackLevel`, `pressure.level`, `pressure.pitch`,
  `glissando`, `ribbon`, `ribbon.range`. Every default leaves the sound as it was (resonance 0,
  initial level 0, attack level 100 %, no pressure to level or pitch, glissando off, ribbon
  centred), and the engine adds exact zeros and multiplies by exact ones at those defaults.
  Verified: the default patch and all 25 factory presets render to the same bits as before.
  Presets store only values that differ from the defaults, so no factory file changes.
- **High-pass resonance** maps 0 to 100 % exponentially onto Q 0.7071 (the previous fixed
  Butterworth Q) to 8, a peak that never self-oscillates. A design choice, not a measurement.
- **Initial and attack levels** are the filter envelope's `startLevel` and `peakLevel`
  (ADR-021). A voice at rest sits at the initial level and starts its attack from there; the
  release ends at zero. A voice still sounding is retriggered from its current level, as before.
- **Pressure to level** is a swell, gain 1 + amount x pressure (at most +6 dB), smoothed by a
  one-pole of 5 ms per control tick. The alternative, a level that pressure restores from a cut,
  would make a patch silent until pressed; rejected as a surprise in a default-off control.
- **Pressure to pitch** is +-2 semitones at full pressure; the **ribbon** is a smoothed parameter,
  -100 to +100 % of a range of 0 to 12 semitones, applied to every voice. As a parameter it is
  automatable, MIDI-learnable when that exists, and a mod destination.
- **Glissando** rounds the gliding pitch to whole semitones counted from the target note, so a
  detuned unison voice steps around its own detuned target.

**Consequences.** The engine interface and core are unchanged. The ribbon is not yet a
mod-matrix source: engine-supplied sources are three fixed slots, and engine-named native sources
are a core extension deferred to Matrix VC, which needs them too (RELIC-046). The editor has no
place for these parameters in the reference layout (RELIC-045).

## ADR-032 — Dream80's second layer is a lighter channel; the ring modulator's envelope sweeps its speed

**Status:** accepted (Phase 4, closes RELIC-029)

**Context.** The original voice is two identical channels mixed at the output. Dream80's layer 1
is three oscillators, noise, a high-pass, one of four low-pass models and two envelopes. A second
copy of all of it would roughly double the voice's cost, which the brief's budget case cannot
absorb (PERFORMANCE.md). The ring modulator is the original's other missing voice element.

**Decision.**
- **Layer 2** is one oscillator (its own range, wave and fine tune; the shared pulse width) through
  its own 12 dB state-variable low-pass and its own ADSR, mixed with layer 1 before the velocity,
  kill and output gain. Its cutoff is layer 1's final cutoff (envelope, key tracking, pressure, LFO
  and Age included) offset by its **brilliance**, ±48 semitones; it has its own resonance. It
  drifts as the voice's fourth oscillator. Its level is independent of layer 1's filter model: it
  is scaled by kVoiceGain over layer 1's trimmed gain, so a sine plays at the same level through
  either layer.
- Layer 2's envelope is gated only when the layer is on at the note; a voice ends when both
  layers' envelopes have ended. So with layer 2 off a voice ends exactly when it did before, and a
  voice whose layer 2 is switched off mid-note still finishes.
- Its starting phase comes from a stream of its own (`dream80.layer2`), so the noise and layer 1
  streams, and every existing render, are unchanged.
- The **ring modulator** multiplies the voice by (1 − depth) + depth · sin(2π f t), after both
  layers. f is 1 Hz to 2 kHz, swept by an attack-decay envelope (the trapezoid mode with no hold
  and no loop, so it ignores the note's end) by ±48 semitones. Depth is a continuous mix; with
  depth 0 and unmodulated the stage is skipped entirely.
- Sixteen parameters, appended after `ribbon.range`; all off or neutral by default.

**Rejected.** A full second channel (twice the CPU for a layer most patches leave off), and a
ring modulator between the two layers (the original's modulates the voice by its own oscillator).

**Consequences.** Dream80 now covers every element of the original's voice listed in its DSP
notes, with the approximations stated there. Verified: the default patch and all 25 factory
presets render bit-identically; with both new parts on, eight voices cost about 170 ns per host
sample more than three oscillators (PERFORMANCE.md). The editor has no controls for them yet
(RELIC-045).


## ADR-033 — Every engine is built up front; switching is a faded index swap; engines keep their own state

**Status:** accepted (Phase 8, partly closes RELIC-028)

**Context.** Matrix VC is the second engine, so the plugin must switch between engines, and the
pin matrix is the first engine state that is not a parameter: 256 pins as host parameters would be
256 automation lanes whose meaning changes with every patch. ARCHITECTURE.md §8 asks that anything
structural be built off the audio thread and never constructed or destroyed on it.

**Decision.**
- **Switching.** The processor constructs every registered engine in its constructor and prepares
  them all in `prepareToPlay`. `selectEngine (id)` stores an index in an atomic. At each block start
  the audio thread compares it with the active index; if they differ it fades the engine output to
  zero over `kEngineFadeMs` (10 ms) at the engine's rate, then, at the next block start, resets the
  old engine and the voice allocator, makes the new engine the allocator's target, applies its
  voice settings and fades back in. Notes still held at the swap start again on the new engine
  (amended below). Nothing is allocated, constructed or destroyed on the audio
  thread, so the `ReleasePool` is not needed for this.
- **Shared settings.** One oversampler and one mod matrix serve every engine, so all engines must
  declare the same `defaultOversamplingLog2` and `controlInterval` (asserted in `prepareToPlay`
  and checked by a test). The matrix is prepared for the largest `maxVoices`.
- **Engine state.** `Engine` gains `getState`, `setState (state, version)`, `resetState` and
  `pinMatrix`. An engine with nothing beyond its parameters keeps the defaults. An engine's state
  at its default is no state: `getState` returns void, so it writes nothing.
- **Saved form.** The project and preset JSON gain two optional keys, written only when needed:
  `"activeEngine": "<id>"` when the engine is not the first registered (Dream80), and
  `"engineState": { "<id>": { "version": n, "state": ... } }` for engines whose state is not the
  default. A project saves every engine's state; a preset saves only its own engine's. Loading
  sets the engine without notifying the host, then gives each engine its saved state or resets it.
  So every Dream80 project and preset from before this resaves byte for byte (tested).
- **Init** keeps the current engine and resets its state.
- **Matrix VC's pins** are a `PinMatrix` (engines/EngineBase): atomic floats the editor writes and
  the engine compiles into per-column lists when its version moves, at a block start.

**Abstraction audit (CLAUDE.md, "Adding an engine").** Adding Matrix VC changed one thing under
`source/core/`: `StateStore` gained the two optional keys above. That is the abstraction being
fixed, not an engine special case: the brief's engine interface (§4.1) always had engine-local
state with its own version, and the core had nowhere to keep it. Nothing in core names an engine.
The next engine should need no core change; if Sixteen Steps does, this ADR was wrong.

**Rejected.**
- *Construct the new engine on demand off the audio thread and publish it by atomic pointer,
  retiring the old one through the ReleasePool.* It saves the memory of idle engines, but that
  is measured at 53 KiB for Dream80 and 38 KiB for Matrix VC at 32 voices, and it would make a
  switch wait for a background prepare. Revisit if an engine's footprint grows by an order of
  magnitude (a sample-based engine would).
- *Pins as host parameters.* 256 automation lanes, most meaningless for most patches.
- *An engine-selector host parameter.* Automating an engine change mid-song would drop every
  note; hosts that automate it by accident would do so silently. It stays saved state, as the
  brief's preset section implies.

**Consequences.** MODEL can be bound to `selectEngine` (RELIC-028 editor part). The
`global.oversampling` setting is still to come; with it the oversampler is rebuilt for every engine
at once (RELIC-028 stays open for that).

**Amendment (Matrix VC presets).** As first written, the swap dropped held notes "by design". The
factory bank's test found what that costs: a preset that changes engine, loaded with a chord in the
same block (as a host's program change with its first note does), went silent, because the chord
reached the old engine during the fade and was dropped with it. A `HeldNotes` tracker in the plugin
now sits between the MidiRouter and the allocator, and at the swap the notes still held, sustain
pedal included, are sent to the new engine with their latest expression. The new engine's voice
settings are applied before the replay, since a change of voice count releases every note (the
same test found that too, as a 32 dB drop on Dream80 presets loaded after a Matrix VC one).

**Each engine's own polyphony.** `global.voices` is now capped at the engine's `nativeVoices`
unless `global.extendedVoices` is on, when the cap is `maxVoices` (brief §1). Before, Extended
Voices existed but did nothing, and Matrix VC played 8 voices where its default is 2. No preset set
either parameter, so no saved sound changes. The editor's voice count display can read
`RelicProcessor::soundingVoiceCount()`.

---

## ADR-034 — Engine views: each engine brings its own panels, registered like engines; MODEL chooses

**Status:** accepted (Phase 8, Matrix VC editor)

**Context.** The reference design is one engine's layout: three oscillators, an LFO, a filter, two
ADSR envelopes and a filter display. Matrix VC has none of those as such. It has three different
oscillators, a diode filter, a trapezoid envelope, a joystick and a 16 x 16 pin matrix, and its
sound is mostly in the pins. The brief and ARCHITECTURE.md §11 give each engine its own view in
`gui/engine_views/<Id>`, "self-registered by engine ID", and adding an engine must need no edit to
shared code. Until now nothing implemented that: the editor was Dream80's panels and MODEL only
named the engine.

**Decision.**
- `gui::EngineView`: a view says which canvas regions it takes (left column, filter display, right
  column), builds its panels from the kit at fixed places from its own layout header, and may
  provide an engine page. The voice panel, the mod list, the scope, the mod graph, the effects and
  the header are the shell's and stay.
- Views register like engines (ADR-025): `RELIC_REGISTER_ENGINE_VIEW("matrixvc", MatrixVCView)` in
  the view's .cpp, and `relic_add_engine(<Name>)` builds `source/gui/engine_views/<Name>` when it
  has a CMakeLists.txt. `relic_finalise_engines()` generates `registerAllEngineViews()` into a
  separate `relic_engine_views` library, linked with `relic_link_engine_views()`, so what links
  only engines (the preset tool, engine tests) never pulls in the GUI.
- MainView builds every registered view once, whether or not its engine is selected, and binds its
  controls with the rest: every control exists for binding, the tests and the review document.
  It shows a view's panels while its engine is selected and hides the built-in panels of the
  regions the view takes. An engine with no view gets the built-in panels, which are Dream80's.
- `gui::EngineAccess` is the editor's sixth interface (ADR-018): the engines, the selected one,
  selection, a version that changes with any switch, and each engine's pins as `gui::PinAccess`.
  The plugin implements it over the processor (`HostEngineAccess`); a pin edit calls
  `RelicProcessor::notifyEngineStateEdited()` so the host marks the project changed.
- MODEL is a menu of engines. Choosing one selects it and swaps the panels at once; an engine
  whose view has a page opens on it, because a modular engine's pins are where its sound is. An
  engine change from elsewhere (a preset, a state load) swaps the panels on the next 30 Hz poll
  and opens no page.
- `PinMatrixGrid` (`components/`) is the reusable patch panel for any modular engine: click to place
  or remove, drag for level, wheel, a menu of levels, full keyboard control, a disc for a positive
  pin and a ring for a negative one (sign by shape, not only colour), and every edit one step on the
  editor's undo history.

**Rejected.**
- *Show every engine's controls in one layout, greying out the other engine's.* Twice the controls,
  most of them dead at any moment, and still no place for 256 pins.
- *Pins in the shared mod matrix.* They are a different thing: fixed sources into fixed
  destinations inside one engine's voice, at audio rate, saved as engine state (ADR-033). The mod
  matrix is the plugin-wide modulation system.
- *Move Dream80's panels into `engine_views/Dream80` now.* It is the right end state, so that no
  engine is special, but it moves 13 files and every Dream80 GUI test for no change a user sees.
  Logged as RELIC-047.

**Consequences.** Adding an engine's editor is a folder under `gui/engine_views` with a
CMakeLists.txt, a layout header and a view, and nothing else: the Matrix VC view changed no shared
panel. What did change in shared code is general mechanism: `EngineView`, `EngineAccess`,
`PinMatrixGrid`, MODEL as a menu, and MainView's region swap. Dream80's panels remain the built-in
default until RELIC-047.

---

## ADR-035 — A step sequencer's pattern is engine state, in a second PinMatrix

**Status:** accepted (Phase 8, Sixteen Steps)

**Context.** Sixteen Steps has a step sequencer: 16 steps of three control-voltage rows and a gate
row, 64 values. Like Matrix VC's pins (ADR-033), they are structural and meaningless to automate one
by one: as host parameters they would be 64 automation lanes, and presets would need them anyway.
The editor must edit them while the audio thread plays them, and the preset tool must write them.
`Engine` offered one shared table, `pinMatrix()`, and it was taken by the engine's patch.

**Decision.**
- `Engine` gains `stepPattern()`, returning a `PinMatrix*` or null, beside `pinMatrix()`. Its rows
  are the pattern's lanes and its columns its steps; each cell is −1..1, atomic, versioned, written
  by the editor and read by the engine at a block start when its version changes: exactly the
  pins' contract. Nothing new is needed to share it between threads.
- The engine saves it in its own state (`getState`), beside its pins, each written only when it
  differs from its default, so a default pattern saves nothing. `setState` reads both into scratch
  tables first and refuses the whole state if either fails, changing nothing.
- A gate is a cell above ½. Storing it as a value rather than a separate bit array keeps one table
  type and lets the editor draw the gate row with the same component.

**Rejected.**
- *Host parameters for each step.* 64 automation lanes per engine, renamed by every pattern.
- *Put the pattern in the pin matrix's spare rows.* The patch uses all 16 rows; and it would mix
  two unrelated things in one saved table.
- *A dedicated `StepPattern` class.* It would duplicate `PinMatrix` exactly: a bounded, atomic,
  versioned, named grid. The name `PinMatrix` is the one cost: a pattern is not pins.
- *A general list of named engine tables.* More general than anything needs yet; a third table,
  when an engine needs one, can generalise this.

**Consequences.** One virtual function in `engines/EngineBase/Engine.h`, with a null default, so
Dream80 and Matrix VC are unchanged. The preset bank lists a patch's changed steps (`Patch::steps`),
written through the engine like its pins. The editor reaches a pattern as it reaches pins:
`gui::EngineAccess::steps()` (a null default, so other implementations are unchanged), implemented by
the plugin's `HostEngineAccess` over `RelicProcessor::engineSteps()`, and handed to a view as
`EngineViewContext::steps`. The kit gains `StepPatternEditor`, over the same `gui::PinAccess` as
`PinMatrixGrid`: bipolar lanes drawn as bars, gate lanes as switches, each lane's snap, range and
readout set by the view. Future sequencer engines (System Seven, Easel) use the same hooks.
