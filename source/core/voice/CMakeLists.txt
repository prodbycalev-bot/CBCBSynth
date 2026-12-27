# relic_voice — the MIDI input layer (notes, pedals, RPN, MPE zones, per-note expression) and,
# from Phase 3, the voice allocator that consumes it.
#
# No JUCE at all: MIDI arrives as bytes, so this module builds and tests headless and can be fuzzed
# without a host (docs/ARCHITECTURE.md §2, ADR-019).

relic_add_module(relic_voice
    SOURCES
        MidiRouter.cpp
        VoiceAllocator.cpp
    HEADERS
        MidiRouter.h
        VoiceAllocator.h
    DEPS
        relic_util
    NO_GUI)
