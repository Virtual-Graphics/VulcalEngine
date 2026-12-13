add_executable(reflection_test registry.cpp property.cpp serialization.cpp lua.cpp)
target_link_libraries(reflection_test PRIVATE vulcal_engine GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(reflection_test)
