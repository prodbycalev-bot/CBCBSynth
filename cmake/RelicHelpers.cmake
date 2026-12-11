# Helpers that keep module definitions uniform and the dependency rules of
# docs/ARCHITECTURE.md §2 enforced by the build rather than by review.

include_guard(GLOBAL)

# Warning policy. -Werror is CI-only: a warning should stop a release build, not block local
# iteration on an unrelated file.
#
# Pass TESTING for test targets: they omit -Wfloat-equal, because Catch2's expression decomposer
# compares with == internally and exact comparison is frequently the assertion we actually want.
#
# Pass JUCE_SOURCES for a target that compiles JUCE's own module .cpp files. JUCE modules propagate
# their sources into the consuming target via INTERFACE_SOURCES, so JUCE's code is compiled with our
# flags, and marking the module targets SYSTEM does not help: SYSTEM governs how headers are
# treated, not sources we are told to compile. JUCE is not warning-clean under the conversion and
# shadowing checks (juce_graphics, juce_gui_basics and the X11 backend all trip -Wconversion), so
# those four checks are dropped for such a target. Everything we write ourselves lives in a
# relic_* static library that keeps the full set; this concession applies only to the thin plugin
# shell that must host JUCE's translation units. The alternative — patching vendored sources or
# per-file property surgery on paths JUCE may rename between versions — buys nothing and breaks on
# the next bump.
function(relic_set_warnings target)
    cmake_parse_arguments(WARN "TESTING;JUCE_SOURCES" "" "" ${ARGN})

    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 $<$<BOOL:${RELIC_WERROR}>:/WX>)
    else()
        # -Wnon-virtual-dtor and -Woverloaded-virtual are C++-only; JUCE's Linux targets compile a
        # little C, and cc1 warns about the flag itself unless it is language-gated.
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic
            $<$<COMPILE_LANGUAGE:CXX>:-Wnon-virtual-dtor>
            $<$<COMPILE_LANGUAGE:CXX>:-Woverloaded-virtual>
            $<$<BOOL:${RELIC_WERROR}>:-Werror>
        )

        # Gated to C++ for the same reason as the two above, but with a second motive: JUCE drags
        # in vendored C libraries (FLAC and Ogg through juce_audio_formats, which juce_dsp depends
        # on) and compiles them into the consuming target with our flags. Every one of our own
        # sources is C++, so restricting these to C++ keeps the full strictness on everything we
        # write and spares us third-party C we would never edit.
        if(NOT WARN_JUCE_SOURCES)
            target_compile_options(${target} PRIVATE
                # shadowed locals hide bugs in long DSP functions
                $<$<COMPILE_LANGUAGE:CXX>:-Wshadow>
                # silent narrowing in sample-type maths
                $<$<COMPILE_LANGUAGE:CXX>:-Wconversion>
                $<$<COMPILE_LANGUAGE:CXX>:-Wsign-conversion>)
        endif()

        if(NOT WARN_TESTING AND NOT WARN_JUCE_SOURCES)
            # == on floats is nearly always wrong in DSP
            target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wfloat-equal>)
        endif()
    endif()
endfunction()

# Declares a core/engine/gui static library.
#
#   relic_add_module(relic_dsp
#       SOURCES  Osc.cpp Filter.cpp
#       HEADERS  Osc.h Filter.h          # listed for IDEs only
#       DEPS     relic_util juce::juce_dsp
#       NO_GUI)                          # assert this target links no JUCE GUI module (ADR-003)
function(relic_add_module name)
    cmake_parse_arguments(ARG "NO_GUI" "" "SOURCES;HEADERS;DEPS" ${ARGN})

    if(ARG_SOURCES)
        add_library(${name} STATIC ${ARG_SOURCES} ${ARG_HEADERS})
    else()
        # Header-only module: INTERFACE would not compile-check the headers, so use an object-less
        # static lib with a single translation unit that includes everything.
        message(FATAL_ERROR "relic_add_module(${name}): SOURCES is required")
    endif()

    target_include_directories(${name} PUBLIC "${RELIC_SOURCE_ROOT}")
    target_compile_features(${name} PUBLIC cxx_std_20)
    target_link_libraries(${name} PUBLIC ${ARG_DEPS})

    # JUCE needs these defined consistently in every TU that includes it.
    target_compile_definitions(${name} PUBLIC
        JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_MODAL_LOOPS_PERMITTED=0
        # A synthesiser has no business making network calls or embedding a browser. Switching
        # these off also keeps libcurl and webkit out of the link line entirely.
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
    )

    relic_set_warnings(${name})
    set_target_properties(${name} PROPERTIES FOLDER "relic" POSITION_INDEPENDENT_CODE ON)

    if(ARG_NO_GUI)
        set_property(TARGET ${name} APPEND PROPERTY RELIC_FORBID_GUI TRUE)
    endif()
endfunction()

# Registers an engine: builds source/engines/<Name> and source/gui/engine_views/<Name>, and records
# them so the plugin target can link them whole-archive (self-registration must survive the linker).
#
# This is the "one registration line" of docs/ARCHITECTURE.md §3.
function(relic_add_engine name)
    set(engine_dir "${RELIC_SOURCE_ROOT}/engines/${name}")
    if(NOT EXISTS "${engine_dir}/CMakeLists.txt")
        message(FATAL_ERROR
            "relic_add_engine(${name}): no CMakeLists.txt at ${engine_dir}. "
            "See docs/ADDING_AN_ENGINE.md.")
    endif()
    add_subdirectory("${engine_dir}")

    set(view_dir "${RELIC_SOURCE_ROOT}/gui/engine_views/${name}")
    if(EXISTS "${view_dir}/CMakeLists.txt")
        add_subdirectory("${view_dir}")
        set_property(GLOBAL APPEND PROPERTY RELIC_ENGINE_VIEW_TARGETS "relic_view_${name}")
    endif()

    set_property(GLOBAL APPEND PROPERTY RELIC_ENGINE_TARGETS "relic_engine_${name}")
endfunction()

# Links engine/view libraries into the plugin with whole-archive, so their static registrars are not
# discarded. Without this, self-registration silently produces a plugin with no engines (ADR-010).
function(relic_link_engines target)
    get_property(engines GLOBAL PROPERTY RELIC_ENGINE_TARGETS)
    get_property(views GLOBAL PROPERTY RELIC_ENGINE_VIEW_TARGETS)
    foreach(lib IN LISTS engines views)
        if(lib)
            target_link_libraries(${target} PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,${lib}>")
        endif()
    endforeach()
endfunction()

# Declares a test executable registered with CTest.
#
#   relic_add_test(relic_dsp_tests SOURCES ... DEPS relic_dsp LABELS dsp)
function(relic_add_test name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPS;LABELS" ${ARGN})

    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_DEPS} Catch2::Catch2WithMain)
    target_include_directories(${name} PRIVATE "${RELIC_SOURCE_ROOT}" "${RELIC_TESTS_ROOT}")
    target_compile_features(${name} PRIVATE cxx_std_20)
    # Tests read fixtures and the parameter manifest from the source tree.
    target_compile_definitions(${name} PRIVATE
        RELIC_TESTING=1
        RELIC_RESOURCE_DIR="${RELIC_RESOURCE_ROOT}"
        RELIC_TESTS_DIR="${RELIC_TESTS_ROOT}")
    relic_set_warnings(${name} TESTING)
    set_target_properties(${name} PROPERTIES FOLDER "tests")

    # A hung test must fail the run, not stall CI forever.
    catch_discover_tests(${name}
        PROPERTIES
            LABELS "${ARG_LABELS}"
            TIMEOUT 300
    )
endfunction()
