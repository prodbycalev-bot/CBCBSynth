# The processor as a host drives it. Links the plugin's shared-code target, so it tests exactly the
# processor the format wrappers construct.
relic_add_test(relic_plugin_tests
    SOURCES
        EngineSwitchTests.cpp
        PresetProcessorTests.cpp
        ProcessorTests.cpp
    DEPS
        Relic
    LABELS
        "plugin;rt-safety")

# The processor's headers include JUCE through the plugin target's private module includes. Take
# its include paths and definitions rather than linking the JUCE modules again, which would
# compile a second copy of every module into this test next to the one in the plugin's library.
target_include_directories(relic_plugin_tests SYSTEM PRIVATE $<TARGET_PROPERTY:Relic,INCLUDE_DIRECTORIES>)
target_compile_definitions(relic_plugin_tests PRIVATE $<TARGET_PROPERTY:Relic,COMPILE_DEFINITIONS>)
