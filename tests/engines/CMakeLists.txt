# Engines end to end through the voice allocator, and the host parameter layout they produce.
# Linked through relic_link_engines exactly as the plugin is, so the tests see the same
# registration and the same layout (ADR-025).
relic_add_test(relic_engine_tests
    SOURCES
        Dream80ModulationTests.cpp
        Dream80Tests.cpp
        HostParameterTests.cpp
        MatrixVCTests.cpp
        SixteenStepsTests.cpp
        PinMatrixTests.cpp
    DEPS
        relic_engine_base
        relic_dsp
        relic_presets
    LABELS
        "engine;dsp;rt-safety")
relic_link_engines(relic_engine_tests)
