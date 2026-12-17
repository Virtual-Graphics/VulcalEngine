add_executable(asset_id_test asset_id.cpp)
target_link_libraries(asset_id_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(asset_manager_test asset_manager.cpp)
target_link_libraries(asset_manager_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(mesh_asset_test mesh_asset.cpp)
target_link_libraries(mesh_asset_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(material_asset_test material_asset.cpp)
target_link_libraries(material_asset_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(texture_asset_test texture_asset.cpp)
target_link_libraries(texture_asset_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(audio_asset_test audio_asset.cpp)
target_link_libraries(audio_asset_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(font_and_ui_test font_and_ui_test.cpp)
target_link_libraries(font_and_ui_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(world_runtime_test world_runtime_test.cpp)
target_link_libraries(world_runtime_test PRIVATE vulcal_engine GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(asset_id_test)
gtest_discover_tests(asset_manager_test)
gtest_discover_tests(mesh_asset_test)
gtest_discover_tests(material_asset_test)
gtest_discover_tests(texture_asset_test)
gtest_discover_tests(audio_asset_test)
gtest_discover_tests(font_and_ui_test)
gtest_discover_tests(world_runtime_test)

option(BUILD_GRAPHICS_TESTS "Build tests requiring an OpenGL 4.6 context" OFF)
if (BUILD_GRAPHICS_TESTS)
    add_executable(gpu_resource_registry_test gpu_resource_registry.cpp)
    target_link_libraries(gpu_resource_registry_test PRIVATE vulcal_engine vulchovy::glad GTest::gtest_main)
    gtest_discover_tests(gpu_resource_registry_test PROPERTIES LABELS graphics)
endif()
