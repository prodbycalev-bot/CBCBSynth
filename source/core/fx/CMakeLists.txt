# relic_fx — the effects rack and its units (docs/ARCHITECTURE.md §10, ADR-007).
#
# No JUCE: like the engines' DSP, effects are plain C++ over relic_dsp. Units live in
# units/<Name>/ and are listed, one line each, in units/units.cmake; registerAllEffects() is
# generated from that list, as registerAllEngines() is from engines.cmake (ADR-025).

set(RELIC_FX_UNIT_SOURCES "")
set(RELIC_FX_UNIT_NAMES "")

# relic_add_effect(Name): compiles units/<Name>/<Name>Effect.cpp into relic_fx and registers
# <Name>Effect, whose .cpp holds RELIC_REGISTER_EFFECT(<Name>Effect).
macro(relic_add_effect name)
    set(_unit_dir "${CMAKE_CURRENT_SOURCE_DIR}/units/${name}")
    if(NOT EXISTS "${_unit_dir}/${name}Effect.cpp")
        message(FATAL_ERROR "relic_add_effect(${name}): no ${name}Effect.cpp in ${_unit_dir}")
    endif()
    list(APPEND RELIC_FX_UNIT_SOURCES "${_unit_dir}/${name}Effect.cpp" "${_unit_dir}/${name}Effect.h")
    list(APPEND RELIC_FX_UNIT_NAMES "${name}")
endmacro()

include(units/units.cmake)

set(_declarations "")
set(_calls "")
foreach(name IN LISTS RELIC_FX_UNIT_NAMES)
    string(APPEND _declarations "void relicRegisterEffect_${name}Effect();\n")
    string(APPEND _calls "        relicRegisterEffect_${name}Effect();\n")
endforeach()

set(_generated "${CMAKE_BINARY_DIR}/generated/RegisteredEffects.cpp")
file(CONFIGURE OUTPUT "${_generated}" CONTENT
"// Generated from source/core/fx/units/units.cmake. Do not edit.

#include \"core/fx/EffectFactory.h\"

namespace relic
{

${_declarations}
void registerAllEffects() noexcept
{
    static const bool registered = []
    {
${_calls}        return true;
    }();
    static_cast<void>(registered);
}

} // namespace relic
" @ONLY)

relic_add_module(relic_fx
    SOURCES
        EffectFactory.cpp
        FxParams.cpp
        FxRack.cpp
        ${RELIC_FX_UNIT_SOURCES}
        "${_generated}"
    HEADERS
        Effect.h
        EffectFactory.h
        FxParams.h
        FxRack.h
    DEPS
        relic_dsp
        relic_modulation
        relic_params
        relic_util
    NO_GUI)
