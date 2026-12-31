# The editor (source/gui), tested without the plugin, a host or a display: MainView is built over
# the real global parameter registry and rendered into images (ADR-018).
relic_add_test(relic_gui_tests
    SOURCES
        GuiTestListener.cpp
        BindingTests.cpp
        DisplayTests.cpp
        EffectSlotGuiTests.cpp
        EngineViewGuiTests.cpp
        ModMatrixGuiTests.cpp
        PresetGuiTests.cpp
        ReviewDocTests.cpp
    DEPS
        relic_gui_kit
        relic_params
    LABELS
        "gui")
# The registry the editor binds to includes every engine's parameters (addHostParameters).
relic_link_engines(relic_gui_tests)
# Every engine view, so the editor under test has Matrix VC's panels as the plugin does (ADR-034),
# and tools/FactoryEngineAccess.h for an EngineAccess without a processor.
relic_link_engine_views(relic_gui_tests)
target_include_directories(relic_gui_tests PRIVATE "${RELIC_SOURCE_ROOT}/../tools")
