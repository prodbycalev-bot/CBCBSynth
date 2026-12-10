# Test tree. Labels let CI run subsets: rt-safety, util, dsp, regression.

add_subdirectory(unit)

# TODO(phase-2): add_subdirectory(dsp)        — per-DSP-block measurement tests
# TODO(phase-2): add_subdirectory(benchmarks) — relic_bench CLI + Catch2 benchmarks
# TODO(phase-4): add_subdirectory(regression) — relic_render golden-file renders
