# Effects rack and effect unit tests: the rack's swap protocol and ramps, and each unit's measured
# behaviour.

relic_add_test(relic_fx_tests
    SOURCES
        BbdChorusTests.cpp
        BbdDelayTests.cpp
        CompressorTests.cpp
        DriveTests.cpp
        EffectUnitTests.cpp
        FlangerTests.cpp
        FxRackTests.cpp
        HallTests.cpp
        PhaserTests.cpp
        PlateReverbTests.cpp
        SpringReverbTests.cpp
        TapeDelayTests.cpp
        VintageEqTests.cpp
    DEPS
        relic_fx
        relic_dsp
    LABELS
        "dsp"
        "fx")
