# Adding an engine

How to add a synthesis engine to Relic. Written before the second engine (Matrix VC), as the roadmap
requires, from how Dream80 was built, and followed for Matrix VC and Sixteen Steps. Where adding an
engine exposed something core could not do, the fix went into core as a general mechanism with an ADR,
and this guide says which.

**The rule** (CLAUDE.md): if you had to change anything under `source/core/` to add an engine, the
abstraction is wrong. Fix the abstraction, record it in `docs/DECISIONS.md`, and do not special-case an
engine in core or plugin code. A grep for your engine's id outside its own folders should find only
tests, docs, presets and the one line in `engines.cmake`.

---

## 1. Choose the id and the class name

- **Id**: lower case, letters and digits only, e.g. `matrixvc`. It is in every parameter id
  (`engine.<id>.*`), in saved projects and in preset files, so it can never change after release.
- **Name**: the folder and class are `<Name>` and `<Name>Engine` (`MatrixVC`, `MatrixVCEngine`). The
  generated registration calls `relicRegisterEngine_<Name>Engine()` (ADR-025).
- **Display name**: a codename only (ADR-001). The original hardware goes in `inspiredBy`, which is
  never rendered, and in `docs/DSP_NOTES/<Name>.md` and code comments. No manufacturer or model names in
  anything that ships: parameter names, choice labels, presets, GUI text. `scripts/check_naming.sh`
  guards GUI source, presets and resources.

## 2. Folders and the one registration line

```
source/engines/<Name>/
    CMakeLists.txt          relic_add_module(relic_engine_<Name> ... DEPS relic_engine_base relic_dsp NO_GUI)
    <Name>Engine.h/.cpp     the engine; RELIC_REGISTER_ENGINE(<Name>Engine) in the .cpp, inside namespace relic
    <Name>Params.h/.cpp     the ParamSpec table and the Param enum
source/gui/engine_views/<Name>/   the engine's editor view (section 8)
```

Then add `relic_add_engine(<Name>)` to `source/engines/engines.cmake`. Reconfigure every preset
afterwards (`cmake --preset X` for each), or `--target` builds fail with "No rule to make target".

Engine code may use `relic_dsp` and the rest of core. It may not include JUCE GUI modules (ADR-003).

## 3. The descriptor

`EngineDescriptor` (source/engines/EngineBase/Engine.h):

| Field | Meaning |
|---|---|
| `id`, `displayName`, `inspiredBy` | section 1 |
| `nativeVoices` | the original's polyphony; the default of `global.voices` is not per engine yet |
| `maxVoices` | at most `VoiceAllocator::kMaxVoices` (32) |
| `stateVersion` | version of the engine's own saved state (section 6); start at 1 |
| `params` | the engine's `ParamSpec` table, static storage |
| `defaultOversamplingLog2` | must equal every other engine's for now: see section 7 |
| `controlInterval` | must equal every other engine's for now: see section 7 |

`static const EngineDescriptor& descriptor() noexcept` on the class returns it;
`describe()` returns the same object.

## 4. Parameters

- Ids are `engine.<id>.<section>.<name>`, in camelCase, and **append-only** once released: never
  renamed, reordered, reused or retyped. Write each `ParamSpec` with designated initialisers, as
  `Dream80Params.cpp` does.
- Every spec needs a formatter and a parser (from its unit), a smoothing mode and time, and an explicit
  `isModDestination`, `modScope` and `modRate`. Signal-path controls are usually per-sample smoothed,
  per-voice, audio-rate destinations; times and rates are per-block, control-rate.
- After adding parameters, regenerate the manifest and commit it with the change:
  `./build/dev-debug/tools/relic_param_manifest > resources/param_manifest.json`. A test fails when
  the live registry and the manifest disagree about an existing id.
- Engines' parameters sit after `global.*` and before `mod.*` and `fx.*` in the host's list, ordered by
  engine id. Hosts identify parameters by id, not by position, so adding an engine does not break a
  saved automation lane; the manifest is what guards ids.
- Choice labels and parameter names are shown in hosts: codenames and plain words only.

What does **not** belong in parameters: state that is structural, large, or meaningless to automate.
Matrix VC's pin matrix is engine state (section 6), not 256 host parameters.

## 5. The Engine class

Implement `Engine` (and through it `VoiceTarget`). The threading contract is in Engine.h:

- **Constructor, `prepare()`, destructor**: off the audio thread. `prepare()` may allocate. It resolves
  the engine's parameter indices in the registry (`registry.indexOf(id)`), prepares a `ParamFrame` over
  them, and sizes voices for `EnginePrepare::maxVoices` at `EnginePrepare::sampleRate`, which is the
  engine's own, oversampled, rate.
- **Everything else is on the audio thread** and must follow every rule in CLAUDE.md: no allocation,
  locks, I/O, exceptions or unbounded loops; `noexcept`; a denormal guard in every recursive path; no
  virtual call per sample; randomness only from `relic::Rng` seeded from `EnginePrepare::unitSeed`
  (`dsp::unitStreamSeed`).
- **Voices**: the `VoiceAllocator` owns notes; the engine sees only voice slots through `startVoice`,
  `releaseVoice`, `killVoice`, `setVoiceExpression` and `isVoiceSounding`. `killVoice` must silence
  within a few milliseconds without a click.
- **`beginBlock()`**: read parameter targets (`frame.beginBlock`) and the `ModulationContext`.
- **`render()`**: add every sounding voice into `left` and `right`. It is called once or more per block,
  split at MIDI events, so a note starts on its sample.
- **`reset()`**: silence and clear all DSP state.

Dream80Engine is the worked example: per-voice state in a `Voice` struct, a control tick every
`controlInterval` samples, and SIMD lanes for the expensive filters (`LadderFilterLanes`,
`OtaCascadeFilterLanes`: four voices per register, bit-identical per voice to the scalar filter).

### Modulation

Follow ADR-026, as Dream80 does:

1. At each control tick call `matrix->tick()` (when `context.matrix` is not null).
2. For each sounding voice, write the engine's own per-voice sources into that voice's
   `VoiceModSources` with `set(ModSource::Env1 | Env2 | Lfo1, value)`, then call
   `matrix->evaluateVoice(v, sources.all())`.
3. Read `matrix->offset(v, registryIndex)` for per-voice destinations and `matrix->globalOffset(...)`
   for global ones, and apply them in the parameter's normalised domain.
4. Call `matrix->noteStarted(slot)` from `startVoice`.

What Env 1, Env 2 and LFO 1 mean is the engine's choice; say so in its DSP notes. Engine-named sources
beyond these three (Dream80's ribbon, Matrix VC's joystick) are RELIC-046 and not yet possible: route
them inside the engine (Matrix VC's pin matrix does) until then.

With no matrix (`context.matrix == nullptr`, as in unit tests) the engine must play its parameters as
they are.

## 6. Engine state that is not parameters

An engine with state beyond its parameters (Matrix VC's pins, Sixteen Steps' pins and step
pattern) overrides `Engine::getState()` and `Engine::setState()` (ADR-033):

- `getState()` returns a `juce::var` (an object or array of plain values). The processor stores it in
  the project and in presets under the engine's id, with `stateVersion`.
- `setState(state, version)` restores it, migrating from older `version`s. It returns false for
  anything it cannot read and leaves the engine as it was.
- Both run on the message thread while the audio thread may be rendering, so the state they touch must
  be safe to share: atomics, as `PinMatrix` uses. Never rebuild anything the audio thread reads.
- An engine without such state keeps the defaults, which save nothing.
- A step sequencer's pattern is a second `PinMatrix`, returned by `Engine::stepPattern()` (ADR-035):
  rows are lanes, columns steps, cells −1..1. Save it in `getState` beside the pins, and in
  `setState` read every table into scratch copies first, so a state that fails any of them changes
  none. `SixteenStepsEngine` is the worked example.

## 7. Switching engines

All registered engines are built and prepared together in `prepareToPlay`, and switching is an atomic
index the audio thread adopts at a block start, fading the old engine out and the new one in (ADR-033).
Nothing is allocated when the user switches. Two consequences for a new engine:

- **Memory**: the engine's voices exist while another engine plays, so keep per-voice state small.
  Measured as the heap an engine allocates from construction through `prepare` at 32 voices and
  96 kHz (Linux, release build): Dream80 52 KiB, Matrix VC 36 KiB, Sixteen Steps 44 KiB. Record your engine's figure in
  `docs/PERFORMANCE.md` next to its CPU numbers.
- **Shared processor settings**: the oversampler and the mod matrix are prepared once, so every engine
  must use the same `defaultOversamplingLog2` and `controlInterval`. A test in
  `tests/engines/HostParameterTests.cpp` checks it. A per-engine factor arrives with the
  `global.oversampling` setting (RELIC-028), which rebuilds the oversampler for every engine.

The active engine is saved state (`activeEngine` in the project), not a parameter: switching rebuilds
voices and is never automated. Loading a preset made for another engine switches to it.

## 8. The editor view

The editor's shared shell (header, macro strip, mod matrix, effects, browser) is engine-agnostic. The
centre area is the engine's: Dream80's panels and engine page, or another engine's view, chosen by the
active engine id. Build views from the shared components in `source/gui/components`, with every number
in `theme/Tokens.h` and every position in `theme/Layout.h`. Bind every control to a parameter through
`ControlDef` entries in `panels/ControlCatalogue.h`, and list every control in
`docs/GUI_PARAMETER_REVIEW.md`; `tests/gui` checks both, and checks that every one of the engine's
parameters has a control.

The view is a class named `<Name>View`, derived from `gui::EngineView` (`source/gui/EngineView.h`),
registered with `RELIC_REGISTER_ENGINE_VIEW("<id>", <Name>View)` in its .cpp inside
`namespace relic::gui`, and built by a `CMakeLists.txt` in its folder that defines
`relic_view_<Name>` with `relic_add_module(... DEPS relic_gui_kit)`. `relic_add_engine(<Name>)`
picks the folder up and the generated `registerAllEngineViews()` registers it (ADR-034). The view
says which regions it takes (`kLeftColumn`, `kFilterDisplay`, `kRightColumn`), builds its panels
at positions from its own `<Name>Layout.h`, and may return an engine page from `takePage()`, which
the header's ENGINE button opens. Its controls' `ControlDef`s live in the view's .cpp, not the
shared catalogue; spell parameter ids out rather than including engine headers.
`source/gui/engine_views/MatrixVC` is the worked example.

A modular engine's patching uses the reusable `PinMatrixGrid` component over the `gui::PinAccess`
the view is given (the engine's `PinMatrix`, through the processor), with every pin edit undoable.
An engine with a step pattern (ADR-035) gets it as `EngineViewContext::steps`, and edits it with the
reusable `StepPatternEditor` over the same interface; `source/gui/engine_views/SixteenSteps` shows
both on one engine page, as tabs.

## 9. Before calling it done

- [ ] `docs/DSP_NOTES/<Name>.md`: the original's topology, what is modelled and how, what is
      approximated, and a listening checklist.
- [ ] Unit tests in `tests/engines/<Name>Tests.cpp`: every parameter audibly does something, each
      voice mode, killVoice is click-free, silence decays to exact silence, no NaN/inf under extreme
      settings, RT-safety (`RtGuard::Scope` around render), and the engine's signature behaviours
      measured against predictions.
- [ ] Benchmark rows in `tests/benchmarks/RelicBench.cpp` and their numbers in `docs/PERFORMANCE.md`,
      with the machine named (ADR-013).
- [ ] At least 25 factory presets, generated by `tools/relic_factory_presets` from
      `tools/presets/<Name>Bank.h`; the preset tests load, round-trip and render every one.
- [ ] Parameter manifest regenerated; GUI review doc updated.
- [ ] Every gate in CLAUDE.md, clang-tidy included, then pluginval and macOS CI.
- [ ] The abstraction audit: list every file outside the engine's folders that changed, and for each
      under `source/core/` or `source/plugin/` the ADR that made it a general mechanism.
