add_library(vulcal_editor_state STATIC
    core/editor_session.cpp
    editing/scene_interaction.cpp
    editing/scene_structure.cpp
    history/edit_history.cpp
    services/play_session.cpp
    services/scene_document.cpp
    editor_camera.cpp
    project/scene/default_scene.cpp
    project/project_manager.cpp
    project/project_session.cpp
)
target_include_directories(vulcal_editor_state PUBLIC "${PROJECT_SOURCE_DIR}/apps")
target_link_libraries(vulcal_editor_state PUBLIC vulcal_engine yaml-cpp::yaml-cpp)

if (NOT BUILD_APPS)
    return()
endif()

include("${PROJECT_SOURCE_DIR}/cmake/third_party_imguizmo.cmake")

FetchContent_GetProperties(imgui SOURCE_DIR IMGUI_SOURCE_DIR)

set(ROBOTO_FONT_INPUT "${IMGUI_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf")
set(ROBOTO_FONT_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/roboto_font_data.cpp")
add_custom_command(
    OUTPUT "${ROBOTO_FONT_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        -DINPUT=${ROBOTO_FONT_INPUT}
        -DOUTPUT=${ROBOTO_FONT_CPP}
        -DSYMBOL=kRobotoFontData
        -P "${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake"
    DEPENDS "${ROBOTO_FONT_INPUT}" "${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake"
    COMMENT "Embedding Roboto-Medium UI font"
)

set(LUCIDE_FONT_INPUT "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/lucide.ttf")
set(LUCIDE_FONT_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/lucide_font_data.cpp")
add_custom_command(
    OUTPUT "${LUCIDE_FONT_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        -DINPUT=${LUCIDE_FONT_INPUT}
        -DOUTPUT=${LUCIDE_FONT_CPP}
        -DSYMBOL=kLucideFontData
        -P "${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake"
    DEPENDS "${LUCIDE_FONT_INPUT}" "${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake"
    COMMENT "Embedding Lucide icon font"
)

add_library(vulcal_editor_lib STATIC
    core/editor_registry.cpp
    operators/operator_dispatch.cpp
    dialogs/operator_dialog.cpp
    settings/settings_storage.cpp
    settings/preferences.cpp
    workspace/workspace_storage.cpp
    workspace/workspace_persistence.cpp
    workspace/workspace.cpp
    workspace/workspace_bars.cpp
    ui/editor_style.cpp
    ui/operator_ui.cpp
    ui/property_ui.cpp
    ui/ui_layout.cpp
    plugins/component_drawers.cpp
    plugins/entity_plugin.cpp
    plugins/builtin_plugins.cpp
    plugins/command_search.cpp
    plugins/console_log.cpp
    plugins/console_plugin.cpp
    plugins/preferences_plugin.cpp
    plugins/command_search_plugin.cpp
    plugins/project_plugin.cpp
    plugins/build_plugin.cpp
    plugins/scene_plugin.cpp
    plugins/asset_plugin.cpp
    plugins/viewport_plugin.cpp
    plugins/workspace_plugin.cpp
    editor_layer.cpp
    panels/viewport_panel.cpp
    panels/hierarchy_panel.cpp
    panels/inspector_panel.cpp
    "${ROBOTO_FONT_CPP}"
    "${LUCIDE_FONT_CPP}"
    "${IMGUI_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
)
target_include_directories(vulcal_editor_lib PUBLIC "${PROJECT_SOURCE_DIR}/third_party/iconfont")
target_compile_definitions(vulcal_editor_lib PRIVATE ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
target_link_libraries(vulcal_editor_lib PUBLIC vulcal_editor_state vulcal_app_imgui PRIVATE vulcal_asset_pipeline imguizmo::imguizmo yaml-cpp::yaml-cpp)

add_executable(vulcal_editor main.cpp)
target_link_libraries(vulcal_editor PRIVATE vulcal_editor_lib)
