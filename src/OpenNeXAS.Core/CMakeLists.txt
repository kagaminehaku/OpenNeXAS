cmake_minimum_required(VERSION 3.20)
project(OpenNeXAS_Core LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(ZLIB REQUIRED)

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
    src/json.cpp
    src/image_ops.cpp
    src/engine.cpp
    src/engine_call.cpp
    src/settings.cpp
    src/text_layout.cpp
    src/game.cpp
    src/game_ui.cpp
    src/nexas_api.cpp
)
target_include_directories(nexas_core_obj PUBLIC include)
target_link_libraries(nexas_core_obj PUBLIC ZLIB::ZLIB)
target_compile_definitions(nexas_core_obj PRIVATE NEXAS_BUILD_DLL HAS_ZLIB)

if(MSVC)
    target_compile_options(nexas_core_obj PRIVATE /utf-8)
endif()

add_library(nexas_core SHARED $<TARGET_OBJECTS:nexas_core_obj>)
target_include_directories(nexas_core PUBLIC include)
target_link_libraries(nexas_core PRIVATE ZLIB::ZLIB)

# Headless VM runner (desktop only): nexas_run <game folder> [file] [function] [max waits]
if(NOT ANDROID)
    add_executable(nexas_run tools/nexas_run.cpp $<TARGET_OBJECTS:nexas_core_obj>)
    target_include_directories(nexas_run PRIVATE include)
    target_link_libraries(nexas_run PRIVATE ZLIB::ZLIB)
    if(MSVC)
        target_compile_options(nexas_run PRIVATE /utf-8)
    endif()

    # Game folder checks: nexas_tools arccheck|datcheck <game> | dat <game> <file.dat>
    add_executable(nexas_tools tools/nexas_tools.cpp $<TARGET_OBJECTS:nexas_core_obj>)
    target_include_directories(nexas_tools PRIVATE include)
    target_link_libraries(nexas_tools PRIVATE ZLIB::ZLIB)
    if(MSVC)
        target_compile_options(nexas_tools PRIVATE /utf-8)
    endif()

    # C API smoke test: nexas_api_test <game folder> <save folder> [max waits]
    add_executable(nexas_api_test tools/nexas_api_test.cpp)
    target_link_libraries(nexas_api_test PRIVATE nexas_core)
    if(MSVC)
        target_compile_options(nexas_api_test PRIVATE /utf-8)
    endif()
endif()

install(TARGETS nexas_core
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
)
