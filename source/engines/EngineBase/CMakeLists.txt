# relic_engine_base — the Engine interface and the factory engines register with (ARCHITECTURE.md §3).

relic_add_module(relic_engine_base
    SOURCES
        EngineFactory.cpp
    HEADERS
        Engine.h
        EngineFactory.h
        PinMatrix.h
        # Defined in the generated relic_engines library: see relic_finalise_engines().
        HostParameters.h
    DEPS
        relic_modulation
        relic_params
        relic_voice
    NO_GUI)
