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

# The same floating-point model on every compiler: IEEE semantics, with fused multiply-add allowed.
# Fast-math is deliberately NOT used anywhere: it breaks the denormal handling assumptions and the NaN
# checks the fuzz suite relies on, and it lets the compiler rewrite `(a + b) - a` as `b`, which
# defeats the stall detection in ValueSmoother. MSVC Release builds used /fp:fast until the first
# Windows CI run showed exactly that (a smoother that never settled). Individual DSP files may opt
# into finer-grained flags.
if(MSVC)
    add_compile_options(/MP)                  # parallel compile
    # /fp:contract needs /fp:precise (the default) or /fp:strict, and VS 2022 or later.
    add_compile_options($<$<CONFIG:Release>:/fp:precise> $<$<CONFIG:Release>:/fp:contract>)
else()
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
# Shared sanitizer runtime
# ---------------------------------------------------------------------------------------------
# The ci-linux-asan preset builds with -shared-libasan, and it has to: JUCE links plugin modules
# with -Wl,--no-undefined, which forbids leaving ASan's __asan_* symbols to be resolved from the
# host process at load time, so the static runtime cannot be used for a VST3 or CLAP module.
#
# clang does not add an rpath for the shared runtime, so without this every test executable builds
# and then dies at startup with "libclang_rt.asan-x86_64.so: cannot open shared object file" — which
# looks like a broken build rather than a missing search path. Ask the compiler where the runtime
# is and record it, so the answer follows the compiler rather than a hardcoded version directory.
if(CMAKE_CXX_FLAGS MATCHES "-shared-libasan")
    execute_process(
        COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=libclang_rt.asan-x86_64.so
        OUTPUT_VARIABLE relic_asan_runtime
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)

    if(relic_asan_runtime AND EXISTS "${relic_asan_runtime}")
        get_filename_component(relic_asan_dir "${relic_asan_runtime}" DIRECTORY)
        add_link_options("-Wl,-rpath,${relic_asan_dir}")
        message(STATUS "Relic: ASan shared runtime at ${relic_asan_dir}")
    else()
        # Failing loudly here beats a successful build whose every binary refuses to start.
        message(FATAL_ERROR
            "-shared-libasan was requested but libclang_rt.asan-x86_64.so was not found.\n"
            "On Debian/Ubuntu install the matching runtime package, e.g. libclang-rt-18-dev "
            "(scripts/setup-linux.sh lists it).")
    endif()
endif()

# ---------------------------------------------------------------------------------------------
# Modules, in dependency order (docs/ARCHITECTURE.md §2)
# ---------------------------------------------------------------------------------------------
add_subdirectory(source/core/util)
add_subdirectory(source/core/params)
add_subdirectory(source/core/dsp)
add_subdirectory(source/core/modulation)
add_subdirectory(source/core/voice)
add_subdirectory(source/core/presets)
add_subdirectory(source/core/fx)
include(source/engines/engines.cmake)
add_subdirectory(resources)
# The GUI kit was brought forward from Phase 5 at the user's request (docs/ROADMAP.md, Phase 5).
add_subdirectory(source/gui)
add_subdirectory(source/plugin)

# TODO(phase-3): source/core/modulation
# TODO(phase-6): source/core/fx
# source/core/presets already exists (StateStore); Phase 7 adds preset files and metadata to it.

add_subdirectory(tools)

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
