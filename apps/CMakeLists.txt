if (BUILD_APPS)
    add_subdirectory(common)
    add_subdirectory(asset_import)
    add_subdirectory(model_viewer)
    add_subdirectory(vulcal_player)
    add_subdirectory(vulcal_build)
endif()

# Tests also use the editor state library without building the UI.
add_subdirectory(vulcal_editor)
