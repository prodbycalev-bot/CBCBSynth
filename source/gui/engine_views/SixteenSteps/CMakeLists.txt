# Sixteen Steps' editor view (ADR-034, ADR-035): its panels, the pattern overview and the engine page
# with the pin matrix and the step pattern. Picked up by relic_add_engine(SixteenSteps) because this
# folder has a CMakeLists.txt, and registered by the generated registerAllEngineViews(). Built only
# from relic_gui_kit: no engine code.

relic_add_module(relic_view_SixteenSteps
    SOURCES
        SixteenStepsView.cpp
    HEADERS
        SixteenStepsLayout.h
        SixteenStepsView.h
    DEPS
        relic_gui_kit)
target_include_directories(relic_view_SixteenSteps PRIVATE "${RELIC_SOURCE_ROOT}/gui")
