# relic_params — parameter descriptions, the registry, smoothing and state migration.
#
# No JUCE audio-processor or GUI module here: the host-facing juce::RangedAudioParameter adapter
# lives in source/plugin, so this module builds and tests headless (docs/ARCHITECTURE.md §2).

relic_add_module(relic_params
    SOURCES
        GlobalParams.cpp
        Migrations.cpp
        ParamFormat.cpp
        ParamFrame.cpp
        ParameterRegistry.cpp
    HEADERS
        GlobalParams.h
        Migrations.h
        ParamFormat.h
        ParamFrame.h
        ParamRange.h
        ParamSpec.h
        ParameterRegistry.h
        ValueSmoother.h
    DEPS
        relic_util
    NO_GUI)
