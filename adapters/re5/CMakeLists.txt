# RE5 adapter: builds dinput8.dll (Win32 only). Included from the top-level
# CMakeLists.txt when configuring a 32-bit build; can also be configured on
# its own (diagnostic build without the core).

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.25)
    project(RogueMercenariesRe5Adapter LANGUAGES C CXX)
endif()
enable_language(C)

set(RM_THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party)

add_library(rm_minhook STATIC
    ${RM_THIRD_PARTY}/minhook/src/buffer.c
    ${RM_THIRD_PARTY}/minhook/src/hook.c
    ${RM_THIRD_PARTY}/minhook/src/trampoline.c
    ${RM_THIRD_PARTY}/minhook/src/hde/hde32.c)
target_include_directories(rm_minhook PUBLIC ${RM_THIRD_PARTY}/minhook/include)
set_target_properties(rm_minhook PROPERTIES LINKER_LANGUAGE C)
target_compile_options(rm_minhook PRIVATE /W0)

add_library(rm_imgui STATIC
    ${RM_THIRD_PARTY}/imgui/imgui.cpp
    ${RM_THIRD_PARTY}/imgui/imgui_draw.cpp
    ${RM_THIRD_PARTY}/imgui/imgui_tables.cpp
    ${RM_THIRD_PARTY}/imgui/imgui_widgets.cpp
    ${RM_THIRD_PARTY}/imgui/backends/imgui_impl_dx9.cpp
    ${RM_THIRD_PARTY}/imgui/backends/imgui_impl_win32.cpp)
target_include_directories(rm_imgui PUBLIC ${RM_THIRD_PARTY}/imgui ${RM_THIRD_PARTY}/imgui/backends)
target_compile_features(rm_imgui PUBLIC cxx_std_17)
target_compile_options(rm_imgui PRIVATE /W0)

# stb_vorbis (public domain): decodes the Rogue soundtracks' Ogg files for the jukebox and the SHOP's taste (music_player.cpp).
add_library(rm_stb_vorbis STATIC ${RM_THIRD_PARTY}/stb/stb_vorbis.c)
target_include_directories(rm_stb_vorbis SYSTEM INTERFACE ${RM_THIRD_PARTY}/stb)
target_compile_definitions(rm_stb_vorbis PRIVATE STB_VORBIS_NO_PUSHDATA_API _CRT_SECURE_NO_WARNINGS)
target_compile_options(rm_stb_vorbis PRIVATE /W0)

set(RM_RE5_SOURCES
    src/dllmain.cpp
    src/proxy.cpp
    src/plugin_host.cpp
    src/em_limits.cpp
    src/qol_limits.cpp
    src/bingo_plugin.cpp
    src/em_bingo_chain.cpp
    src/log.cpp
    src/crash.cpp
    src/memory.cpp
    src/fault_guard.cpp
    src/engine.cpp
    src/hook_create.cpp
    src/hooks_combat.cpp
    src/hooks_merc.cpp
    src/cockpit_hud.cpp
    src/hooks_input.cpp
    src/hooks_d3d9.cpp
    src/device_lost.cpp
    src/model_guard.cpp
    src/gpu_memory.cpp
    src/shot_guard.cpp
    src/overlay.cpp
    src/icons.cpp
    src/hud_names.cpp
    src/textures.cpp
    src/portraits.cpp
    src/settings.cpp
    src/dev_audio.cpp
    src/dev_capture.cpp
    src/map_capture.cpp
    src/probe.cpp
    src/menu_probe.cpp
    src/native_menu.cpp
    src/menu_mouse.cpp
    src/map_editor.cpp
    src/autopilot.cpp
    src/match_ui.cpp
    src/itembox_guard.cpp
    src/director.cpp
    src/resources.cpp
    src/resource_heap.cpp
    src/world.cpp
    src/host.cpp
    src/file_redirect.cpp
    src/area_cameras.cpp
    src/gameplay.cpp
    src/scene_look.cpp
    src/late_hooks.cpp
    src/stage_fixes.cpp
    src/online_sessions.cpp
    src/net_probe.cpp
    src/steam_word.cpp
    dinput8.def)

if(TARGET rm_core AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/mod.cpp)
    list(APPEND RM_RE5_SOURCES src/mod.cpp src/bingo_units.cpp src/effects_pack.cpp src/beside_pack.cpp src/finish_pack.cpp src/pose_pack.cpp src/look_pack.cpp src/motion_edits.cpp src/music.cpp src/music_player.cpp src/style_voice.cpp src/gun_looks.cpp src/night_sky.cpp src/intermission_panel.cpp src/ui_glyphs.cpp
                               src/leaderboard_net.cpp src/mod_extract.cpp src/send_logs_net.cpp src/update_check.cpp src/name_look_draw.cpp src/look_pictures.cpp src/voice_out.cpp src/drone_audio.cpp
                               src/online_identity.cpp)  # rm::CanonicalRuleText
    set(RM_RE5_WITH_CORE ON)
else()
    list(APPEND RM_RE5_SOURCES src/mod_diag.cpp)
    set(RM_RE5_WITH_CORE OFF)
endif()
message(STATUS "RE5 adapter: roguelite core linked = ${RM_RE5_WITH_CORE}")

add_library(rm_re5 SHARED ${RM_RE5_SOURCES})
set_target_properties(rm_re5 PROPERTIES OUTPUT_NAME dinput8)
target_compile_features(rm_re5 PRIVATE cxx_std_20)
target_compile_definitions(rm_re5 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
# /bigobj: with full debug information (/Zi, the root CMakeLists) mod.cpp has more sections than a plain object file holds.
target_compile_options(rm_re5 PRIVATE /W4 /permissive- /utf-8 /EHsc /bigobj)
target_include_directories(rm_re5 PRIVATE src ${RM_THIRD_PARTY}/nlohmann/include)
target_link_libraries(rm_re5 PRIVATE rm_minhook rm_imgui bcrypt d3d9 dxguid ole32 shell32 user32 windowscodecs winmm)
if(RM_RE5_WITH_CORE)
    target_link_libraries(rm_re5 PRIVATE rm_core rm_unrar rm_lzma rm_stb_vorbis)
endif()
# Keep the PDB for crash triage; it never ships inside the game folder.
target_link_options(rm_re5 PRIVATE /DEBUG /OPT:REF /OPT:ICF)

# Developer test only (never packaged): a dinput8.dll plugin loader like the ones RE5 players use
# (plugins\*.dll, *.asi), to try the mod as another loader's plugin. Its own output folder, since
# it is also named dinput8.dll.
add_library(rm_test_plugin_loader SHARED
    ${CMAKE_SOURCE_DIR}/tools/plugin_loader/plugin_loader.cpp
    ${CMAKE_SOURCE_DIR}/tools/plugin_loader/plugin_loader.def)
set_target_properties(rm_test_plugin_loader PROPERTIES
    OUTPUT_NAME dinput8
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools/plugin_loader)
target_compile_definitions(rm_test_plugin_loader PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

# Developer test only (never packaged): the plugin host on a stand-in game folder, with two dummy
# plugins (one with DirectInput8Create, one without). Run rm_plugin_host_test.exe: exit code 0 = pass.
set(RM_PLUGIN_HOST_TEST_DIR ${CMAKE_BINARY_DIR}/tools/plugin_host_test)
add_library(rm_test_dummy_plugin SHARED
    ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/dummy_plugin.cpp
    ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/dummy_plugin.def)
set_target_properties(rm_test_dummy_plugin PROPERTIES OUTPUT_NAME dummy_plugin RUNTIME_OUTPUT_DIRECTORY ${RM_PLUGIN_HOST_TEST_DIR})
add_library(rm_test_plain_plugin SHARED ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/dummy_plugin.cpp)
set_target_properties(rm_test_plain_plugin PROPERTIES OUTPUT_NAME plain_plugin RUNTIME_OUTPUT_DIRECTORY ${RM_PLUGIN_HOST_TEST_DIR})
target_compile_definitions(rm_test_plain_plugin PRIVATE DUMMY_PLAIN)
# A plain one with the scene's plugin loader's version info (Enhanced Movement's dinput8.dll).
add_library(rm_test_loader_plugin SHARED ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/dummy_plugin.cpp
    ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/loader_plugin.rc)
set_target_properties(rm_test_loader_plugin PROPERTIES OUTPUT_NAME loader_plugin RUNTIME_OUTPUT_DIRECTORY ${RM_PLUGIN_HOST_TEST_DIR})
target_compile_definitions(rm_test_loader_plugin PRIVATE DUMMY_PLAIN)
# Project Bingo's re4_enemies.dll as far as bingo_plugin.cpp sees it (its paths, its message box, its two helpers).
add_library(rm_test_bingo_plugin SHARED ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/bingo_plugin_standin.cpp)
set_target_properties(rm_test_bingo_plugin PROPERTIES OUTPUT_NAME bingo_plugin RUNTIME_OUTPUT_DIRECTORY ${RM_PLUGIN_HOST_TEST_DIR})
target_link_libraries(rm_test_bingo_plugin PRIVATE user32)
add_executable(rm_plugin_host_test ${CMAKE_SOURCE_DIR}/tools/plugin_host_test/plugin_host_test.cpp src/plugin_host.cpp src/bingo_plugin.cpp)
set_target_properties(rm_plugin_host_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${RM_PLUGIN_HOST_TEST_DIR})
target_include_directories(rm_plugin_host_test PRIVATE src)
target_compile_features(rm_plugin_host_test PRIVATE cxx_std_20)
foreach(t rm_test_dummy_plugin rm_test_plain_plugin rm_test_loader_plugin rm_test_bingo_plugin rm_plugin_host_test)
    target_compile_definitions(${t} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endforeach()
target_link_libraries(rm_plugin_host_test PRIVATE uuid user32)
add_dependencies(rm_plugin_host_test rm_test_dummy_plugin rm_test_plain_plugin rm_test_loader_plugin rm_test_bingo_plugin)
