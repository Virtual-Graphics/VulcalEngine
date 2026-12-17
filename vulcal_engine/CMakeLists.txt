if(NOT TARGET stb::stb_image)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../third_party/stb" "${CMAKE_BINARY_DIR}/third_party/stb")
endif()

file(GLOB_RECURSE VULCAL_ENGINE_SOURCES CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)

list(FILTER VULCAL_ENGINE_SOURCES EXCLUDE REGEX "^vulchovy/")

add_library(vulcal_engine STATIC ${VULCAL_ENGINE_SOURCES})

target_include_directories(vulcal_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(vulcal_engine PUBLIC
    SDL3::SDL3
    vulchovy::render
    spdlog::spdlog
    glm::glm
    EnTT::EnTT
    yaml-cpp::yaml-cpp
    miniaudio::miniaudio
    box3d
    box2d
    PRIVATE
    Lua::Lua
    sol2::sol2
    vulcal::miniz
    stb::stb_image
)

if (VULCAL_ENABLE_PROFILING)
    target_link_libraries(vulcal_engine PUBLIC Tracy::TracyClient)
    target_compile_definitions(vulcal_engine PUBLIC VULCAL_ENABLE_PROFILING)
endif()
