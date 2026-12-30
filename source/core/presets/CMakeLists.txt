# relic_presets — serialisation of parameter state.
#
# StateStore started in source/plugin while the processor was the only caller (RELIC-002). It needs
# nothing but juce_core, and ADR-011 has preset files and host state sharing one serializer, so it
# belongs here: core, headless, and testable without constructing an AudioProcessor.
#
# Preset files are the same serializer plus a `preset` metadata section; PresetLibrary is the
# factory bank and the user folder, with search, tags and favourites (Phase 7).

relic_add_module(relic_presets
    SOURCES
        ModRoutingIo.cpp
        PresetLibrary.cpp
        StateStore.cpp
    HEADERS
        ModRoutingIo.h
        PresetLibrary.h
        PresetMetadata.h
        StateStore.h
    DEPS
        relic_modulation
        relic_params
    NO_GUI)
