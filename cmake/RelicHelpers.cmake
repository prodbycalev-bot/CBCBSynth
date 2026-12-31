# Helpers that keep module definitions uniform and the dependency rules of
# docs/ARCHITECTURE.md §2 enforced by the build rather than by review.

include_guard(GLOBAL)

# JUCE module translation units compiled into one of our own targets.
#
# A target that links a JUCE module compiles that module's .cpp files itself (INTERFACE_SOURCES), and
# it compiles them with that target's flags. Our libraries keep the full set (-Wconversion,
# -Wsign-conversion, -Wshadow, -Wfloat-equal) because that is what we write; JUCE's GUI sources are
# not clean under it on GCC (juce_CallOutBox.cpp, juce_GraphicsContext.cpp, juce_Typeface.cpp), and
# ci-release is GCC with -Werror.
#
# So the four checks are turned off for JUCE's own files and nothing else. The file list is not ours:
# JUCE records each module's translation units on the module target as INTERFACE_JUCE_MODULE_SOURCES,
# and _juce_module_names is JUCE's list of the modules it added. Neither is hard-coded here, so a JUCE
# upgrade that adds or renames a file is followed automatically. If a future JUCE drops either
# property this finds nothing and the warnings come back, loudly, under -Werror; it cannot fail by
# relaxing our own code.
#
# Source-file properties are per directory, so they are set in the directory that defines the
# target, which is where its INTERFACE_SOURCES are resolved. CMake places per-source options after
# the target's, so the -Wno-* here win over the target's -W*.
function(_relic_relax_juce_module_sources target)
    if(MSVC)
        return()
    endif()

    get_property(modules GLOBAL PROPERTY _juce_module_names)
    set(juce_files)
    foreach(module IN LISTS modules)
        if(TARGET ${module})
            get_target_property(files ${module} INTERFACE_JUCE_MODULE_SOURCES)
            if(files)
                list(APPEND juce_files ${files})
            endif()
        endif()
    endforeach()

    if(juce_files)
        set_source_files_properties(${juce_files}
            TARGET_DIRECTORY ${target}
            PROPERTIES COMPILE_OPTIONS
                "-Wno-conversion;-Wno-sign-conversion;-Wno-shadow;-Wno-float-equal")
    endif()
endfunction()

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
# shell that must host JUCE's translation units. Patching vendored sources, or hard-coding JUCE file
# paths that may be renamed between versions, would break on the next bump.
#
# Every other target keeps the full set and relaxes it for JUCE's own files only, from JUCE's own
# list of them (_relic_relax_juce_module_sources, above): a relic_* library or test that links a
# JUCE module compiles that module's sources too.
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

        if(NOT WARN_JUCE_SOURCES)
            _relic_relax_juce_module_sources(${target})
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
# the name so relic_finalise_engines() can generate the call that registers it.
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
        set_property(GLOBAL APPEND PROPERTY RELIC_ENGINE_VIEW_NAMES "${name}")
    endif()

    set_property(GLOBAL APPEND PROPERTY RELIC_ENGINE_TARGETS "relic_engine_${name}")
    set_property(GLOBAL APPEND PROPERTY RELIC_ENGINE_NAMES "${name}")
endfunction()

# Generates relic_engines: one translation unit that calls each engine's registration function, in
# the order relic_add_engine() listed them, plus addHostParameters(), linked against every engine
# library.
#
# This replaced whole-archive linking of self-registering engine libraries (ADR-025): whole-archive
# also forced in each library's copy of the JUCE module objects, which duplicate the consumer's own.
# An explicit, generated call has neither problem and needs no linker flags on any platform.
function(relic_finalise_engines)
    get_property(names GLOBAL PROPERTY RELIC_ENGINE_NAMES)
    get_property(engines GLOBAL PROPERTY RELIC_ENGINE_TARGETS)

    set(declarations "")
    set(calls "")
    foreach(name IN LISTS names)
        string(APPEND declarations "void relicRegisterEngine_${name}Engine();\n")
        string(APPEND calls "        relicRegisterEngine_${name}Engine();\n")
    endforeach()

    set(out "${CMAKE_BINARY_DIR}/generated/RegisteredEngines.cpp")
    file(CONFIGURE OUTPUT "${out}" CONTENT
"// Generated by relic_finalise_engines() from source/engines/engines.cmake. Do not edit.

#include \"engines/EngineBase/EngineFactory.h\"

namespace relic
{

${declarations}
void registerAllEngines() noexcept
{
    static const bool registered = []
    {
${calls}        return true;
    }();
    static_cast<void>(registered);
}

} // namespace relic
" @ONLY)

    # HostParameters.cpp calls registerAllEngines(), so it lives in this library rather than in
    # relic_engine_base, which every engine links and which therefore cannot depend on them.
    add_library(relic_engines STATIC "${out}" "${RELIC_SOURCE_ROOT}/engines/EngineBase/HostParameters.cpp")
    # Engines before relic_engine_base: they call into its factory, and a static library's symbols
    # resolve only against libraries that come after it on the link line.
    target_link_libraries(relic_engines PUBLIC ${engines} relic_engine_base relic_fx)
    target_include_directories(relic_engines PRIVATE "${RELIC_SOURCE_ROOT}")
    relic_set_warnings(relic_engines)
    set_target_properties(relic_engines PROPERTIES FOLDER "relic" POSITION_INDEPENDENT_CODE ON)

    # The same for engine views (ADR-034): relic_engine_views, one generated call per engine that
    # has a source/gui/engine_views/<Name> folder. Separate from relic_engines, so what links only
    # the engines (the preset tool, engine tests) never pulls in the GUI.
    get_property(view_names GLOBAL PROPERTY RELIC_ENGINE_VIEW_NAMES)
    get_property(views GLOBAL PROPERTY RELIC_ENGINE_VIEW_TARGETS)
    set(view_declarations "")
    set(view_calls "")
    foreach(name IN LISTS view_names)
        string(APPEND view_declarations "void relicRegisterEngineView_${name}View();\n")
        string(APPEND view_calls "        relicRegisterEngineView_${name}View();\n")
    endforeach()

    set(views_out "${CMAKE_BINARY_DIR}/generated/RegisteredEngineViews.cpp")
    file(CONFIGURE OUTPUT "${views_out}" CONTENT
"// Generated by relic_finalise_engines() from source/engines/engines.cmake. Do not edit.

#include \"EngineView.h\"

namespace relic::gui
{

${view_declarations}
void registerAllEngineViews() noexcept
{
    static const bool registered = []
    {
${view_calls}        return true;
    }();
    static_cast<void>(registered);
}

} // namespace relic::gui
" @ONLY)

    add_library(relic_engine_views STATIC "${views_out}")
    target_link_libraries(relic_engine_views PUBLIC ${views} relic_gui_kit)
    target_include_directories(relic_engine_views PRIVATE "${RELIC_SOURCE_ROOT}" "${RELIC_SOURCE_ROOT}/gui")
    relic_set_warnings(relic_engine_views)
    set_target_properties(relic_engine_views PROPERTIES FOLDER "relic" POSITION_INDEPENDENT_CODE ON)
endfunction()

# Links every registered engine into a target. Call relic::registerAllEngines() before using
# EngineFactory.
function(relic_link_engines target)
    target_link_libraries(${target} PRIVATE relic_engines)
endfunction()

# Links every engine view into a target that builds the editor (ADR-034). Call
# relic::gui::registerAllEngineViews() before building a MainView.
function(relic_link_engine_views target)
    target_link_libraries(${target} PRIVATE relic_engine_views)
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
