# Dream80 — engine 1 (docs/DSP_NOTES/Dream80.md). Added by relic_add_engine(Dream80) in
# source/engines/engines.cmake and registered by the generated registerAllEngines() (ADR-025).

relic_add_module(relic_engine_Dream80
    SOURCES
        Dream80Engine.cpp
        Dream80Params.cpp
    HEADERS
        Dream80Engine.h
        Dream80Params.h
    DEPS
        relic_engine_base
        relic_dsp
    NO_GUI)
