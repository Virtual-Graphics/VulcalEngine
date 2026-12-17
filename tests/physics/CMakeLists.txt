add_executable(physics_3d_test physics_3d.cpp)
target_link_libraries(physics_3d_test PRIVATE vulcal_engine GTest::gtest_main)

add_executable(physics_2d_test physics_2d.cpp)
target_link_libraries(physics_2d_test PRIVATE vulcal_engine GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(physics_3d_test)
gtest_discover_tests(physics_2d_test)
