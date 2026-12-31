# Matrix VC — engine 2 (docs/DSP_NOTES/MatrixVC.md). Added by relic_add_engine(MatrixVC) in
# source/engines/engines.cmake and registered by the generated registerAllEngines() (ADR-025).

relic_add_module(relic_engine_MatrixVC
    SOURCES
        MatrixVCEngine.cpp
        MatrixVCParams.cpp
    HEADERS
        MatrixVCEngine.h
        MatrixVCParams.h
    DEPS
        relic_engine_base
        relic_dsp
    NO_GUI)
