cmake_minimum_required(VERSION 3.25) # $<LINK_LIBRARY:WHOLE_ARCHIVE> needs 3.24+ (ADR-010)

include(cmake/Version.cmake)

project(Relic
    VERSION ${RELIC_VERSION}
    DESCRIPTION "Relic — a suite of algorithmic vintage analog synthesiser emulations"
    LANGUAGES C CXX)

# ---------------------------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------------------------
option(RELIC_BUILD_TESTS       "Build the test suite"                         ON)
option(RELIC_BUILD_CLAP        "Build the CLAP format"                        ON)
option(RELIC_BUILD_STANDALONE  "Build the standalone application"             ON)
option(RELIC_WERROR            "Treat warnings as errors (intended for CI)"   OFF)
option(RELIC_RT_CHECKS         "Assert on audio-thread RT violations"         OFF)
option(RELIC_WITH_GUI_TOOLING  "Fetch Melatonin GUI tooling (Phase 5)"        OFF)

# RT checks default ON for Debug: they are the main defence for the rules in CLAUDE.md, and the
# cost is irrelevant in a debug build.
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT DEFINED CACHE{RELIC_RT_CHECKS})
    set(RELIC_RT_CHECKS ON CACHE BOOL "Assert on audio-thread RT violations" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(APPLE)
    # Universal binary; 10.13 is the floor JUCE 8 supports for AU/VST3 hosts we care about.
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

if(MSVC)
    add_compile_options(/MP)                  # parallel compile
    add_compile_options($<$<CONFIG:Release>:/fp:fast>)
else()
    # -ffast-math is deliberately NOT used: it breaks denormal handling assumptions and NaN checks
    # that the fuzz suite relies on. Individual DSP files may opt into finer-grained flags.
    add_compile_options($<$<CONFIG:Release>:-ffp-contract=fast>)
endif()

set(RELIC_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/source")
set(RELIC_TESTS_ROOT  "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set(RELIC_RESOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/resources")

include(cmake/CPM.cmake)
include(cmake/Dependencies.cmake)
include(cmake/RelicHelpers.cmake)

# ---------------------------------------------------------------------------------------------
# Generated configuration header
# ---------------------------------------------------------------------------------------------
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RelicConfig.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/relic/RelicConfig.h"
    @ONLY)
add_library(relic_config INTERFACE)
target_include_directories(relic_config INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# ---------------------------------------------------------------------------------------------
# Modules, in dependency order (docs/ARCHITECTURE.md §2)
# ---------------------------------------------------------------------------------------------
add_subdirectory(source/core/util)
# TODO(phase-1): source/core/params — parameter registry (roadmap 1d)
# TODO(phase-1): source/plugin — AudioProcessor shell (roadmap 1c)

# TODO(phase-2): source/core/dsp
# TODO(phase-3): source/core/modulation, source/core/voice
# TODO(phase-5): source/gui
# TODO(phase-6): source/core/fx
# TODO(phase-7): source/core/presets
# Engines are added in Phase 4 via source/engines/engines.cmake.

if(RELIC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------------------------
# Configuration summary — printed so a misconfigured build is obvious before it compiles
# ---------------------------------------------------------------------------------------------
message(STATUS "")
message(STATUS "Relic ${RELIC_VERSION} (state schema v${RELIC_STATE_SCHEMA_VERSION})")
message(STATUS "  build type ....... ${CMAKE_BUILD_TYPE}")
message(STATUS "  compiler ......... ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  JUCE ............. ${RELIC_JUCE_VERSION}")
message(STATUS "  tests ............ ${RELIC_BUILD_TESTS}")
message(STATUS "  CLAP ............. ${RELIC_BUILD_CLAP}")
message(STATUS "  standalone ....... ${RELIC_BUILD_STANDALONE}")
message(STATUS "  RT checks ........ ${RELIC_RT_CHECKS}")
message(STATUS "  warnings as errors ${RELIC_WERROR}")
message(STATUS "")
