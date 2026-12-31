# DSP measurement tests. Separate from tests/unit because these are slower: they render seconds of
# audio and take 32768-point FFTs.

relic_add_test(relic_dsp_tests
    SOURCES
        AgeTests.cpp
        AnalogDriftTests.cpp
        DelayLineTests.cpp
        DiodeLadderFilterLanesTests.cpp
        DiodeLadderFilterTests.cpp
        EnvelopeTests.cpp
        FastTanhTests.cpp
        LadderFilterLanesTests.cpp
        LadderFilterTests.cpp
        OscillatorSyncTests.cpp
        OscillatorTests.cpp
        OtaCascadeFilterLanesTests.cpp
        OtaCascadeFilterTests.cpp
        OversamplerTests.cpp
        SallenKeyFilterTests.cpp
        SaturatorTests.cpp
        SpectrumHarnessTests.cpp
        StateVariableFilterTests.cpp
    DEPS
        relic_dsp
    LABELS
        "dsp")
