include(FetchContent)

FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG        0.11.26
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
)

FetchContent_MakeAvailable(miniaudio)

if(NOT TARGET miniaudio::miniaudio)
    set(MINIAUDIO_IMPL_C "${CMAKE_CURRENT_BINARY_DIR}/generated/miniaudio_impl.c")
    file(WRITE "${MINIAUDIO_IMPL_C}"
        "#define STB_VORBIS_HEADER_ONLY\n"
        "#include \"extras/stb_vorbis.c\"\n"
        "#define MINIAUDIO_IMPLEMENTATION\n"
        "#include \"miniaudio.h\"\n"
        "#undef STB_VORBIS_HEADER_ONLY\n"
        "#include \"extras/stb_vorbis.c\"\n"
    )
    add_library(vulcal_miniaudio STATIC "${MINIAUDIO_IMPL_C}")
    target_include_directories(vulcal_miniaudio PUBLIC "${miniaudio_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(vulcal_miniaudio PRIVATE /W0)
    else()
        target_compile_options(vulcal_miniaudio PRIVATE -w)
    endif()
    if(UNIX AND NOT APPLE)
        target_link_libraries(vulcal_miniaudio PUBLIC pthread m dl)
    elseif(APPLE)
        target_link_libraries(vulcal_miniaudio PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
    endif()
    add_library(miniaudio::miniaudio ALIAS vulcal_miniaudio)
endif()
