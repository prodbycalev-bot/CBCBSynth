# Matrix VC's editor view (ADR-034): its panels, the joystick and the pin matrix page. Picked up by
# relic_add_engine(MatrixVC) because this folder has a CMakeLists.txt, and registered by the
# generated registerAllEngineViews(). Built only from relic_gui_kit: no engine code.

relic_add_module(relic_view_MatrixVC
    SOURCES
        MatrixVCView.cpp
    HEADERS
        MatrixVCLayout.h
        MatrixVCView.h
    DEPS
        relic_gui_kit)
target_include_directories(relic_view_MatrixVC PRIVATE "${RELIC_SOURCE_ROOT}/gui")
