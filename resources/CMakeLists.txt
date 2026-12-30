# Resources compiled into the binaries.
#
# Declared here rather than in source/gui so that JUCE generates RelicAssets.h under
# build/<preset>/resources/, outside the source/ tree that .clang-tidy's HeaderFilterRegex covers:
# the header is JUCE's generated code, not ours to lint (ADR-018).

# The one bitmap that ships, and the bundled typefaces (ADR-014). Embedded rather than loaded from
# disk so a plugin bundle cannot lose them.
juce_add_binary_data(relic_gui_assets
    NAMESPACE RelicAssets
    HEADER_NAME RelicAssets.h
    SOURCES
        "${RELIC_RESOURCE_ROOT}/images/cbcb_logo_pink.png"
        "${RELIC_RESOURCE_ROOT}/fonts/Inter-Regular.otf"
        "${RELIC_RESOURCE_ROOT}/fonts/Inter-SemiBold.otf"
        "${RELIC_RESOURCE_ROOT}/fonts/Inter-Bold.otf"
        "${RELIC_RESOURCE_ROOT}/fonts/JetBrainsMono-Medium.ttf")
set_target_properties(relic_gui_assets PROPERTIES FOLDER "relic" POSITION_INDEPENDENT_CODE ON)

# The factory preset bank, written by tools/relic_factory_presets (ARCHITECTURE.md §9). Embedded so
# that a plugin bundle always has it; the user's own presets live in a folder on disk.
file(GLOB_RECURSE relic_factory_preset_files CONFIGURE_DEPENDS "${RELIC_RESOURCE_ROOT}/presets/factory/*.json")
list(SORT relic_factory_preset_files)
juce_add_binary_data(relic_factory_bank
    NAMESPACE RelicPresets
    HEADER_NAME RelicPresets.h
    SOURCES ${relic_factory_preset_files})
set_target_properties(relic_factory_bank PROPERTIES FOLDER "relic" POSITION_INDEPENDENT_CODE ON)
