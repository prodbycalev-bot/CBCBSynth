# Dependency pins. Every dependency is pinned to an exact tag — never a branch, never a floating
# ref — so a build from this commit fetches the same sources next year.
#
# The commit SHA each tag resolved to when it was pinned is recorded beside it. If a fetch produces a
# different SHA for the same tag, the tag was moved upstream: stop and investigate, do not just
# update the comment.
#
# To bump a dependency: change the version here, rebuild clean, run the full test suite, and commit
# the bump on its own.

include_guard(GLOBAL)

set(RELIC_JUCE_VERSION    "8.0.18-security") # 677fe4132796 — 8.0.18; includes hardening against
                                             # invalid VST3/AU/LV2 host input (relevant to pluginval)
set(RELIC_CATCH2_VERSION  "v3.16.1")         # unit test framework
set(RELIC_XSIMD_VERSION   "14.3.0")          # voice-parallel SIMD (ADR-008)
# clap-juce-extensions is pinned by commit, not tag, and this is deliberate. Its newest tag
# (0.26.0) includes <juce_audio_processors/format_types/juce_LegacyAudioParameter.cpp>, a file JUCE
# removed when 8.0.11 split the headless parameter code into the juce_audio_processors_headless
# module. Against our pinned JUCE that tag is a hard compile error. main carries the version guard
# (JUCE_VERSION >= 0x08000B) that picks the right header, so main is what builds.
set(RELIC_CLAP_EXT_SHA "6da5b6dc5b3c342c99409410c2251c3f95a0b761") # main, 2026-12-10

# GUI tooling — Phase 5 only, so not fetched by default (keeps first-configure time down).
# melatonin_inspector has no release tags upstream, so it is pinned by commit SHA.
set(RELIC_MELATONIN_BLUR_VERSION      "v1.4")
set(RELIC_MELATONIN_INSPECTOR_SHA     "e0754b26c8b4bf3347960225f6a8634f17479834")

# ---------------------------------------------------------------------------------------------
# JUCE
# ---------------------------------------------------------------------------------------------
# JUCE is large; a shallow fetch of the tag is enough since we never build from its history.
CPMAddPackage(
    NAME JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ${RELIC_JUCE_VERSION}
    GIT_SHALLOW TRUE
    OPTIONS
        "JUCE_BUILD_EXAMPLES OFF"
        "JUCE_BUILD_EXTRAS OFF"
)

# Our warning policy is strict (-Wconversion, -Wshadow, -Wfloat-equal) and CI adds -Werror. JUCE's
# own headers do not compile warning-free under it, and they are not ours to fix, so mark every JUCE
# module target SYSTEM: warnings raised inside its headers are suppressed while our own code is
# still held to the full set.
set(RELIC_JUCE_MODULES
    juce_core
    juce_events
    juce_data_structures
    juce_graphics
    juce_gui_basics
    juce_gui_extra
    juce_audio_basics
    juce_audio_devices
    juce_audio_formats
    juce_audio_processors
    juce_audio_plugin_client
    juce_audio_utils
    juce_dsp
    juce_opengl)

foreach(relic_juce_target IN LISTS RELIC_JUCE_MODULES)
    if(TARGET ${relic_juce_target})
        set_target_properties(${relic_juce_target} PROPERTIES SYSTEM TRUE)
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------
# xsimd — header only
# ---------------------------------------------------------------------------------------------
CPMAddPackage(
    NAME xsimd
    GIT_REPOSITORY https://github.com/xtensor-stack/xsimd.git
    GIT_TAG ${RELIC_XSIMD_VERSION}
    GIT_SHALLOW TRUE
    OPTIONS
        "BUILD_TESTS OFF"
)

# Its headers are third-party code: include them as system headers so the project's own warning
# flags (-Wpedantic, -Wsign-conversion, -Werror in CI) apply to our code and not to xsimd's.
set_target_properties(xsimd PROPERTIES SYSTEM TRUE)

# ---------------------------------------------------------------------------------------------
# CLAP support
# ---------------------------------------------------------------------------------------------
if(RELIC_BUILD_CLAP)
    CPMAddPackage(
        NAME clap-juce-extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG ${RELIC_CLAP_EXT_SHA}
        # GIT_SHALLOW cannot fetch an arbitrary commit, only a ref tip.
    )
endif()

# ---------------------------------------------------------------------------------------------
# Catch2 — tests only
# ---------------------------------------------------------------------------------------------
if(RELIC_BUILD_TESTS)
    CPMAddPackage(
        NAME Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG ${RELIC_CATCH2_VERSION}
        GIT_SHALLOW TRUE
    )
    list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
    include(Catch) # provides catch_discover_tests()
endif()

# ---------------------------------------------------------------------------------------------
# GUI tooling — OFF until Phase 5 (see docs/ROADMAP.md §Deferred, RELIC-001)
# ---------------------------------------------------------------------------------------------
if(RELIC_WITH_GUI_TOOLING)
    CPMAddPackage(
        NAME melatonin_blur
        GIT_REPOSITORY https://github.com/sudara/melatonin_blur.git
        GIT_TAG ${RELIC_MELATONIN_BLUR_VERSION}
        GIT_SHALLOW TRUE
    )
    CPMAddPackage(
        NAME melatonin_inspector
        GIT_REPOSITORY https://github.com/sudara/melatonin_inspector.git
        GIT_TAG ${RELIC_MELATONIN_INSPECTOR_SHA}
    )
endif()
