# Sixteen Steps — engine 3 (docs/DSP_NOTES/SixteenSteps.md). Added by relic_add_engine(SixteenSteps)
# in source/engines/engines.cmake and registered by the generated registerAllEngines() (ADR-025).

relic_add_module(relic_engine_SixteenSteps
    SOURCES
        SixteenStepsEngine.cpp
        SixteenStepsParams.cpp
    HEADERS
        SixteenStepsEngine.h
        SixteenStepsParams.h
    DEPS
        relic_engine_base
        relic_dsp
    NO_GUI)
