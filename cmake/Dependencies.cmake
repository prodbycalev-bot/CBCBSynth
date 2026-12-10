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
set(RELIC_CLAP_EXT_VERSION "0.26.0")         # clap-juce-extensions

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

# ---------------------------------------------------------------------------------------------
# CLAP support
# ---------------------------------------------------------------------------------------------
if(RELIC_BUILD_CLAP)
    CPMAddPackage(
        NAME clap-juce-extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG ${RELIC_CLAP_EXT_VERSION}
        GIT_SHALLOW TRUE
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
