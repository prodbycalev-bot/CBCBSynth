# relic_gui_kit — the editor: theme, controls, displays and panels (docs/ARCHITECTURE.md §11).
#
# Depends on juce_gui_basics, relic_params, relic_modulation and relic_fx (for the effects'
# descriptors: names, ranges and units of what each FX slot parameter carries). It never sees the
# processor:
# the plugin hands it a ParameterAccess (parameters), an AudioTap (display audio) and a
# ModulationAccess (the mod matrix's routing), and that is the whole of the coupling (handoff,
# "Architecture notes"; docs/DECISIONS.md ADR-018, ADR-026).

# The embedded assets (relic_gui_assets) are declared in resources/CMakeLists.txt.

relic_add_module(relic_gui_kit
    SOURCES
        EngineView.cpp
        MainView.cpp
        binding/ParamBinding.cpp
        components/BindableControl.cpp
        components/PinMatrixGrid.cpp
        components/StepPatternEditor.cpp
        components/RotaryKnob.cpp
        components/Switches.cpp
        components/Widgets.cpp
        display/EffectScreens.cpp
        display/FilterCurve.cpp
        display/FilterResponseView.cpp
        display/ModMatrixModel.cpp
        display/ModViews.cpp
        display/ScopeView.cpp
        display/Spectrum.cpp
        panels/CentrePanels.cpp
        panels/EffectPanels.cpp
        panels/HeaderBar.cpp
        panels/PresetBrowser.cpp
        panels/Panel.cpp
        panels/EnginePage.cpp
        panels/SynthPanels.cpp
        theme/Assets.cpp
        theme/Icons.cpp
        theme/Paint.cpp
        theme/RelicLookAndFeel.cpp
    HEADERS
        EngineView.h
        MainView.h
        binding/ParamBinding.h
        binding/EffectSlotAccess.h
        binding/EngineAccess.h
        binding/ModulationAccess.h
        binding/PresetAccess.h
        binding/ParameterAccess.h
        binding/RegistryModulationAccess.h
        binding/RegistryParameterAccess.h
        components/BindableControl.h
        components/PinMatrixGrid.h
        components/StepPatternEditor.h
        components/RotaryKnob.h
        components/Switches.h
        components/Widgets.h
        display/AudioTap.h
        display/EffectScreens.h
        display/FilterCurve.h
        display/FilterResponseView.h
        display/ModMatrixModel.h
        display/ModViews.h
        display/ScopeView.h
        display/Spectrum.h
        panels/CentrePanels.h
        panels/ControlCatalogue.h
        panels/EffectPanels.h
        panels/HeaderBar.h
        panels/PresetBrowser.h
        panels/Panel.h
        panels/SynthPanels.h
        theme/Assets.h
        theme/Icons.h
        theme/Layout.h
        theme/Paint.h
        theme/RelicLookAndFeel.h
        theme/Tokens.h
    DEPS
        relic_fx
        relic_modulation
        relic_params
        juce::juce_gui_basics)

# Our headers are included as "theme/Tokens.h", "binding/...", relative to this directory.
target_include_directories(relic_gui_kit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(relic_gui_kit PRIVATE relic_gui_assets)
