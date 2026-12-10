# relic_util — lock-free primitives, RT-safety instrumentation, deterministic RNG.
#
# The bottom of the dependency graph: depends on nothing in-repo and on no JUCE module beyond
# juce_core (docs/ARCHITECTURE.md §2).

relic_add_module(relic_util
    SOURCES
        RtGuard.cpp
        RtLog.cpp
    HEADERS
        Denormals.h
        ReleasePool.h
        Rng.h
        RtGuard.h
        RtLog.h
        RtMutex.h
        SpscFifo.h
    DEPS
        relic_config
        juce::juce_core
    NO_GUI)

# RELIC_RT_CHECKS is PUBLIC: RtGuard.h and RtMutex.h both branch on it, so every target that
# includes them must agree with the one that compiled RtGuard.cpp, or the global operator new
# replacement and the header-side checks disagree about whether checking is on.
target_compile_definitions(relic_util PUBLIC RELIC_RT_CHECKS=$<BOOL:${RELIC_RT_CHECKS}>)
