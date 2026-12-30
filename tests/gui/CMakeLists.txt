# The editor (source/gui), tested without the plugin, a host or a display: MainView is built over
# the real global parameter registry and rendered into images (ADR-018).
relic_add_test(relic_gui_tests
    SOURCES
        GuiTestListener.cpp
        BindingTests.cpp
        DisplayTests.cpp
        EffectSlotGuiTests.cpp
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
