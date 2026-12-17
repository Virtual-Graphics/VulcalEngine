add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/tinyobjloader" "${CMAKE_BINARY_DIR}/third_party/tinyobjloader")
if(NOT TARGET stb::stb_image)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/stb" "${CMAKE_BINARY_DIR}/third_party/stb")
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/third_party_fastgltf.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/third_party_ufbx.cmake")

add_library(vulcal_asset_pipeline STATIC
    meta_data.cpp
    asset_importer.cpp
    loaders/dds_loader.cpp
    importers/model_import_utils.cpp
    importers/obj_asset_importer.cpp
    importers/material_asset_importer.cpp
    importers/texture_asset_importer.cpp
    importers/audio_asset_importer.cpp
    importers/font_asset_importer.cpp
    importers/gltf_asset_importer.cpp
    importers/fbx_asset_importer.cpp
)

target_include_directories(vulcal_asset_pipeline PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(vulcal_asset_pipeline
    PUBLIC
    vulcal_engine
    tinyobjloader::tinyobjloader
    stb::stb_image
    PRIVATE
    yaml-cpp::yaml-cpp
    fastgltf::fastgltf
    ufbx::ufbx
)
