# Developer tools. Not shipped, not linked into the plugin.

add_executable(relic_param_manifest ParamManifestTool.cpp)
target_link_libraries(relic_param_manifest PRIVATE relic_params)
target_include_directories(relic_param_manifest PRIVATE "${RELIC_SOURCE_ROOT}")
relic_set_warnings(relic_param_manifest)
relic_link_engines(relic_param_manifest)
set_target_properties(relic_param_manifest PROPERTIES FOLDER "tools")

# Renders the editor to a PNG, for comparing it with the handoff reference and checking scales.
add_executable(relic_gui_snapshot GuiSnapshotTool.cpp)
target_link_libraries(relic_gui_snapshot PRIVATE relic_gui_kit relic_params relic_presets relic_factory_bank)
target_include_directories(relic_gui_snapshot PRIVATE "${RELIC_SOURCE_ROOT}")
relic_set_warnings(relic_gui_snapshot)
relic_link_engines(relic_gui_snapshot)
relic_link_engine_views(relic_gui_snapshot)
target_include_directories(relic_gui_snapshot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(relic_gui_snapshot PROPERTIES FOLDER "tools")

# Writes the factory preset bank from tools/presets/*Bank.h (see FactoryPresetTool.cpp).
add_executable(relic_factory_presets presets/FactoryPresetTool.cpp)
target_link_libraries(relic_factory_presets PRIVATE relic_presets relic_params relic_fx relic_modulation)
target_include_directories(relic_factory_presets PRIVATE "${RELIC_SOURCE_ROOT}")
relic_set_warnings(relic_factory_presets)
relic_link_engines(relic_factory_presets)
set_target_properties(relic_factory_presets PROPERTIES FOLDER "tools")
