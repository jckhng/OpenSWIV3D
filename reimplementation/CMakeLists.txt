cmake_minimum_required(VERSION 3.16)
project(swiv3d_reimplementation VERSION 0.1.0 LANGUAGES C CXX)

add_library(swiv3d_smacker SHARED third_party/libsmacker/smacker.c)
# libsmacker uses plain char for signed status codes internally.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(swiv3d_smacker PRIVATE -fsigned-char)
endif()
set_target_properties(swiv3d_smacker PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(swiv3d_core
    src/alpha.cpp
    src/asset_pack.cpp
    src/asset_pack_render.cpp
    src/assets.cpp
    src/atomic_file.cpp
    src/edition.cpp
    src/audio.cpp
    src/bosses.cpp
    src/campaign.cpp
    src/cd_audio.cpp
    src/buggy_assist.cpp
    src/combat.cpp
    src/combat_effects.cpp
    src/destruction.cpp
    src/combat_lighting.cpp
    src/cutscene.cpp
    src/effects_render.cpp
    src/enemy_weapons.cpp
    src/flight.cpp
    src/frontend.cpp
    src/game_text.cpp
    src/ground_effects.cpp
    src/hud.cpp
    src/repair_guide.cpp
    src/input_script.cpp
    src/later_bosses.cpp
    src/lunar_actors.cpp
    src/mars_actors.cpp
    src/menu_render.cpp
    src/mission.cpp
    src/mission_actors.cpp
    src/mission_render.cpp
    src/terrain_filter.cpp
    src/movie_sound.cpp
    src/pcm_mixer.cpp
    src/profile_file.cpp
    src/raster.cpp
    src/screen_grab.cpp
    src/special_families.cpp
    src/suspend.cpp
    src/replay.cpp
    src/alien_actors.cpp
    src/vehicles.cpp
    src/weapon_actors.cpp
    src/weapons.cpp
)
target_include_directories(swiv3d_core PUBLIC include)
find_package(Threads REQUIRED)
target_link_libraries(swiv3d_core PRIVATE swiv3d_smacker Threads::Threads)
target_compile_features(swiv3d_core PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(swiv3d_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(swiv3d_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(swiv3d_assets src/main.cpp)
target_link_libraries(swiv3d_assets PRIVATE swiv3d_core)

add_executable(swiv3d_frontend src/frontend_main.cpp)
target_link_libraries(swiv3d_frontend PRIVATE swiv3d_core)

option(SWIV3D_SDL_HOST "Build the SDL2/OpenGL host" OFF)
option(SWIV3D_GPU_TESTS "Build offscreen EGL/GLES renderer tests" OFF)

add_executable(swiv3d_player src/player_main.cpp)
if(WIN32)
    enable_language(RC)
    target_sources(swiv3d_player PRIVATE src/setup_win32.cpp src/setup.rc)
    target_link_libraries(swiv3d_player PRIVATE user32 ole32 uuid)
    add_custom_command(TARGET swiv3d_player POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:swiv3d_player>
                $<TARGET_FILE_DIR:swiv3d_player>/OpenSWIV3D.exe)
endif()
add_library(swiv3d_native_options src/menu_text.cpp src/mission_records.cpp src/native_options.cpp src/native_menu.cpp src/native_campaign.cpp src/tactical_map.cpp src/native_input.cpp src/controller_options.cpp src/pad_input.cpp)
set(menu_catalog "${CMAKE_CURRENT_SOURCE_DIR}/translations/menus.tsv")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${menu_catalog}")
file(READ "${menu_catalog}" MENU_STRINGS)
if(MENU_STRINGS MATCHES "[)]swiv[\"]")
    message(FATAL_ERROR "Invalid menu string delimiter")
endif()
string(REPLACE "\n" ")swiv\",\nLR\"swiv(" MENU_STRINGS "${MENU_STRINGS}")
configure_file(src/menu_catalog.hpp.in menu_catalog.hpp @ONLY)
target_include_directories(swiv3d_native_options PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
if(MSVC)
    target_compile_options(swiv3d_native_options PRIVATE /utf-8)
endif()
target_link_libraries(swiv3d_native_options PUBLIC swiv3d_core)
target_compile_features(swiv3d_native_options PUBLIC cxx_std_17)
target_include_directories(swiv3d_native_options PUBLIC include)
target_link_libraries(swiv3d_player PRIVATE swiv3d_core swiv3d_native_options)
if(WIN32 AND NOT SWIV3D_SDL_HOST)
    target_sources(swiv3d_player PRIVATE src/window_win32.cpp src/audio_win32.cpp src/device_input_win32.cpp)
    target_link_libraries(swiv3d_player PRIVATE user32 gdi32 winmm xinput9_1_0)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(swiv3d_suspend_tests tests/suspend_tests.cpp)
    target_link_libraries(swiv3d_suspend_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_suspend COMMAND swiv3d_suspend_tests)
    add_executable(swiv3d_motion_tests tests/motion_tests.cpp)
    target_link_libraries(swiv3d_motion_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_motion COMMAND swiv3d_motion_tests)
    add_executable(swiv3d_native_menu_tests tests/native_menu_tests.cpp)
    target_link_libraries(swiv3d_native_menu_tests PRIVATE swiv3d_native_options)
    add_test(NAME swiv3d_native_menu COMMAND swiv3d_native_menu_tests)
    add_executable(swiv3d_native_input_tests tests/native_input_tests.cpp)
    target_link_libraries(swiv3d_native_input_tests PRIVATE swiv3d_native_options)
    add_test(NAME swiv3d_native_input COMMAND swiv3d_native_input_tests)
    add_executable(swiv3d_native_options_tests tests/native_options_tests.cpp)
    target_link_libraries(swiv3d_native_options_tests PRIVATE swiv3d_native_options Threads::Threads)
    add_test(NAME swiv3d_native_options COMMAND swiv3d_native_options_tests)
    add_executable(swiv3d_movie_device tests/movie_device_main.cpp)
    target_link_libraries(swiv3d_movie_device PRIVATE swiv3d_core)
    add_executable(swiv3d_video_presenter tests/video_presenter_main.cpp)
    target_link_libraries(swiv3d_video_presenter PRIVATE swiv3d_core)
    add_executable(swiv3d_device_audio tests/device_audio_main.cpp)
    target_link_libraries(swiv3d_device_audio PRIVATE swiv3d_core)
    add_executable(swiv3d_device_clock tests/device_clock_main.cpp)
    target_include_directories(swiv3d_device_clock PRIVATE include)
    target_compile_features(swiv3d_device_clock PRIVATE cxx_std_17)
    add_executable(swiv3d_audio_mix tests/audio_mix_main.cpp)
    target_link_libraries(swiv3d_audio_mix PRIVATE swiv3d_core)
    add_executable(swiv3d_controller_session tests/controller_session_main.cpp)
    target_link_libraries(swiv3d_controller_session PRIVATE swiv3d_core)
    if(MSVC)
        # The retained-session fixture keeps more than 1 MiB of snapshot data.
        math(EXPR controller_fixture_stack_bytes "4 * 1024 * 1024")
        target_link_options(swiv3d_controller_session PRIVATE "/STACK:${controller_fixture_stack_bytes}")
    endif()
    add_executable(swiv3d_edition_tests tests/edition_tests.cpp)
    target_link_libraries(swiv3d_edition_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_edition COMMAND swiv3d_edition_tests)
    add_executable(swiv3d_device_input_tests tests/device_input_tests.cpp src/device_input_win32.cpp)
    target_include_directories(swiv3d_device_input_tests PRIVATE tests/win32_mock)
    target_link_libraries(swiv3d_device_input_tests PRIVATE swiv3d_native_options)
    add_test(NAME swiv3d_device_input COMMAND swiv3d_device_input_tests)
    add_executable(swiv3d_menu_scene tests/menu_scene_main.cpp)
    target_link_libraries(swiv3d_menu_scene PRIVATE swiv3d_core)
    add_executable(swiv3d_presentation tests/presentation_main.cpp)
    target_link_libraries(swiv3d_presentation PRIVATE swiv3d_core)
    add_executable(swiv3d_cutscene_tests tests/cutscene_tests.cpp)
    target_link_libraries(swiv3d_cutscene_tests PRIVATE swiv3d_core swiv3d_smacker)
    add_test(NAME swiv3d_cutscene COMMAND swiv3d_cutscene_tests)
    add_executable(swiv3d_ground_effects_tests tests/ground_effects_tests.cpp)
    target_link_libraries(swiv3d_ground_effects_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_ground_effects COMMAND swiv3d_ground_effects_tests)
    add_executable(swiv3d_mixer tests/mixer_main.cpp)
    target_link_libraries(swiv3d_mixer PRIVATE swiv3d_core)
    add_executable(swiv3d_render_fixture tests/render_fixture_main.cpp)
    target_link_libraries(swiv3d_render_fixture PRIVATE swiv3d_core)
    if(WIN32)
        add_executable(swiv3d_audio_output tests/audio_output_main.cpp src/audio_win32.cpp)
        target_link_libraries(swiv3d_audio_output PRIVATE swiv3d_core winmm)
    endif()
    add_executable(swiv3d_audio tests/audio_main.cpp)
    target_link_libraries(swiv3d_audio PRIVATE swiv3d_core)
    add_executable(swiv3d_later tests/later_main.cpp)
    target_link_libraries(swiv3d_later PRIVATE swiv3d_core)
    add_executable(swiv3d_audio_clock_tests tests/audio_clock_tests.cpp)
    target_link_libraries(swiv3d_audio_clock_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_audio_clock COMMAND swiv3d_audio_clock_tests)
    add_executable(swiv3d_session tests/session_main.cpp)
    target_link_libraries(swiv3d_session PRIVATE swiv3d_core)
    add_executable(swiv3d_campaign tests/campaign_main.cpp)
    target_link_libraries(swiv3d_campaign PRIVATE swiv3d_core)
    add_executable(swiv3d_progression tests/progression_main.cpp)
    target_link_libraries(swiv3d_progression PRIVATE swiv3d_core)
    add_executable(swiv3d_campaign_replay tests/campaign_replay_main.cpp)
    target_link_libraries(swiv3d_campaign_replay PRIVATE swiv3d_core)
    add_executable(swiv3d_campaign_audit tests/campaign_audit_main.cpp)
    target_link_libraries(swiv3d_campaign_audit PRIVATE swiv3d_core)
    add_executable(swiv3d_continuous tests/continuous_main.cpp)
    target_link_libraries(swiv3d_continuous PRIVATE swiv3d_core)
    add_executable(swiv3d_scenario tests/scenario_main.cpp)
    target_link_libraries(swiv3d_scenario PRIVATE swiv3d_core)
    add_executable(swiv3d_asset_pack_tests tests/asset_pack_tests.cpp)
    target_link_libraries(swiv3d_asset_pack_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_asset_pack COMMAND swiv3d_asset_pack_tests)
    add_executable(swiv3d_lighting_tests tests/lighting_tests.cpp)
    target_link_libraries(swiv3d_lighting_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_lighting COMMAND swiv3d_lighting_tests)
    add_executable(swiv3d_effects_tests tests/effects_tests.cpp)
    target_link_libraries(swiv3d_effects_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_effects COMMAND swiv3d_effects_tests)
    add_executable(swiv3d_visibility_tests tests/visibility_tests.cpp)
    target_link_libraries(swiv3d_visibility_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_visibility COMMAND swiv3d_visibility_tests)
    add_executable(swiv3d_asset_tests tests/assets_tests.cpp)
    target_link_libraries(swiv3d_asset_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_assets COMMAND swiv3d_asset_tests)
    add_executable(swiv3d_frontend_tests tests/frontend_tests.cpp)
    target_link_libraries(swiv3d_frontend_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_frontend COMMAND swiv3d_frontend_tests)
    add_executable(swiv3d_mission_tests tests/mission_tests.cpp)
    target_link_libraries(swiv3d_mission_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_mission COMMAND swiv3d_mission_tests)
    add_executable(swiv3d_alpha_tests tests/alpha_tests.cpp)
    target_link_libraries(swiv3d_alpha_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_alpha COMMAND swiv3d_alpha_tests)
    add_executable(swiv3d_flight_tests tests/flight_tests.cpp)
    target_link_libraries(swiv3d_flight_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_flight COMMAND swiv3d_flight_tests)
    add_executable(swiv3d_combat_tests tests/combat_tests.cpp)
    target_link_libraries(swiv3d_combat_tests PRIVATE swiv3d_core)
    add_test(NAME swiv3d_combat COMMAND swiv3d_combat_tests)
    add_executable(swiv3d_window_tests tests/window_tests.cpp src/window_win32.cpp)
    target_include_directories(swiv3d_window_tests PRIVATE tests/win32_mock)
    target_link_libraries(swiv3d_window_tests PRIVATE swiv3d_core swiv3d_native_options)
    add_test(NAME swiv3d_window COMMAND swiv3d_window_tests)
endif()

if(SWIV3D_SDL_HOST OR SWIV3D_GPU_TESTS)
    find_package(SDL2 CONFIG QUIET)
    if(NOT TARGET SDL2::SDL2 OR SWIV3D_GPU_TESTS)
        find_package(PkgConfig REQUIRED)
    endif()
    if(TARGET SDL2::SDL2)
        set(swiv3d_sdl SDL2::SDL2)
    else()
        pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
        set(swiv3d_sdl PkgConfig::SDL2)
    endif()
    add_library(swiv3d_gles src/gles_renderer.cpp)
    target_link_libraries(swiv3d_gles PUBLIC swiv3d_core PRIVATE swiv3d_native_options ${swiv3d_sdl})
    if(SWIV3D_SDL_HOST)
        set_target_properties(swiv3d_player PROPERTIES BUILD_RPATH_USE_ORIGIN TRUE)
        target_sources(swiv3d_player PRIVATE src/window_sdl.cpp src/audio_sdl.cpp src/device_input_sdl.cpp)
        target_compile_definitions(swiv3d_player PRIVATE SWIV3D_SDL_HOST SDL_MAIN_HANDLED)
        target_link_libraries(swiv3d_player PRIVATE swiv3d_gles ${swiv3d_sdl})
        if(BUILD_TESTING)
            add_executable(swiv3d_sdl_tests tests/sdl_tests.cpp src/window_sdl.cpp src/audio_sdl.cpp src/device_input_sdl.cpp)
            target_compile_definitions(swiv3d_sdl_tests PRIVATE SWIV3D_SDL_HOST SDL_MAIN_HANDLED)
            target_link_libraries(swiv3d_sdl_tests PRIVATE swiv3d_gles swiv3d_native_options ${swiv3d_sdl})
            add_executable(swiv3d_desktop_gl_tests tests/gpu_tests.cpp)
            target_compile_definitions(swiv3d_desktop_gl_tests PRIVATE SWIV3D_DESKTOP_GL_TEST SDL_MAIN_HANDLED)
            target_link_libraries(swiv3d_desktop_gl_tests PRIVATE swiv3d_gles ${swiv3d_sdl})
            add_test(NAME swiv3d_sdl COMMAND swiv3d_sdl_tests)
            set_tests_properties(swiv3d_sdl PROPERTIES TIMEOUT 30 ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
        endif()
    endif()
    if(SWIV3D_GPU_TESTS)
        pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
        add_executable(swiv3d_gpu_tests tests/gpu_tests.cpp)
        target_link_libraries(swiv3d_gpu_tests PRIVATE swiv3d_gles PkgConfig::EGL)
        add_test(NAME swiv3d_gpu COMMAND swiv3d_gpu_tests)
        set_tests_properties(swiv3d_gpu PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
    endif()
endif()
