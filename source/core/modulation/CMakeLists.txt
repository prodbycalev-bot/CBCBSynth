# relic_modulation — the modulation system (docs/ARCHITECTURE.md §5): the source catalogue, the
# 32-slot routing, the plan compiler with meta-modulation and loop rejection, and the evaluator.
#
# No JUCE: routing is data, the compiler runs on the message thread and the evaluator on the audio
# thread, and none of it needs more than the parameter registry.

relic_add_module(relic_modulation
    SOURCES
        ModMatrix.cpp
        ModParams.cpp
        ModPlan.cpp
        ModSource.cpp
    HEADERS
        ModMatrix.h
        ModParams.h
        ModPlan.h
        ModRouting.h
        ModSource.h
    DEPS
        relic_params
        relic_util
    NO_GUI)
