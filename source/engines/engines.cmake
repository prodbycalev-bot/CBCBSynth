# Engines. Adding one is one line here plus its folders (docs/ARCHITECTURE.md §3, ADR-025).

add_subdirectory("${RELIC_SOURCE_ROOT}/engines/EngineBase")

relic_add_engine(Dream80)
relic_add_engine(MatrixVC)
relic_add_engine(SixteenSteps)

relic_finalise_engines()
