# relic_presets — serialisation of parameter state.
#
# StateStore started in source/plugin while the processor was the only caller (RELIC-002). It needs
# nothing but juce_core, and ADR-011 has preset files and host state sharing one serializer, so it
# belongs here: core, headless, and testable without constructing an AudioProcessor.
#
# TODO(phase-7): preset metadata (name, author, tags, favourite), the factory/user folder layout and
# the schema migration functions for preset files join this module. See docs/ROADMAP.md §Phase 7.

relic_add_module(relic_presets
    SOURCES
        ModRoutingIo.cpp
        StateStore.cpp
    HEADERS
        ModRoutingIo.h
        StateStore.h
    DEPS
        relic_modulation
        relic_params
    NO_GUI)
