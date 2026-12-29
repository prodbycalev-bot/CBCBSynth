# Test tree. Labels let CI run subsets: rt-safety, util, dsp, gui, plugin, regression.

add_subdirectory(unit)

add_subdirectory(dsp)
add_subdirectory(engines)
add_subdirectory(fx)
add_subdirectory(plugin)
add_subdirectory(gui)
add_subdirectory(benchmarks)
# TODO(phase-4): add_subdirectory(regression) — relic_render golden-file renders
