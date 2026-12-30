cmake_minimum_required(VERSION 3.20)
project(OpenNeXAS_Core LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Windows: the C/C++ runtime linked in (/MT) and zlib from vcpkg's x64-windows-static, so
# nexas_core.dll and the tools need no DLL besides the system's: no Visual C++ Redistributable,
# no zlib DLL (whose name differs between vcpkg versions: zlib1.dll, libz.dll).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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
    src/media/mpeg_video.cpp
    src/media/movie.cpp
    src/media/system_video.cpp
    src/media/minimp3.cpp
    src/media/audio_mixer.cpp
    src/formats/nmv.cpp
    third_party/stb_vorbis/stb_vorbis.c
)
set_source_files_properties(third_party/stb_vorbis/stb_vorbis.c PROPERTIES
    COMPILE_DEFINITIONS "STB_VORBIS_NO_STDIO;STB_VORBIS_NO_PUSHDATA_API")
target_include_directories(nexas_codecs_obj PUBLIC include PRIVATE src third_party)
target_link_libraries(nexas_codecs_obj PUBLIC ZLIB::ZLIB)
if(MSVC)
    target_compile_options(nexas_codecs_obj PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<CONFIG:Debug>:/O2 /Ob2>
                           $<$<COMPILE_LANGUAGE:C>:/wd4244 /wd4245 /wd4456 /wd4457 /wd4701>)
endif()

# The builtin ids each generation's VM has a case for (support_check.cpp), read from the three
# dispatcher files whenever they change.
set(NEXAS_VM_CASES ${CMAKE_CURRENT_BINARY_DIR}/generated/vm_cases.inc)
add_custom_command(
    OUTPUT ${NEXAS_VM_CASES}
    COMMAND ${CMAKE_COMMAND} -DSRC_MAJIKOI=${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi/script_vm_majikoi.cpp
            -DSRC_AOZORA=${CMAKE_CURRENT_SOURCE_DIR}/src/games/aozora/script_vm_aozora.cpp
            -DSRC_PARFAIT=${CMAKE_CURRENT_SOURCE_DIR}/src/games/parfait/script_vm_parfait.cpp
            -DSRC_MAJIKOI_S=${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_s/script_vm_majikoi_s.cpp
            -DSRC_ZERO_EXTREME=${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_s/script_vm_zero_extreme.cpp
            -DSRC_MATERIAL_BRAVE=${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_s/script_vm_material_brave.cpp
            -DSRC_MAJIKOI_A=${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_a/script_vm_majikoi_a.cpp
            -DSRC_PARFAIT_REMAKE=${CMAKE_CURRENT_SOURCE_DIR}/src/games/parfait_remake/script_vm_parfait_remake.cpp -DOUT=${NEXAS_VM_CASES}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/vm_cases.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi/script_vm_majikoi.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/aozora/script_vm_aozora.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/parfait/script_vm_parfait.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_s/script_vm_majikoi_s.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_s/script_vm_zero_extreme.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_s/script_vm_material_brave.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/majikoi_a/script_vm_majikoi_a.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/games/parfait_remake/script_vm_parfait_remake.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/cmake/vm_cases.cmake
    COMMENT "Listing the VM's builtin cases")

# The engine sources are compiled once and used by the shared library (C API) and by the tools.
add_library(nexas_core_obj OBJECT
    src/formats/pac_archive.cpp
    src/formats/baldr_arena.cpp
    src/formats/baldr_unit.cpp
    src/formats/baldr_waz.cpp
    src/formats/grp_image.cpp
    src/formats/compression.cpp
    src/formats/zstd.cpp
    src/formats/script.cpp
    src/formats/text.cpp
    src/formats/fnt_font.cpp
    src/formats/formats.cpp
    src/formats/json.cpp
    src/vm/script_program.cpp
    src/vm/script_vm.cpp
    src/vm/engine_call.cpp
    src/engine/profile.cpp
    src/engine/exe_image.cpp
    src/engine/program_code.cpp
    src/engine/program_text.cpp
    src/engine/game_files.cpp
    src/games/majikoi/baldr_dive1.cpp
    src/games/baldr/baldr_battle_act.cpp
    src/games/baldr/baldr_battle_fight.cpp
    src/games/baldr/baldr_battle_hit.cpp
    src/games/baldr/baldr_battle_mind.cpp
    src/games/baldr/baldr_game_over.cpp
    src/games/baldr/baldr_gear.cpp
    src/games/baldr/baldr_modes.cpp
    src/games/baldr/baldr_result.cpp
    src/games/baldr/baldr_setup.cpp
    src/games/baldr/baldr_survival.cpp
    src/games/baldr/baldr_battle_object.cpp
    src/games/baldr/game_baldr_battle.cpp
    src/games/majikoi/baldr_kin.cpp
    src/games/aozora/fossette.cpp
    src/games/aozora/script_vm_fossette.cpp
    src/games/majikoi/baldr_dive1_notice.cpp
    src/games/majikoi/script_vm_baldr_2009.cpp
    src/games/majikoi/script_vm_sakahari.cpp
    src/engine/scene.cpp
    src/engine/engine.cpp
    src/engine/engine_json.cpp
    src/engine/engine_assets.cpp
    src/engine/engine_extras.cpp
    src/engine/engine_audio.cpp
    src/engine/engine_saves.cpp
    src/engine/settings.cpp
    src/engine/nexas_api.cpp
    src/engine/support_check.cpp
    src/media/image_ops.cpp
    src/game/text_layout.cpp
    src/game/game.cpp
    src/game/game_debug.cpp
    src/game/game_textures.cpp
    src/game/game_vm.cpp
    src/game/game_transitions.cpp
    src/game/game_line_effects.cpp
    src/game/game_text.cpp
    src/game/game_modes.cpp
    src/game/game_saves.cpp
    src/game/game_choices.cpp
    src/game/game_bars.cpp
    src/game/game_backlog.cpp
    src/game/game_input.cpp
    src/game/game_draw_world.cpp
    src/game/game_draw_ui.cpp
    src/game/game_movie.cpp
    src/ui/game_ui.cpp
    src/ui/confirm_window.cpp
    src/ui/classic/classic_kit.cpp
    src/ui/classic/save_screen.cpp
    src/ui/classic/backlog_screen.cpp
    src/ui/classic/extras_screen.cpp
    src/games/majikoi/script_vm_majikoi.cpp
    src/games/majikoi/majikoi_save_screen.cpp
    src/games/majikoi/majikoi_extras_screen.cpp
    src/games/majikoi/majikoi_config_screen.cpp
    src/games/majikoi_s/script_vm_majikoi_s.cpp
    src/games/majikoi_s/script_vm_material_brave.cpp
    src/games/majikoi_s/script_vm_zero_extreme.cpp
    src/games/majikoi_s/material_brave.cpp
    src/games/majikoi_a/script_vm_majikoi_a.cpp
    src/games/parfait_remake/giga_games.cpp
    src/games/parfait_remake/parfait_remake.cpp
    src/games/parfait_remake/parfait_remake_config_screen.cpp
    src/games/parfait_remake/parfait_remake_keys.cpp
    src/games/parfait_remake/parfait_remake_save_screen.cpp
    src/games/parfait_remake/script_vm_parfait_remake.cpp
    src/games/aozora/script_vm_aozora.cpp
    src/games/aozora/game_aozora.cpp
    src/games/aozora/aozora_config_screen.cpp
    src/games/aozora/aozora_event_chart.cpp
    src/games/force/engine_force.cpp
    src/games/force/arms.cpp
    src/games/force/fight.cpp
    src/games/force/fight_show.cpp
    src/games/force/fight_acting.cpp
    src/games/force/fight_attack.cpp
    src/games/force/fight_draw.cpp
    src/games/force/fight_effect.cpp
    src/games/force/fight_files.cpp
    src/games/force/fight_hit.cpp
    src/games/force/fight_look.cpp
    src/games/force/fight_machine.cpp
    src/games/force/fight_mind.cpp
    src/games/force/fight_motion.cpp
    src/games/force/force.cpp
    src/games/force/force_database.cpp
    src/games/force/force_equipment.cpp
    src/games/force/force_information.cpp
    src/games/force/force_practice.cpp
    src/games/force/force_screens.cpp
    src/games/force/force_ui.cpp
    src/games/force/game_force_fight.cpp
    src/games/force/script_vm_force.cpp
    src/games/platinum/engine_platinum.cpp
    src/games/platinum/platinum.cpp
    src/games/platinum/platinum_screens.cpp
    src/games/platinum/platinum_ui.cpp
    src/games/platinum/script_vm_platinum.cpp
    src/games/parfait/script_vm_parfait.cpp
    src/games/parfait/game_parfait.cpp
    src/games/parfait/game_ui_parfait.cpp
    src/games/parfait/parfait_config_screen.cpp
    src/games/parfait/parfait_event_sheet.cpp
    ${NEXAS_VM_CASES}
)
target_include_directories(nexas_core_obj PUBLIC include PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/generated)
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

    # Synthetic VM regression test, no game files required.
    add_executable(baldr_effects_test EXCLUDE_FROM_ALL ../../tests/baldr_effects.cpp)
    target_link_libraries(baldr_effects_test PRIVATE nexas_core_obj nexas_codecs_obj)
    if(MSVC)
        target_compile_options(baldr_effects_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Synthetic BALDR SKY occupied-slot sprite reuse test, no game files required.
    add_executable(baldr_sprite_reuse_test EXCLUDE_FROM_ALL ../../tests/baldr_sprite_reuse.cpp)
    target_link_libraries(baldr_sprite_reuse_test PRIVATE nexas_core_obj nexas_codecs_obj)
    if(MSVC)
        target_compile_options(baldr_sprite_reuse_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Synthetic BALDR SKY @r text-layout regression test, no game files required.
    add_executable(text_layout_ruby_test EXCLUDE_FROM_ALL ../../tests/text_layout_ruby.cpp)
    target_link_libraries(text_layout_ruby_test PRIVATE nexas_core_obj nexas_codecs_obj)
    if(MSVC)
        target_compile_options(text_layout_ruby_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Arena/index format test: synthetic fixtures, plus an opt-in read-only
    # corpus check when a game folder is passed (baldr_arena_test <folder>).
    add_executable(baldr_arena_test EXCLUDE_FROM_ALL ../../tests/baldr_arena.cpp)
    target_link_libraries(baldr_arena_test PRIVATE nexas_core_obj nexas_codecs_obj)
    if(MSVC)
        target_compile_options(baldr_arena_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Combat unit metadata format test: synthetic fixtures, plus an opt-in
    # read-only corpus check when a game folder is passed.
    add_executable(baldr_unit_test EXCLUDE_FROM_ALL ../../tests/baldr_unit.cpp)
    target_link_libraries(baldr_unit_test PRIVATE nexas_core_obj nexas_codecs_obj)
    if(MSVC)
        target_compile_options(baldr_unit_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Standalone combat primitive tests: header-only logic under src/games/baldr,
    # so they need only the src include path and no core/codec objects.
    add_executable(baldr_combat_clock_test EXCLUDE_FROM_ALL ../../tests/baldr_combat_clock.cpp)
    target_include_directories(baldr_combat_clock_test PRIVATE src)
    if(MSVC)
        target_compile_options(baldr_combat_clock_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    add_executable(baldr_combat_input_test EXCLUDE_FROM_ALL ../../tests/baldr_combat_input.cpp)
    target_include_directories(baldr_combat_input_test PRIVATE src)
    if(MSVC)
        target_compile_options(baldr_combat_input_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # Synthetic BALDR SKY typing-speed/hold regression test, no game files required.
    add_executable(baldr_typing_test EXCLUDE_FROM_ALL ../../tests/baldr_typing.cpp)
    target_link_libraries(baldr_typing_test PRIVATE nexas_core_obj nexas_codecs_obj)
    if(MSVC)
        target_compile_options(baldr_typing_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()

    # C API smoke test: nexas_api_test <game folder> <save folder> [max waits]
    # Parse API responses locally; the DLL exports only the C interface on Windows.
    add_executable(nexas_api_test tools/nexas_api_test.cpp src/formats/json.cpp src/formats/text.cpp)
    target_link_libraries(nexas_api_test PRIVATE nexas_core)
    if(MSVC)
        target_compile_options(nexas_api_test PRIVATE /utf-8 ${NEXAS_DEBUG_CHECKS})
    endif()
endif()

install(TARGETS nexas_core
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
)
