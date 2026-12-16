include(FetchContent)

set(FASTGLTF_COMPILE_AS_CPP20 ON CACHE BOOL "" FORCE)
set(FASTGLTF_BUILD_TESTS      OFF CACHE BOOL "" FORCE)
set(FASTGLTF_BUILD_EXAMPLES   OFF CACHE BOOL "" FORCE)
set(FASTGLTF_BUILD_DOCS       OFF CACHE BOOL "" FORCE)
set(FASTGLTF_INSTALL          OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    fastgltf
    GIT_REPOSITORY https://github.com/spnda/fastgltf.git
    GIT_TAG        v0.8.0
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
)

FetchContent_MakeAvailable(fastgltf)
