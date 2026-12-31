# Relic — working rules

Read this before touching code. It records how this repo is built, what the conventions are, and the
non-negotiable rules of the audio thread.

- **What and why**: `docs/ARCHITECTURE.md` (design), `docs/DECISIONS.md` (ADRs), `docs/ROADMAP.md`
  (phases and the deferred log), `docs/PROJECT_BRIEF.md` (the original brief).
- **Working style**: finish a phase's exit criteria before starting the next. Commit at every green
  milestone. Measure, don't guess.

---

## Rules of the audio thread

These are absolute. A violation is a bug even if nothing audibly breaks, because it breaks on someone else's
machine, at a different buffer size, under load.

Inside `processBlock` and anything it calls — including every `Engine`, `ModMatrix`, FX unit and DSP block:

1. **No allocation.** No `new`, `delete`, `malloc`, `std::vector::push_back`, `std::string`,
   `std::function` construction, `std::make_unique`, `juce::String`, container resizing. Debug builds assert
   via `RtGuard`.
2. **No locks.** No `std::mutex`, `juce::CriticalSection`, `juce::MessageManagerLock`, no condition
   variables. `RtMutex` wrappers assert if locked from the audio thread.
3. **No I/O.** No file access, no network, no `printf`/`std::cout`, no `DBG`. Use `RtLog` — it pushes to an
   SPSC FIFO drained by a background thread.
4. **No throwing**, and no calling anything that might. RT entry points are marked `noexcept`.
5. **No unbounded work.** No `while` loop whose iteration count depends on signal values without a hard cap.
   Work per block must be bounded by block size and voice count.
6. **No virtual calls in per-sample inner loops.** Virtual dispatch at block granularity is fine (one
   `Engine::renderVoices` per block); per sample it is not.
7. **No waiting on another thread.** Not even "briefly". The audio thread never blocks on the GUI, the
   worker, or the host.
8. **Denormals**: `juce::ScopedNoDenormals` at the top of `processBlock`, **and** an explicit denormal guard
   in every recursive filter and delay-line feedback path — the FTZ flag is not guaranteed on every target.
9. **No time-based or global RNG.** No `std::rand`, no `std::chrono` seeding, no `std::random_device`. Use a
   seeded `relic::Rng`; determinism is what makes golden-file tests possible.
10. **No parameter object reads.** Read the smoothed `ParamFrame` or `ModulationContext`, never
    `juce::AudioProcessorParameter::getValue()` in a loop.

### Crossing threads

- GUI → audio: parameter atomics, or `CommandFifo` (SPSC) for anything structural.
- Audio → GUI: `TelemetryFifo` (SPSC, lossy — drop frames, never block).
- Anything structural (preset load, engine switch, FX type change, oversampling change): build it off-thread,
  publish by atomic pointer swap, retire the old object through the `ReleasePool`. Never construct or destroy
  it on the audio thread. See `ARCHITECTURE.md` §8.

### How to check

- Debug and test builds install `RtGuard`: a thread-local flag set for the duration of `processBlock`, with a
  global `operator new`/`delete` and lock wrappers that assert when it is set.
- `ctest -L rt-safety` runs the targeted tests. `relic_fuzz` exercises the same checks under random
  automation, MIDI, block sizes and sample rates.
- When in doubt, write the test that would catch the violation and watch it fail first.

### Traps when running the gates

Six ways a gate has silently reported a pass, or failed, for a reason that was not the code. Check for them before believing a
green result.

- **A stale test binary.** `ctest` happily runs the last binary that built. If the build failed,
  `ctest` can print "100% tests passed" for code that does not compile. Always read the build's
  own exit status first, and treat a failed build as a failed test run.
- **An exit code swallowed by the next command.** `cmake --build ... ; echo "BUILD=$?"` reports the
  build, but `cmake --build ... > log 2>&1; echo done` reports the `echo`. Put the command whose
  status matters last, or capture `${PIPESTATUS[0]}`. A trailing `| head` also replaces the exit
  code, and `141` from a pipeline is SIGPIPE from `head`, not a failure.
- **A gate run over the wrong file list.** `clang-format` and `clang-tidy` are only clean over the
  files you hand them. New files added in the same change are the ones most likely to be left out,
  and that is exactly how two commits went in with 40 formatting violations and 11 clang-tidy
  errors while being reported as clean. Run both over `git ls-files`, not over a remembered list —
  **and `git add` first**, because `git ls-files` lists only tracked files, so a brand new source
  file is invisible to it. A header is worse than invisible: it is only analysed through a
  translation unit that includes it, so leaving out one new test file silently skips the new header
  it tests. Stage, then lint, then commit. In CI the question does not arise, since everything
  there is already committed.
- **One compiler's silence is not the other's.** `dev-debug` is GCC without `-Werror`;
  `ci-linux-asan` is clang with it, and the two do not warn about the same things —
  `-Wunused-const-variable` fires on clang and not on GCC, so a "0 warnings" dev-debug build has
  already hidden an error that fails CI. Build the clang preset too before calling a change clean.
- **A glob that formats CMake files.** `clang-format -i source/engines/X/*` reformats the folder's
  `CMakeLists.txt` as if it were C++, and the result still configures far enough to fail with a
  baffling "Cannot find source file: .h". Format `*.h` and `*.cpp` only — `git ls-files '*.h' '*.cpp'`.
- **A build tree configured before the target existed.** `cmake --build --preset X --target Y`
  fails with "No rule to make target" if that preset was configured earlier. Reconfigure the
  preset after adding a target, for every preset, not just the one you are working in.

---

## Build commands

```bash
cmake --preset dev-debug          # configure (CPM fetches dependencies on first run)
cmake --build --preset dev-debug  # build everything
ctest --preset dev-debug          # all tests
```

```bash
cmake --build --preset dev-debug --target relic_dsp_tests   # one test target
ctest --preset dev-debug -R LadderFilter --output-on-failure # one test by name
ctest --preset dev-debug -L rt-safety                        # by label: rt-safety, dsp, regression
```

```bash
cmake --preset ci-release && cmake --build --preset ci-release --target relic_bench
./build/ci-release/tests/benchmarks/relic_bench              # DSP blocks; --filter TEXT, --json PATH
# Whole-engine options (--engine, --os, voices) arrive with the first engine (RELIC-022).
```

```bash
./build/dev-release/tests/relic_render --preset resources/presets/factory/dream80/<name>.json \
    --midi tests/regression/midi/<name>.mid --seed 1 --out /tmp/out.wav
./scripts/update_golden.sh   # the ONLY way golden files change; never run it to make a test pass
```

Presets: `dev-debug`, `dev-release`, `ci-release`, `ci-linux-asan`. First configure is slow (CPM fetches
JUCE); afterwards the download cache is reused.

This container builds and tests **Linux x64 only**. VST3, CLAP, Standalone and the test suite all build here;
AU and macOS/Windows packaging are verified in CI (ADR-013).

---

## Code conventions

- **C++20.** Namespace `relic` for core and engines, `relic::gui` for GUI code. One top-level namespace per
  file, no `using namespace` at file scope in headers.
- **Naming**: `PascalCase` types, `camelCase` functions and variables, `kPascalCase` compile-time constants,
  `m`-less members (plain `camelCase`; the `this->` is implicit and the context is clear in small classes).
  Files are named after their primary type: `LadderFilter.h` / `LadderFilter.cpp`.
- **Headers**: `#pragma once`. Include what you use. Core headers do not include JUCE GUI modules — and
  cannot, since the targets do not link them (ADR-003).
- **`noexcept`** on every audio-thread entry point. `const noexcept` on accessors.
- **No raw owning pointers.** `std::unique_ptr` for ownership, references or raw pointers for non-owning
  views, `std::span` for buffers.
- **Formatting**: `.clang-format` is authoritative — `clang-format -i` before committing; CI checks it.
  `.clang-tidy` must pass clean on Linux CI.
- **Warnings**: `-Wall -Wextra -Wpedantic` in dev builds, `-Werror` added in CI. Never silence a warning with
  a cast; fix the cause or `// NOLINT(reason)` with an actual reason.
- **Magic numbers**: none in GUI components — use `theme/Tokens.h`. In DSP, a numeric constant needs a named
  `constexpr` and a comment saying where it comes from (datasheet, measurement, paper).

### Parameters — the rules that bite

- Parameter IDs are **append-only**. Never rename, reorder, reuse or retype a released ID. Changing one
  silently breaks every user project that automated it.
- Adding a parameter means updating `resources/param_manifest.json`; a CI test fails if the live registry and
  the manifest disagree about an existing ID.
- Every `ParamSpec` gets a formatter *and* a parser (alt-click type-in needs both), a smoothing time and an
  explicit `modScope` / `modRate`.

### Tests

- Every DSP block gets a unit test before it is called done: frequency response, stability under audio-rate
  modulation, DC behaviour, aliasing below threshold, and pitch tracking where it self-oscillates.
- Every engine gets a benchmark, and its number goes into `docs/PERFORMANCE.md` with the machine it was
  measured on. No unlabelled numbers, no numbers from a different machine than the one stated (ADR-013).
- Golden files change only through `scripts/update_golden.sh`, as a deliberate, separately reviewed commit.
- Test names (`TEST_CASE`, `SECTION`) are ASCII only. CTest passes each name to the test binary on the
  command line, and on Windows a `§` or `±` arrives mangled, so Catch2 matches nothing and the test fails
  without running.

### Deferred work

Use `// TODO(phase-N): what and why` and add a matching row to `docs/ROADMAP.md` §Deferred. Never leave a
function that returns a plausible value while doing nothing — if it is not implemented, it asserts, returns a
documented neutral value with the TODO visible, or does not exist yet.

---

## Adding an engine

Full guide: `docs/ADDING_AN_ENGINE.md` (written in Phase 8 — if you are adding an engine before then, write
it first). The contract:

1. New folder `source/engines/<Id>/` with the engine, its descriptor and its `ParamSpec` table.
2. New folder `source/gui/engine_views/<Id>/` with the view.
3. `RELIC_REGISTER_ENGINE(<Id>Engine)` in the engine's `.cpp`, inside `namespace relic`, and
   `relic_add_engine(<Id>)` in `source/engines/engines.cmake`. The class must be named `<Id>Engine`:
   the generated `registerAllEngines()` calls `relicRegisterEngine_<Id>Engine()` (ADR-025). Views:
   `RELIC_REGISTER_ENGINE_VIEW("<id>", <Id>View)` in the view's .cpp, inside `namespace relic::gui`,
   with a `CMakeLists.txt` in `source/gui/engine_views/<Id>/` (ADR-034).
4. `docs/DSP_NOTES/<Id>.md`: original topology, what is modelled, what is approximated, listening checklist.
5. Factory presets, benchmark, golden renders.

**If you had to change anything under `source/core/` to add an engine, the abstraction is wrong.** Fix the
abstraction and record it in `DECISIONS.md`. Do not special-case an engine in core code.

---

## Naming and IP

Product UI, preset names, preset tags, resource files and marketing use **codenames only** — no manufacturer
trademarks, no model numbers, no logos, no traced panel art (ADR-001). `inspiredBy` in a descriptor is for
internal tooling and is never rendered. Original-hardware references belong in `docs/DSP_NOTES/*` and code
comments, which do not ship. A CI grep guards GUI source, preset JSON and resources against trademark
strings.

---

## Commits

- Conventional-ish prefixes: `feat:`, `fix:`, `perf:`, `refactor:`, `test:`, `docs:`, `build:`, `ci:`.
- Scope by module where useful: `feat(dsp): add diode ladder filter`.
- Commit at green milestones — build, tests and (from Phase 1 on) pluginval passing.
- Never commit: secrets, signing credentials, SDKs with redistribution restrictions (AAX), build trees, or
  golden-file updates mixed in with other changes.
