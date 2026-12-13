# Test tree. Labels let CI run subsets: rt-safety, util, dsp, gui, plugin, regression.

add_subdirectory(unit)

add_subdirectory(dsp)
add_subdirectory(gui)
# TODO(phase-2): add_subdirectory(benchmarks) — relic_bench CLI + Catch2 benchmarks
# TODO(phase-4): add_subdirectory(regression) — relic_render golden-file renders
