# relic_bench: CPU cost of the DSP blocks (ADR-013). Meaningful only in a release build
# (dev-release locally, ci-release on CI); see docs/PERFORMANCE.md for recorded numbers.

add_executable(relic_bench RelicBench.cpp)
target_link_libraries(relic_bench PRIVATE relic_dsp relic_fx relic_modulation relic_params relic_util relic_voice)
relic_link_engines(relic_bench)
target_include_directories(relic_bench PRIVATE "${RELIC_SOURCE_ROOT}")
target_compile_features(relic_bench PRIVATE cxx_std_20)
relic_set_warnings(relic_bench)
set_target_properties(relic_bench PROPERTIES FOLDER "tests")

# A smoke test only: one short repetition of every benchmark, so the tool cannot rot unnoticed. Its
# timings are not checked; a debug or sanitizer build would make them meaningless anyway.
add_test(NAME relic_bench_smoke COMMAND relic_bench --quick)
set_tests_properties(relic_bench_smoke PROPERTIES LABELS "benchmark" TIMEOUT 120)
