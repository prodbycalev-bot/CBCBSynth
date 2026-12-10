# Build Prompt: "Relic" — A Suite of Rare Vintage Analog Synth Emulations

> Paste this whole file into Claude Code in an empty repository (or save it as `PROJECT_BRIEF.md` and tell Claude Code: "Read PROJECT_BRIEF.md and execute it, phase by phase.").
> "Relic" is a working codename. Rename it freely.

---

## 0. Your role and how to work

You are a senior audio DSP engineer and plugin architect. You are building a commercial-quality, cross-platform audio plugin. It is a **suite of algorithmic (component-modeled, not sample-based) emulations of rare vintage analog synthesizers**. All the synth engines share a **modulation system, a mod matrix, an effects rack and a GUI framework**.

Rules for how you work:

1. **Plan before you code.** Before writing any source, produce `docs/ARCHITECTURE.md` (system design, module boundaries, threading model, data flow) and `docs/ROADMAP.md` (the phases below, broken into checkable tasks). Then create a `CLAUDE.md` at the repo root that records conventions, build commands, and the "rules of the audio thread" so future sessions stay consistent.
2. **Work phase by phase.** Finish each phase's exit criteria (build passes, tests pass, pluginval passes) before starting the next. Commit at every green milestone with a clear message.
3. **Never stub silently.** If something is deferred, leave a `// TODO(phase-N):` and log it in `docs/ROADMAP.md`. No fake implementations that pretend to work.
4. **Measure, don't guess.** Every DSP block gets a unit test, and every engine gets a CPU benchmark. Report numbers.
5. **Ask me only when a decision is irreversible or truly ambiguous.** Otherwise make the call, write down why in `docs/DECISIONS.md` (ADR style), and keep going.

---

## 1. Product overview

**What it is:** one plugin (instrument) that hosts multiple **Engines**. Each Engine is a faithful algorithmic model of one rare vintage analog synth's voice architecture, character and quirks. The user picks an engine, and everything around it (mod matrix, macros, effects, presets, GUI shell) stays consistent across engines.

**Formats:** VST3, AU (macOS), CLAP, AAX-ready structure (don't ship AAX yet), plus a Standalone app.
**Platforms:** macOS (Universal: arm64 + x86_64), Windows x64, Linux x64.
**Polyphony:** per engine, true to the original by default (for example 8 voices for a CS-80–style engine), with an "Extended" option up to 32 voices.
**MPE:** full MPE support (per-note pitch bend, pressure, slide) routed into the mod matrix.

### Initial engine roster

Ship **3 engines in v1**, with the architecture proven able to absorb the rest without touching shared code.

| # | Engine codename | Inspired by | Signature character to capture |
|---|---|---|---|
| 1 | **Dream80** | Yamaha CS-80 | Dual-layer voices, polyphonic aftertouch to filter/brightness, ribbon controller, HPF+LPF in series, ring mod, sub-oscillator chorus-like detune, "brilliance" and "resonance" per layer |
| 2 | **Matrix VC** | EMS VCS3 / Synthi A | Pin-matrix patching (as a GUI patchbay), diode ladder filter with characteristic self-oscillation, unstable oscillators, trapezoid envelope, spring reverb, ring modulator |
| 3 | **Sixteen Steps** | ARP 2500 | Matrix-switch modular architecture, 4012-style filter, 1004 oscillators, sequencer module |
| 4 | Polivox | Formanta Polivoks | Aggressive, unstable filter, odd overdrive, Soviet-era component drift |
| 5 | System Seven | Roland System 700 | Modular monophonic, multiple filter types, huge sound |
| 6 | Synthex | Elka Synthex | Bright DCOs, chorus, the "Jarre" sound, 4-part multitimbral |
| 7 | Easel | Buchla Music Easel | West Coast: complex oscillator, wavefolder, lowpass gates, pulser/random voltage |
| 8 | PS-33 | Korg PS-3300 | Fully polyphonic divide-down architecture, resonators, 48 independent voice circuits |

> **Naming / IP:** in the shipped product UI, presets and marketing, use only the codenames and "inspired by" language. No manufacturer trademarks or logos, and no copies of original panel art. Code comments and internal docs may reference the original hardware for engineering clarity.

---

## 2. Tech stack (use these unless you hit a blocker and document why)

- **C++20**, **JUCE 8** (latest stable), **CMake** (≥ 3.25), with dependencies pulled in via **CPM.cmake**.
- **CLAP** through `clap-juce-extensions`.
- **Testing:** Catch2 v3 for unit tests, **pluginval** (strictness level 10) in CI, plus a headless offline renderer for audio regression tests.
- **GUI tooling:** Melatonin Inspector (debug builds only), and Melatonin Blur for shadows/glows.
- **SIMD:** `xsimd` or JUCE's `SIMDRegister` for voice-parallel processing.
- **CI:** GitHub Actions matrix (macOS, Windows, Linux) that builds, tests, runs pluginval and uploads artifacts.
- **Formatting / linting:** `.clang-format`, `.clang-tidy`, and `-Wall -Wextra -Werror` in CI.

---

## 3. Repository layout (scalable by design)

```
/cmake                    CPM, toolchain helpers, versioning
/source
  /core                   no JUCE GUI dependency, pure DSP and data
    /dsp                  oscillators, filters, envelopes, saturators, oversampling, smoothing
    /modulation           sources, matrix, macro system, modulation buffers
    /voice                voice allocator, voice base class, MPE handling, unison
    /fx                   effect units and the FX rack
    /params               parameter registry, IDs, ranges, versioning/migration
    /presets              serialization, tagging, migration
    /util                 lock-free FIFOs, denormal guards, RT-safe logging
  /engines
    /EngineBase           abstract interface plus shared helpers
    /Dream80              one folder per engine; self-registers with the factory
    /MatrixVC
    /SixteenSteps
  /plugin                 juce::AudioProcessor, state, host integration
  /gui
    /theme                design tokens (color, type, spacing, motion)
    /components           knobs, sliders, buttons, menus, scopes, mod rings
    /panels               shared shell panels (header, mod matrix, FX rack, browser)
    /engine_views         one per engine, built from shared components
/tests
  /unit /dsp /regression /benchmarks
/resources                fonts, SVG icons, factory presets (JSON)
/docs                     ARCHITECTURE.md, ROADMAP.md, DECISIONS.md, DSP_NOTES/<engine>.md
```

**Scalability rule:** adding a new engine must require **only** a new folder under `/engines` plus a new folder under `/gui/engine_views`, and one registration line. No edits to the core, the matrix, the FX rack or the preset system. Write a `docs/ADDING_AN_ENGINE.md` guide and prove it by following it yourself for engines 2 and 3.

---

## 4. Core architecture

### 4.1 Engine interface

Define an `Engine` abstract class roughly like this (refine it as needed):

- `describe()` → static metadata: id, display name, voice count, and its list of **parameters**, **modulation sources** and **modulation destinations**, each with stable string IDs.
- `prepare(sampleRate, maxBlockSize, oversamplingFactor)`
- `noteOn / noteOff / mpeUpdate`, all routed through a shared `VoiceAllocator` (modes: poly, mono, legato, unison; steal policies: oldest, quietest, same-note).
- `renderVoices(ModulationContext&, AudioBuffer&)`: per-voice processing, with modulation buffers already computed.
- `getState / setState`, with an engine-local state version for migration.

Engines are registered through a `EngineFactory` using self-registration (a static registrar in each engine's .cpp file).

### 4.2 Parameters

- One **ParameterRegistry** builds the host-facing parameter list. Use a **fixed, namespaced, stable ID scheme**: `global.*`, `engine.<engineId>.*`, `mod.slot<N>.*`, `fx.slot<N>.*`, `macro.<N>`.
- Host automation must stay stable across versions. Parameters are **never** renamed or reordered once released. Add a migration table for any changes.
- Because engine parameter sets differ, expose a **union** of all engines' parameters to the host, plus a fixed bank of generic `macro` and `fx` params. Document the trade-off in DECISIONS.md, and include the alternative you rejected.
- Every parameter has: range, skew, default, unit, display formatter, smoothing time, and a modulation-destination flag.
- All parameter reads on the audio thread are lock-free (atomics), and continuous params are smoothed per sample or per block as appropriate.

### 4.3 Threading and real-time rules (put these in CLAUDE.md)

- **Nothing on the audio thread** may allocate, lock, do I/O, log synchronously, or throw.
- GUI ↔ audio communication uses lock-free SPSC FIFOs and atomics only.
- Preset loading builds the new state off-thread, then swaps it in atomically.
- Denormals are flushed (`ScopedNoDenormals`) and every recursive filter has a denormal guard.
- Add a debug-build **RT-safety sanitizer**: a custom operator new and lock wrappers that assert if they're called from the audio thread.

---

## 5. DSP requirements (the sound is the product)

Write `docs/DSP_NOTES/<engine>.md` for each engine, describing the topology of the original circuit, what you modeled and how, and what you approximated.

**Shared DSP library (`/core/dsp`):**

- **Oscillators:** band-limited with PolyBLEP/PolyBLAMP as the baseline and an optional minBLEP; hard and soft sync; through-zero FM; PWM. Include an **analog drift model**: slow random pitch drift, per-voice tuning tolerance, and temperature-style wander, all with a seedable RNG so renders are deterministic in tests.
- **Filters:** zero-delay-feedback (TPT / Zavalishin) topologies. Required: transistor ladder (4-pole, with per-stage tanh nonlinearity), diode ladder, OTA cascade, state-variable (12 dB) and Sallen-Key. Each one must be stable under audio-rate cutoff modulation and self-oscillate correctly where the original did.
- **Nonlinearities:** antiderivative anti-aliasing (ADAA, first order minimum) on saturators and wavefolders.
- **Oversampling:** per-engine 1×/2×/4×/8× (polyphase IIR for live use, linear-phase FIR for offline/"HQ render" mode), switchable without clicks.
- **Envelopes:** analog-style RC curves (exponential, not linear), plus each original's quirks (for example the VCS3 trapezoid, or CS-80 initial/attack levels).
- **Component variance:** a global "**Age**" control (0–100%) that scales component tolerances, drift, noise floor and crosstalk, and a "**Unit**" seed that picks a reproducible set of tolerances, so every "unit" has its own character, as real hardware does.

**Per-voice processing** should be SIMD across voices where the topology allows it.

**Performance budget (Apple M1, 48 kHz, 128-sample buffer, 2× oversampling):** one engine at full original polyphony, with 8 mod slots active and 4 effects on, should use **≤ 8 % of a single core**. Benchmark and report this in `docs/PERFORMANCE.md`; optimize until it's met or document why not.

---

## 6. Modulation system (a core feature, so make it deep)

### 6.1 Sources

- **Per-voice:** 3 envelopes (ADSR plus DAHDSR mode, with curve controls), 2 LFOs (shapes: sine, triangle, saw up/down, square, S&H, smooth random, plus a user-drawable shape; options for tempo sync, phase, fade-in, key retrigger, free-run), velocity, release velocity, key track, MPE pressure/slide/bend, note random, voice index, and unison spread.
- **Global:** 2 global LFOs, 8 **Macros**, mod wheel, pitch bend, channel aftertouch, any MIDI CC (via a MIDI learn source), host transport/tempo-synced ramps, and an envelope follower on the audio input (sidechain).
- **Advanced:** 2 **multi-stage envelopes** (up to 32 breakpoints, loopable, with per-segment curves), a **step sequencer/mod sequencer** (up to 32 steps, per-step glide and probability), a **Lorenz/chaotic attractor** source, and per-engine native sources (CS-80 ribbon, VCS3 joystick X/Y, etc.).

### 6.2 Mod matrix

- **32 slots.** Each slot has: Source → Destination, **Amount** (bipolar), **Via** (a second source that scales the amount), **Curve** (linear, exp, log, S-curve, step-quantize), **Smoothing** (lag ms), **Polarity** (uni/bi), **Range clamp** (min/max), and a **Bypass** switch.
- Any parameter flagged as a mod destination is available, **including every FX parameter, every LFO/envelope parameter, and other mod slots' amounts** (meta-modulation), with cycle detection.
- Per-voice vs global evaluation is resolved automatically: if the source is per-voice, the destination is modulated per voice.
- Modulation is computed into **per-block modulation buffers** (at audio rate when the source or destination needs it, and control rate at a configurable divisor otherwise). Destinations read those buffers, so they never sample the matrix directly.

### 6.3 Ways to create modulation in the GUI (all three are required)

1. **Matrix view:** a sortable, filterable table of all 32 slots.
2. **Drag-and-drop:** drag a source's handle onto any knob to create a slot. The knob shows a **modulation ring** (colored by source), and dragging the ring sets the amount.
3. **Right-click any knob** → "Modulate with…" → a source picker.

Every modulated control shows its **live modulated value** as an animated indicator, at a rate throttled for GUI performance.

---

## 7. Effects rack

- **8 slots**, drag to reorder, per-slot bypass and mix, with serial routing plus an optional **parallel split** (A/B chains with a crossfade between them).
- Every effect parameter is a mod-matrix destination, and each effect also exposes its own **modulation sources** to the matrix (for example the ducker's gain-reduction or the envelope follower).
- **Effect units:** all must be modeled on vintage character, not clinical DSP:
  - **BBD Chorus / Ensemble** (Juno-, Solina- and CS-80-style modes, with BBD clock noise and companding)
  - **Phaser** (4/6/8/12-stage, with a script-style and a Small Stone–style voicing)
  - **Flanger** (through-zero option)
  - **Tape Delay** (wow/flutter, saturation, head-bump EQ, multi-head mode)
  - **BBD Delay** (darkening repeats, clock-tied filtering)
  - **Spring Reverb** (dispersive allpass model, with "drip" and tank-shake)
  - **Plate Reverb** and an algorithmic **Hall**
  - **Drive** (tube, tape, transistor, diode, and fold modes, all ADAA)
  - **Bit/Rate Reducer** (vintage sampler/converter emulation)
  - **Vintage EQ** (Pultec-style shelves, plus a 3-band console mode)
  - **Compressor** (opto, VCA and FET characters, sidechain-able) and a **Ducker** (MIDI- or sidechain-triggered)
  - **Stereo Imager** and **Rotary Speaker**
- The rack is a shared, engine-agnostic module, and adding a new effect follows the same self-registration pattern as engines.

---

## 8. GUI: "pristine" is the requirement

### 8.1 Design direction

- **Look:** modern-luxe rather than skeuomorphic kitsch. Think dark, quiet, precise surfaces with restrained accent color, crisp vector controls, and subtle depth (soft shadows, inner glows). Each engine view gets its own **accent palette and panel motif** that nods to its era without copying the hardware.
- **Everything vector**, rendered with JUCE `Path`/`Graphics`, with SVG icons. No raster knob filmstrips.
- **Fully resizable:** 75 %–200 % in steps plus free drag-resize, with a fixed aspect ratio. Crisp on Retina/HiDPI. Remember the size per user.
- **Design tokens** in `/gui/theme`: colors, type scale, spacing, corner radii, shadow, and motion durations. No hard-coded magic numbers in components.
- **Light and dark themes** both built from the tokens.
- **Typography:** bundle one well-licensed (OFL) sans for UI and one mono for values.

### 8.2 Layout (shared shell)

- **Header:** engine selector, preset browser button, preset name with prev/next, undo/redo, A/B compare, settings, CPU meter, output meter.
- **Main area:** the current engine's panel.
- **Bottom dock (tabbed):** Mod Matrix · Modulators (LFO/env editors, MSEGs, sequencer) · Effects Rack · Macros · Keyboard / MPE view.
- **Persistent macro strip:** the 8 macros are always visible.

### 8.3 Components

Build a component library with consistent behavior:

- Knobs and sliders: drag (vertical, with a horizontal option), **shift for fine adjustment**, **double-click to reset**, **alt-click to type a value**, scroll wheel, mod rings, value tooltip on hover/drag, and correct host gesture begin/end.
- Graphical editors: interactive **envelope** and **MSEG** editors (drag nodes and curves), **LFO shape** drawing, **filter response** curve with live cutoff/resonance, an **oscilloscope** and a **spectrum analyzer** (on a GUI-thread FFT fed from a lock-free FIFO).
- A **VCS3-style pin matrix** component (for the Matrix VC engine) that's reusable by other modular engines.
- **Accessibility:** full keyboard navigation, focus rings, screen-reader names and values through the JUCE accessibility API, and color-blind-safe source colors (don't distinguish by hue alone; use shape/pattern too).
- **Performance:** 60 fps animation without spiking the CPU. Repaint only dirty regions, cache static layers, throttle meters to 30 Hz, and enable the OpenGL context only if profiling shows a clear win. Document what you chose.

### 8.4 Undo and A/B

Every user action that changes state goes through a `juce::UndoManager`, including mod slot creation and FX reordering. A/B compare holds two full states.

---

## 9. Presets

- JSON format, human-readable, with versioned schema and **migration** functions for older versions.
- Metadata: name, author, engine, tags (category, character, genre), description, and a favorite flag.
- **Browser:** searchable, with tag filtering, favorites, user/factory folders, and audition (preview while browsing) and keyboard navigation.
- **Factory content:** at least **25 presets per shipped engine** demonstrating its character, including some heavy on modulation and effects. Write them as JSON, and verify each one loads and renders non-silent audio in a test.
- **Randomize** (per section, with a "temperature" amount) and **Init** for each engine.

---

## 10. Quality gates (each phase must pass these)

- Unit tests for every DSP block: frequency response, stability under extreme params, DC behavior, aliasing measured against a threshold, and self-oscillation pitch tracking where relevant.
- **Golden-file regression tests:** render fixed MIDI plus a seeded preset offline, then compare to stored renders within a tolerance. Update the golden files only on purpose.
- **pluginval at strictness level 10** on all formats in CI.
- **Automation fuzz test:** random parameter automation plus random MIDI at varying buffer sizes (1–4096 and odd sizes) and sample rates (44.1k–192k), checking for NaN/inf, clicks above a threshold, and RT-safety violations.
- **State round-trip test:** save → load → save gives identical output, for every preset.
- Zero compiler warnings, and a clean run under clang-tidy and AddressSanitizer/UBSan (Linux CI).

---

## 11. Phased roadmap (follow in order)

**Phase 1 — Foundation.**
Repo skeleton, CMake/CPM, CI matrix, plugin shell that loads in a DAW in all formats, parameter registry, RT-safety tooling, CLAUDE.md, ARCHITECTURE.md.
*Exit:* empty plugin passes pluginval on 3 OSes.

**Phase 2 — Core DSP library.**
Oscillators, filters, envelopes, ADAA saturators, oversampling, drift/Age model, with full tests and benchmarks.

**Phase 3 — Voice and modulation system.**
Voice allocator, MPE, mod sources, 32-slot matrix with buffers, macros, meta-modulation, and cycle detection. Use a minimal debug engine to prove it.

**Phase 4 — Engine 1 (Dream80)** end to end, with DSP notes.
*Exit:* passes the CPU budget, and a listening checklist is written in DSP_NOTES.

**Phase 5 — GUI framework.**
Tokens, component library, shell, resizing, mod-ring drag-and-drop, matrix view, modulator editors, scope/analyzer, accessibility.

**Phase 6 — Effects rack** with all effect units, reordering, parallel split, and full mod-matrix integration.

**Phase 7 — Presets** (format, browser, migration, factory bank for Dream80).

**Phase 8 — Engines 2 and 3** (Matrix VC, Sixteen Steps), added strictly through `ADDING_AN_ENGINE.md`. If you had to touch core code, fix the abstraction and record it in DECISIONS.md.

**Phase 9 — Polish:** performance pass, a GUI pixel-polish pass at every scale, the light theme, the fuzz suite, and a manual QA checklist in `docs/QA.md`.

**Phase 10 — Release prep:** code signing/notarization scripts (with placeholders for credentials; never commit secrets), installers (pkg / Inno Setup), versioning, changelog, and a user manual stub.

At the end of each phase, update `docs/ROADMAP.md` and give me a short status: what's done, measured numbers, known issues, and what's next.

---

## 12. Definition of done (v1)

- 3 engines that sound and behave like their inspirations, documented in DSP_NOTES.
- 32-slot mod matrix with drag-to-modulate, meta-modulation, and MPE.
- 8-slot reorderable effects rack where every parameter can be modulated.
- Resizable, accessible, vector GUI that stays smooth at 60 fps.
- 75+ factory presets, plus a browser.
- Green CI on macOS/Windows/Linux, with pluginval 10, the regression suite, and the fuzz suite.
- Engines 4–8 can be added by following `ADDING_AN_ENGINE.md`, without touching core code.

Start now with Phase 1: write ARCHITECTURE.md, ROADMAP.md, DECISIONS.md and CLAUDE.md, then show me the architecture summary before you write any plugin source.
