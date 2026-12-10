# Developer tools. Not shipped, not linked into the plugin.

add_executable(relic_param_manifest ParamManifestTool.cpp)
target_link_libraries(relic_param_manifest PRIVATE relic_params)
target_include_directories(relic_param_manifest PRIVATE "${RELIC_SOURCE_ROOT}")
relic_set_warnings(relic_param_manifest)
set_target_properties(relic_param_manifest PROPERTIES FOLDER "tools")
