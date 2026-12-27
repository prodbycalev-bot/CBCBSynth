# Developer tools. Not shipped, not linked into the plugin.

add_executable(relic_param_manifest ParamManifestTool.cpp)
target_link_libraries(relic_param_manifest PRIVATE relic_params)
target_include_directories(relic_param_manifest PRIVATE "${RELIC_SOURCE_ROOT}")
relic_set_warnings(relic_param_manifest)
relic_link_engines(relic_param_manifest)
set_target_properties(relic_param_manifest PROPERTIES FOLDER "tools")

# Renders the editor to a PNG, for comparing it with the handoff reference and checking scales.
add_executable(relic_gui_snapshot GuiSnapshotTool.cpp)
target_link_libraries(relic_gui_snapshot PRIVATE relic_gui_kit relic_params)
target_include_directories(relic_gui_snapshot PRIVATE "${RELIC_SOURCE_ROOT}")
relic_set_warnings(relic_gui_snapshot)
relic_link_engines(relic_gui_snapshot)
set_target_properties(relic_gui_snapshot PROPERTIES FOLDER "tools")
