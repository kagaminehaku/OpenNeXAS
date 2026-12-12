cmake_minimum_required(VERSION 3.20)
project(OpenNeXAS_Core LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(ZLIB REQUIRED)
if(UNIX AND NOT ANDROID)
    find_package(Threads REQUIRED)
endif()

# The movie decoders (MPEG-1 video, minimp3) and the sound mixer (stb_vorbis) are built optimised in
# Debug as well: unoptimised, opening the 91 s opening takes 7.5 s. /RTC (Debug default) cannot go with /O2, so it is taken
# out of the Debug flags and given back to the other targets.
if(MSVC)
    string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
    set(NEXAS_DEBUG_CHECKS $<$<CONFIG:Debug>:/RTC1>)
endif()
add_library(nexas_codecs_obj OBJECT
    src/mpeg_video.cpp
    src/movie.cpp
    src/minimp3.cpp
    src/audio_mixer.cpp
    third_party/stb_vorbis/stb_vorbis.c
)
set_source_files_properties(third_party/stb_vorbis/stb_vorbis.c PROPERTIES
    COMPILE_DEFINITIONS "STB_VORBIS_NO_STDIO;STB_VORBIS_NO_PUSHDATA_API")
target_include_directories(nexas_codecs_obj PUBLIC include PRIVATE third_party)
if(MSVC)
    target_compile_options(nexas_codecs_obj PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<CONFIG:Debug>:/O2 /Ob2>
                           $<$<COMPILE_LANGUAGE:C>:/wd4244 /wd4245 /wd4456 /wd4457 /wd4701>)
endif()

# The builtin ids each generation's VM has a case for (support_check.cpp), read from the three
# dispatcher files whenever they change.
set(NEXAS_VM_CASES ${CMAKE_CURRENT_BINARY_DIR}/generated/vm_cases.inc)
add_custom_command(
    OUTPUT ${NEXAS_VM_CASES}
    COMMAND ${CMAKE_COMMAND} -DSRC_MAJIKOI=${CMAKE_CURRENT_SOURCE_DIR}/src/script_vm_majikoi.cpp
            -DSRC_AOZORA=${CMAKE_CURRENT_SOURCE_DIR}/src/script_vm_aozora.cpp
            -DSRC_PARFAIT=${CMAKE_CURRENT_SOURCE_DIR}/src/script_vm_parfait.cpp -DOUT=${NEXAS_VM_CASES}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/vm_cases.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/script_vm_majikoi.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/script_vm_aozora.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/script_vm_parfait.cpp ${CMAKE_CURRENT_SOURCE_DIR}/cmake/vm_cases.cmake
    COMMENT "Listing the VM's builtin cases")

# The engine sources are compiled once and used by the shared library (C API) and by the tools.
add_library(nexas_core_obj OBJECT
    src/pac_archive.cpp
    src/grp_image.cpp
    src/compression.cpp
    src/script.cpp
    src/text.cpp
    src/formats.cpp
    src/profile.cpp
    src/script_program.cpp
    src/scene.cpp
    src/script_vm.cpp
    src/script_vm_majikoi.cpp
    src/script_vm_aozora.cpp
    src/script_vm_parfait.cpp
    src/json.cpp
    src/image_ops.cpp
    src/engine.cpp
    src/engine_call.cpp
    src/settings.cpp
    src/text_layout.cpp
    src/game.cpp
    src/game_aozora.cpp
    src/game_parfait.cpp
    src/game_ui.cpp
    src/game_ui_aozora.cpp
    src/game_ui_parfait.cpp
    src/nexas_api.cpp
    src/support_check.cpp
    ${NEXAS_VM_CASES}
)
target_include_directories(nexas_core_obj PUBLIC include PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(nexas_core_obj PUBLIC ZLIB::ZLIB)
target_compile_definitions(nexas_core_obj PRIVATE NEXAS_BUILD_DLL HAS_ZLIB)

if(MSVC)
    target_compile_options(nexas_core_obj PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
endif()

add_library(nexas_core SHARED $<TARGET_OBJECTS:nexas_core_obj> $<TARGET_OBJECTS:nexas_codecs_obj>)
target_include_directories(nexas_core PUBLIC include)
target_link_libraries(nexas_core PRIVATE ZLIB::ZLIB)
if(UNIX AND NOT ANDROID)
    target_link_libraries(nexas_core PRIVATE Threads::Threads)
endif()

# Headless VM runner (desktop only): nexas_run <game folder> [file] [function] [max waits]
if(NOT ANDROID)
    add_executable(nexas_run tools/nexas_run.cpp $<TARGET_OBJECTS:nexas_core_obj> $<TARGET_OBJECTS:nexas_codecs_obj>)
    target_include_directories(nexas_run PRIVATE include)
    target_link_libraries(nexas_run PRIVATE ZLIB::ZLIB)
    if(MSVC)
        target_compile_options(nexas_run PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Game folder checks: nexas_tools arccheck|datcheck <game> | dat <game> <file.dat>
    add_executable(nexas_tools tools/nexas_tools.cpp $<TARGET_OBJECTS:nexas_core_obj> $<TARGET_OBJECTS:nexas_codecs_obj>)
    target_include_directories(nexas_tools PRIVATE include)
    target_link_libraries(nexas_tools PRIVATE ZLIB::ZLIB)
    if(MSVC)
        target_compile_options(nexas_tools PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # C API smoke test: nexas_api_test <game folder> <save folder> [max waits]
    add_executable(nexas_api_test tools/nexas_api_test.cpp)
    target_link_libraries(nexas_api_test PRIVATE nexas_core)
    if(MSVC)
        target_compile_options(nexas_api_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()
endif()

install(TARGETS nexas_core
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
)
