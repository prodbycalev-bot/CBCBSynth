# Effects rack and effect unit tests: the rack's swap protocol and ramps, and each unit's measured
# behaviour.

relic_add_test(relic_fx_tests
    SOURCES
        BbdChorusTests.cpp
        EffectUnitTests.cpp
        FxRackTests.cpp
        PlateReverbTests.cpp
        TapeDelayTests.cpp
    DEPS
        relic_fx
        relic_dsp
    LABELS
        "dsp"
        "fx")
