include(FetchContent)

FetchContent_Declare(
    ufbx
    GIT_REPOSITORY https://github.com/ufbx/ufbx.git
    GIT_TAG        v0.25.0
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
)

FetchContent_MakeAvailable(ufbx)

if(NOT TARGET ufbx::ufbx)
    add_library(ufbx STATIC "${ufbx_SOURCE_DIR}/ufbx.c")
    target_include_directories(ufbx PUBLIC "${ufbx_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(ufbx PRIVATE /W0)
    else()
        target_compile_options(ufbx PRIVATE -w)
    endif()
    add_library(ufbx::ufbx ALIAS ufbx)
endif()
