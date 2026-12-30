relic_add_test(relic_util_tests
    SOURCES
        UtilTests.cpp
    DEPS
        relic_util
    LABELS
        "util;rt-safety")

relic_add_test(relic_param_tests
    SOURCES
        ParamTests.cpp
    DEPS
        relic_params
    LABELS
        "params;rt-safety")

relic_add_test(relic_state_tests
    SOURCES
        PresetTests.cpp
        StateTests.cpp
    DEPS
        relic_presets
    LABELS
        "state;regression")

# The audio-thread half of the editor's displays. Header-only, in source/plugin; tested here rather
# than through the plugin target so it needs nothing but relic_util (ADR-018).
relic_add_test(relic_output_tap_tests
    SOURCES
        OutputTapTests.cpp
    DEPS
        relic_util
    LABELS
        "plugin;rt-safety")

# The MIDI and MPE input layer. JUCE-free, so it is driven with raw bytes, including a long seeded
# random stream under RtGuard (ADR-019).
relic_add_test(relic_midi_tests
    SOURCES
        MidiRouterTests.cpp
    DEPS
        relic_voice
    LABELS
        "voice;rt-safety")

# Note-to-voice assignment, against a recording stand-in for the engine.
relic_add_test(relic_voice_allocator_tests
    SOURCES
        VoiceAllocatorTests.cpp
    DEPS
        relic_voice
    LABELS
        "voice;rt-safety")

# The modulation matrix: routing, compilation and evaluation, against a test registry.
relic_add_test(relic_mod_matrix_tests
    SOURCES
        ModMatrixTests.cpp
    DEPS
        relic_modulation
    LABELS
        "modulation;rt-safety")
