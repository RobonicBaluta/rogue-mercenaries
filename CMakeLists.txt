cmake_minimum_required(VERSION 3.25)
project(RogueMercenaries VERSION 0.1.0 LANGUAGES CXX)

option(RM_BUILD_TESTS "Build the rm_tests Catch2 suite and register it with CTest" ON)
option(RM_BUILD_SIM "Build the rm_sim headless run simulator" ON)
option(RM_WARNINGS_AS_ERRORS "Treat compiler warnings in project code as errors" ON)

enable_testing()

# Static CRT everywhere: the RE5 adapter DLL must not depend on whichever
# Visual C++ runtime the player has installed, and every linked library has to
# use the same runtime flavour.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Full debug information in every configuration (/Zi; the code is the same): the DLL's PDB names every function, anonymous
# ones too, with its file and line, for scripts/crash_read.py (a tester's crash dump) and scripts/stack_frames.py.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "ProgramDatabase")

# Warning policy for project-owned targets (third-party code is compiled separately).
function(rm_project_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
        if(RM_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion)
        if(RM_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

if(WIN32)
    add_executable(proxy_smoke tools/proxy_smoke.cpp)
    target_compile_features(proxy_smoke PRIVATE cxx_std_17)
    target_compile_definitions(proxy_smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

# --- third party -----------------------------------------------------------------------------
add_library(rm_json INTERFACE)
target_include_directories(rm_json SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann/include)

# The QR Code generator (Nayuki, v1.8.0, MIT; third_party/README.md): the Steam link's QR code (rm/season.h). Vendored
# unmodified, its own warning level.
add_library(rm_qrcodegen STATIC third_party/qrcodegen/qrcodegen.cpp)
target_include_directories(rm_qrcodegen SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/qrcodegen)
target_compile_features(rm_qrcodegen PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(rm_qrcodegen PRIVATE /W0 /EHsc)
endif()

# TweetNaCl (20140427, public domain; third_party/README.md): Ed25519 for Rogue Launcher's signatures (rm/launcher_sign.h).
# Vendored unmodified, its own warning level. Only RogueLauncher.exe and the tests link it, not the game's DLL.
enable_language(C)
add_library(rm_tweetnacl STATIC third_party/tweetnacl/tweetnacl.c)
target_include_directories(rm_tweetnacl SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tweetnacl)
if(MSVC)
    target_compile_options(rm_tweetnacl PRIVATE /W0)
endif()

# --- portable core ---------------------------------------------------------------------------
# Game-independent rules library. Must build for Win32 (linked into the RE5 adapter DLL) and
# x64 (tests/simulator). No windows.h in public headers, no game addresses.
add_library(rm_core STATIC
    core/common/capabilities.cpp
    core/common/rarity.cpp
    core/common/status.cpp
    core/common/inflate.cpp
    core/common/effects.cpp
    core/common/gun_models.cpp
    core/common/gun_finish.cpp
    core/common/gun_print.cpp
    core/common/costume_looks.cpp
    core/common/chris_hook.cpp
    core/common/motion_edits.cpp
    core/common/music.cpp
    core/common/albums.cpp
    core/common/voices.cpp
    core/common/sound_mix.cpp
    core/common/key_binds.cpp
    core/common/screen_fx.cpp
    core/common/dxt.cpp
    core/launcher/launcher.cpp
    core/launcher/mod_downloads.cpp
    core/rng/rng.cpp
    core/content/content_loader.cpp
    core/content/rule_files.cpp
    core/characters/characters.cpp
    core/perks/perks.cpp
    core/perks/supply_gifts.cpp
    core/weapons/weapons.cpp
    core/weapons/upgrade_stats.cpp
    core/economy/ledger.cpp
    core/economy/shop.cpp
    core/encounters/routes.cpp
    core/encounters/rosters.cpp
    core/encounters/map_looks.cpp
    core/encounters/fan_maps.cpp
    core/encounters/new_enemies.cpp
    core/encounters/project_bingo.cpp
    core/encounters/nightmare.cpp
    core/runs/nightmares.cpp
    core/rewards/rewards.cpp
    core/runs/run_controller.cpp
    core/runs/online_progress.cpp
    core/runs/run_resume.cpp
    core/director/director.cpp
    core/director/map_edits.cpp
    core/runs/combat.cpp
    core/runs/snapshot.cpp
    core/runs/inventory_plan.cpp
    core/runs/unlock_all.cpp
    core/runs/daily.cpp
    core/runs/receipt.cpp
    core/runs/leaderboard.cpp
    core/runs/season.cpp
    core/runs/achievements.cpp
    core/runs/achievement_looks.cpp
    core/runs/run_achievements.cpp
    core/runs/crates.cpp
    core/runs/run_crates.cpp
    core/runs/style.cpp
    core/runs/random_pick.cpp
    core/runs/stops.cpp
    core/runs/missions.cpp
    core/runs/ascension.cpp
    core/persistence/profile.cpp
    core/telemetry/events.cpp
    core/telemetry/jsonl_sink.cpp
    core/diagnostics/zip.cpp
    core/diagnostics/export.cpp
)
target_include_directories(rm_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/include)
target_compile_features(rm_core PUBLIC cxx_std_20)

# The shipped rule files' fingerprints (rm/rule_files.h, the Cheaters workshop 2026-12-17): the first 16 hex digits of each one's
# SHA-256 with every CR out and economy.json's fan maps switch read as on (rm::CanonicalRuleText does the same in the game).
# Written at configure time; a change to one of these files configures again.
set(rm_rule_lines "")
foreach(rm_rule_file IN ITEMS perks.json weapons.json characters.json routes.json economy.json loadouts.json maps.json stops.json
                              missions.json skills.json)
    set(rm_rule_path "${CMAKE_CURRENT_SOURCE_DIR}/configs/${rm_rule_file}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${rm_rule_path}")
    file(READ "${rm_rule_path}" rm_rule_text)
    string(REPLACE "\r" "" rm_rule_text "${rm_rule_text}")
    if(rm_rule_file STREQUAL "economy.json")
        string(FIND "${rm_rule_text}" "\"fan_maps\": {" rm_rule_block)
        if(rm_rule_block GREATER -1)
            string(SUBSTRING "${rm_rule_text}" 0 ${rm_rule_block} rm_rule_head)
            string(SUBSTRING "${rm_rule_text}" ${rm_rule_block} -1 rm_rule_tail)
            string(FIND "${rm_rule_tail}" "\"enabled\": " rm_rule_at)
            if(rm_rule_at GREATER -1)
                math(EXPR rm_rule_value "${rm_rule_at} + 11")
                string(SUBSTRING "${rm_rule_tail}" ${rm_rule_value} 5 rm_rule_word)
                if(rm_rule_word STREQUAL "false")
                    string(SUBSTRING "${rm_rule_tail}" 0 ${rm_rule_value} rm_rule_before)
                    math(EXPR rm_rule_after "${rm_rule_value} + 5")
                    string(SUBSTRING "${rm_rule_tail}" ${rm_rule_after} -1 rm_rule_rest)
                    set(rm_rule_tail "${rm_rule_before}true${rm_rule_rest}")
                endif()
            endif()
            set(rm_rule_text "${rm_rule_head}${rm_rule_tail}")
        endif()
    endif()
    string(SHA256 rm_rule_hash "${rm_rule_text}")
    string(SUBSTRING "${rm_rule_hash}" 0 16 rm_rule_hash)
    string(APPEND rm_rule_lines "    {\"${rm_rule_file}\", \"${rm_rule_hash}\"},\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/rm_rule_hashes.inc" CONTENT "${rm_rule_lines}" @ONLY)
target_include_directories(rm_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(rm_core PRIVATE rm_json rm_qrcodegen)
rm_project_warnings(rm_core)

# Optional private review. Reads the owner's game files, never a package target.
add_executable(rm_finish_proof EXCLUDE_FROM_ALL scripts/gun_pictures/proof.cpp)
target_link_libraries(rm_finish_proof PRIVATE rm_core rm_json)

# Rogue Launcher's signature check (rm/launcher_sign.h), apart from rm_core: the game's DLL has no use for it.
add_library(rm_launcher_sign STATIC core/launcher/launcher_sign.cpp)
target_include_directories(rm_launcher_sign PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/include)
target_link_libraries(rm_launcher_sign PRIVATE rm_tweetnacl)
target_compile_features(rm_launcher_sign PUBLIC cxx_std_20)
rm_project_warnings(rm_launcher_sign)

# --- archive readers for the mods folder's downloads (adapters/re5/src/mod_extract.cpp) -------
# UnRAR 7.3.2 (its DLL project's sources, built as a library: RARDLL, UNRAR, SILENT) and the LZMA SDK 26.06's 7z decoder
# (its 7z example's files), both vendored unmodified (third_party/README.md); their own warning levels.
if(WIN32)
    enable_language(C)
    set(RM_UNRAR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/unrar)
    add_library(rm_unrar STATIC
        ${RM_UNRAR}/archive.cpp ${RM_UNRAR}/arcread.cpp ${RM_UNRAR}/blake2s.cpp ${RM_UNRAR}/cmddata.cpp ${RM_UNRAR}/consio.cpp
        ${RM_UNRAR}/crc.cpp ${RM_UNRAR}/crypt.cpp ${RM_UNRAR}/dll.cpp ${RM_UNRAR}/encname.cpp ${RM_UNRAR}/errhnd.cpp
        ${RM_UNRAR}/extinfo.cpp ${RM_UNRAR}/extract.cpp ${RM_UNRAR}/filcreat.cpp ${RM_UNRAR}/file.cpp ${RM_UNRAR}/filefn.cpp
        ${RM_UNRAR}/filestr.cpp ${RM_UNRAR}/find.cpp ${RM_UNRAR}/getbits.cpp ${RM_UNRAR}/global.cpp ${RM_UNRAR}/hash.cpp
        ${RM_UNRAR}/headers.cpp ${RM_UNRAR}/isnt.cpp ${RM_UNRAR}/largepage.cpp ${RM_UNRAR}/match.cpp ${RM_UNRAR}/motw.cpp
        ${RM_UNRAR}/options.cpp ${RM_UNRAR}/pathfn.cpp ${RM_UNRAR}/qopen.cpp ${RM_UNRAR}/rar.cpp ${RM_UNRAR}/rarvm.cpp
        ${RM_UNRAR}/rawread.cpp ${RM_UNRAR}/rdwrfn.cpp ${RM_UNRAR}/rijndael.cpp ${RM_UNRAR}/rs.cpp ${RM_UNRAR}/rs16.cpp
        ${RM_UNRAR}/scantree.cpp ${RM_UNRAR}/secpassword.cpp ${RM_UNRAR}/sha1.cpp ${RM_UNRAR}/sha256.cpp ${RM_UNRAR}/smallfn.cpp
        ${RM_UNRAR}/strfn.cpp ${RM_UNRAR}/strlist.cpp ${RM_UNRAR}/system.cpp ${RM_UNRAR}/threadpool.cpp ${RM_UNRAR}/timefn.cpp
        ${RM_UNRAR}/ui.cpp ${RM_UNRAR}/unicode.cpp ${RM_UNRAR}/unpack.cpp ${RM_UNRAR}/volume.cpp)
    target_compile_definitions(rm_unrar PRIVATE RARDLL UNRAR SILENT _CRT_SECURE_NO_WARNINGS)
    target_compile_options(rm_unrar PRIVATE /W0 /EHsc /MP)
    set_target_properties(rm_unrar PROPERTIES CXX_STANDARD 17)
    target_include_directories(rm_unrar SYSTEM INTERFACE ${RM_UNRAR})
    target_link_libraries(rm_unrar PUBLIC shlwapi shell32 powrprof psapi bcrypt wbemuuid ole32 oleaut32 advapi32)

    set(RM_LZMA ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lzma/C)
    add_library(rm_lzma STATIC
        ${RM_LZMA}/7zAlloc.c ${RM_LZMA}/7zArcIn.c ${RM_LZMA}/7zBuf.c ${RM_LZMA}/7zCrc.c ${RM_LZMA}/7zCrcOpt.c ${RM_LZMA}/7zDec.c
        ${RM_LZMA}/7zFile.c ${RM_LZMA}/7zStream.c ${RM_LZMA}/Bcj2.c ${RM_LZMA}/Bra.c ${RM_LZMA}/Bra86.c ${RM_LZMA}/BraIA64.c
        ${RM_LZMA}/CpuArch.c ${RM_LZMA}/Delta.c ${RM_LZMA}/Lzma2Dec.c ${RM_LZMA}/LzmaDec.c ${RM_LZMA}/Ppmd7.c ${RM_LZMA}/Ppmd7Dec.c)
    target_compile_definitions(rm_lzma PRIVATE Z7_PPMD_SUPPORT Z7_EXTRACT_ONLY)
    target_compile_options(rm_lzma PRIVATE /W0)
    target_include_directories(rm_lzma SYSTEM INTERFACE ${RM_LZMA})
    set_target_properties(rm_lzma PROPERTIES LINKER_LANGUAGE C)
endif()

# --- tests -----------------------------------------------------------------------------------
if(RM_BUILD_TESTS)
    add_library(rm_catch2 STATIC third_party/catch2/catch_amalgamated.cpp)
    target_include_directories(rm_catch2 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2)
    target_compile_features(rm_catch2 PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(rm_catch2 PRIVATE /W0 /utf-8)
    endif()

    add_executable(rm_tests
        tests/test_support.cpp
        tests/test_rng.cpp
        tests/test_content.cpp
        tests/test_perks.cpp
        tests/test_weapons.cpp
        tests/test_economy.cpp
        tests/test_rewards.cpp
        tests/test_run_flow.cpp
        tests/test_persistence.cpp
        tests/test_telemetry.cpp
        tests/test_characters.cpp
        tests/test_skins.cpp
        tests/test_items.cpp
        tests/test_director.cpp
        tests/test_map_edits.cpp
        tests/test_inventory_plan.cpp
        tests/test_launcher.cpp
        tests/test_mod_downloads.cpp
        tests/test_intermission_storage.cpp
        tests/test_gun_levels.cpp
        tests/test_upgrade_stats.cpp
        tests/test_unlock_all.cpp
        tests/test_held_weapons.cpp
        tests/test_supplies.cpp
        tests/test_run_map.cpp
        tests/test_inflate.cpp
        tests/test_unzip.cpp
        tests/test_effects.cpp
        tests/test_music.cpp
        tests/test_albums.cpp
        tests/test_voices.cpp
        tests/test_sound_keys.cpp
        tests/test_builds.cpp
        tests/test_skills.cpp
        tests/test_twin_fury.cpp
        tests/test_skills_online.cpp
        tests/test_skill_cues.cpp
        tests/test_supply_gifts.cpp
        tests/test_threat.cpp
        tests/test_rosters.cpp
        tests/test_new_enemies.cpp
        tests/test_nightmare.cpp
        tests/test_project_bingo.cpp
        tests/test_ground_reach.cpp
        tests/test_ladder.cpp
        tests/test_rarity.cpp
        tests/test_coop.cpp
        tests/test_own_wallets.cpp
        tests/test_four_players.cpp
        tests/test_online_storage.cpp
        tests/test_boss_holds.cpp
        tests/test_combo_hold.cpp
        tests/test_bag_reload.cpp
        tests/test_twin_boss.cpp
        tests/test_clear_pose.cpp
        tests/test_taunt_key.cpp
        tests/test_taunt_set.cpp
        tests/test_u8_grenade.cpp
        tests/test_online_character_pick.cpp
        tests/test_incoming_profile.cpp
        tests/test_lone_enemy.cpp
        tests/test_majini_loads.cpp
        tests/test_coop_targets.cpp
        tests/test_stage_pictures.cpp
        tests/test_hud_layout.cpp
        tests/test_own_hud.cpp
        tests/test_settings_tabs.cpp
        tests/test_gameplay_options.cpp
        tests/test_online_sell.cpp
        tests/test_online_team_box.cpp
        tests/test_online_champions.cpp
        tests/test_stage_map_guard.cpp
        tests/test_online_arena_over.cpp
        tests/test_online_bosses.cpp
        tests/test_online_start_at.cpp
        tests/test_online_nightmare.cpp
        tests/test_online_ascension.cpp
        tests/test_online_campaign.cpp
        tests/test_map_packs.cpp
        tests/test_map_looks.cpp
        tests/test_night_sky.cpp
        tests/test_nemesis.cpp
        tests/test_fan_maps.cpp
        tests/test_online_resume.cpp
        tests/test_samurai_edge.cpp
        tests/test_made_pictures.cpp
        tests/test_launcher_pictures.cpp
        tests/test_map_picture.cpp
        tests/test_dxt.cpp
        tests/test_charms.cpp
        tests/test_online_handshake_codec.cpp
        tests/test_online_arena_codec.cpp
        tests/test_online_chest_wire.cpp
        tests/test_online_wave.cpp
        tests/test_online_arena_tracker.cpp
        tests/test_online_combat_authority.cpp
        tests/test_online_inventory_codec.cpp
        tests/test_inventory_phase.cpp
        tests/test_online_selection_codec.cpp
        tests/test_online_seat_context.cpp
        tests/test_online_inventory_plan.cpp
        tests/test_online_inventory_journal.cpp
        tests/test_online_reward_codec.cpp
        tests/test_online_gun_traits.cpp
        tests/test_online_run_screens.cpp
        tests/test_online_boards.cpp
        tests/test_online_stage_ui.cpp
        tests/test_online_stage_ui_host.cpp
        tests/test_host_early_gate.cpp
        tests/test_online_lobby_input.cpp
        tests/test_intermission_navigation.cpp
        tests/test_screen_coordinates.cpp
        tests/test_online_run_session.cpp
        tests/test_online_chest_guns.cpp
        tests/test_online_stops.cpp
        tests/test_online_stop_fights.cpp
        tests/test_online_perk_ideas.cpp
        tests/test_online_new_enemies.cpp
        tests/test_online_bingo.cpp
        tests/test_online_kijuju.cpp
        tests/test_online_fan_maps.cpp
        tests/test_online_grid_mirror.cpp
        tests/test_daily_two.cpp
        tests/test_online_starting_layout.cpp
        tests/test_online_stage_coordinator.cpp
        tests/test_online_stage_startup.cpp
        tests/test_online_restock.cpp
        tests/test_online_start_repair.cpp
        tests/test_ui_rework.cpp
        tests/test_score.cpp
        tests/test_online_upgrades.cpp
        tests/test_online_specials.cpp
        tests/test_wesker_moves.cpp
        tests/test_file_redirect.cpp
        tests/test_mod_file_scan.cpp
        tests/test_mod_unpack.cpp
        tests/test_hud_names.cpp
        tests/test_hud_names_plan.cpp
        tests/test_bomblets.cpp
        tests/test_online_elites.cpp
        tests/test_daily.cpp
        tests/test_named_guns.cpp
        tests/test_beside_base.cpp
        tests/test_gun_models.cpp
        tests/test_gun_finish.cpp
        tests/test_finish_review.cpp
        tests/test_costume_looks.cpp
        tests/test_motion_edits.cpp
        tests/test_style.cpp
        tests/test_random_pick.cpp
        tests/test_build_weapons.cpp
        tests/test_hands_hold.cpp
        tests/test_back_gun.cpp
        tests/test_restock_reload.cpp
        tests/test_box_guns.cpp
        tests/test_shared_hooks.cpp
        tests/test_em_bingo.cpp
        tests/test_stage_clear.cpp
        tests/test_contract_card.cpp
        tests/test_round_bet.cpp
        tests/test_weskers_test.cpp
        tests/test_perk_ideas.cpp
        tests/test_signal_flare.cpp
        tests/test_executioners_promise.cpp
        tests/test_run_end.cpp
        tests/test_stops.cpp
        tests/test_missions.cpp
        tests/test_bonus_time.cpp
        tests/test_floor_pickups.cpp
        tests/test_hourglasses.cpp
        tests/test_hourglass_signs.cpp
        tests/test_gun_cells.cpp
        tests/test_pair_cards.cpp
        tests/test_online_bonus.cpp
        tests/test_meta_menus.cpp
        tests/test_shop_shelf.cpp
        tests/test_perk_picker.cpp
        tests/test_receipts.cpp
        tests/test_leaderboard.cpp
        tests/test_season.cpp
        tests/test_season_menus.cpp
        tests/test_achievements.cpp
        tests/test_achievements_menus.cpp
        tests/test_achievement_looks.cpp
        tests/test_crates.cpp
        tests/test_crate_menus.cpp
        tests/test_wardrobe.cpp
        tests/test_board_menus.cpp
        tests/test_kill_credit.cpp
        tests/test_style_call.cpp
        tests/test_plugin_mods.cpp
        tests/test_em_limits.cpp
        tests/test_qol_limits.cpp
        tests/test_unranked.cpp
        tests/test_boss_armor.cpp
        tests/test_aheri_push.cpp
        tests/test_boss_entrance.cpp
        tests/test_jill_pair.cpp
        tests/test_coop_pads.cpp
        tests/test_xinput_route.cpp
        tests/test_preload_players.cpp
        tests/test_build_stacks.cpp
        tests/test_real_blasts.cpp
        tests/test_shock_stuns.cpp
        tests/test_device_lost.cpp
        tests/test_model_guard.cpp
        tests/test_element_looks.cpp
        tests/test_top_right_text.cpp
        tests/test_arena_tags.cpp
        tests/test_smaller_improvements.cpp
        tests/test_ascension.cpp
        tests/test_music_handover.cpp
        tests/test_resume_between_arenas.cpp
        tests/test_split_pick.cpp
        tests/test_safety_nets.cpp
        tests/test_softlock_fixes.cpp
        tests/test_send_logs.cpp
        tests/test_cheaters.cpp
        tests/test_test_checks.cpp
        tests/test_online_run_card.cpp
        tests/test_online_rejoin.cpp
        tests/test_online_lobby_run.cpp
        tests/test_online_drops.cpp
        tests/test_supply_crates.cpp
        tests/test_test_guide.cpp
        tests/test_run_questions.cpp
        tests/test_qol_ideas.cpp
        tests/test_daily_menu.cpp
        tests/test_skill_keys.cpp
        tests/test_lobby_post.cpp
        tests/test_lobby_seats.cpp
        tests/test_online_costume_watch.cpp
        tests/test_online_traits.cpp
        tests/test_online_stand_in.cpp
        tests/test_online_wire_limit.cpp
        tests/test_online_lobby_role.cpp
        tests/test_online_save_mark.cpp
        tests/test_online_fight_keep.cpp
        tests/test_online_room_units.cpp
        tests/test_online_join_reason.cpp
        tests/test_online_ask.cpp
        tests/test_online_invite.cpp
        tests/test_lobby_nav.cpp
        tests/test_lobby_countdown.cpp
        tests/test_online_stuck.cpp
        tests/test_online_supply.cpp
        tests/test_online_nemesis.cpp
        tests/test_online_gun_wire.cpp
        tests/test_flame_streams.cpp
        tests/test_drone_view.cpp
        tests/test_drone_flight.cpp
        tests/test_online_named.cpp
        tests/test_online_steam_word.cpp
        tests/test_match_check.cpp
        tests/test_curse_card.cpp
        tests/test_curse_toll.cpp
        tests/test_move_path.cpp
    )
    target_link_libraries(rm_tests PRIVATE rm_core rm_json rm_catch2 rm_launcher_sign)
    if(WIN32)
        target_sources(rm_tests PRIVATE adapters/re5/src/online_identity.cpp tests/test_online_catalog_hash.cpp
                                        adapters/re5/src/mod_extract.cpp tests/test_mod_extract.cpp
                                        adapters/re5/src/fault_guard.cpp tests/test_fault_guard.cpp
                                        adapters/re5/src/memory.cpp tests/test_stack_guard.cpp tests/test_bad_pages.cpp)
        # As in the adapter's own build (sscanf).
        set_source_files_properties(adapters/re5/src/memory.cpp PROPERTIES COMPILE_DEFINITIONS _CRT_SECURE_NO_WARNINGS)
        target_link_libraries(rm_tests PRIVATE bcrypt rm_unrar rm_lzma)
        target_compile_definitions(rm_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    target_compile_definitions(rm_tests PRIVATE RM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    rm_project_warnings(rm_tests)

    set(RM_TEST_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/test_output)
    foreach(tag rng content perks weapons economy shop rewards routes run persistence telemetry characters items director builds threat rosters ladder rarity fx music modfiles safety-nets softlocks send-logs test-checks test-guide online_bosses online-run-card online-stops skills)
        add_test(NAME rm_tests.${tag} COMMAND rm_tests "[${tag}]" --reporter compact)
    endforeach()
    # Safety net: any test without one of the tags above still runs.
    add_test(NAME rm_tests.untagged
        COMMAND rm_tests "~[rng]~[content]~[perks]~[weapons]~[economy]~[shop]~[rewards]~[routes]~[run]~[persistence]~[telemetry]~[zip]~[fx]~[music]~[safety-nets]~[softlocks]~[send-logs]~[test-checks]~[test-guide]~[online_bosses]~[online-run-card]~[online-stops]~[skills]"
                --allow-running-no-tests --reporter compact)
    # The ZIP tests also leave archives behind for an independent reader (Python zipfile).
    add_test(NAME rm_tests.zip COMMAND rm_tests "[zip]" --reporter compact)
    set_tests_properties(rm_tests.zip PROPERTIES
        ENVIRONMENT "RM_TEST_OUTPUT_DIR=${RM_TEST_OUTPUT_DIR}"
        FIXTURES_SETUP rm_zip_files)
    set_tests_properties(rm_tests.fx PROPERTIES
        ENVIRONMENT "RM_TEST_OUTPUT_DIR=${RM_TEST_OUTPUT_DIR}"
        FIXTURES_SETUP rm_arc_files)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME rm_zip_python_reader
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_zip.py
                    ${RM_TEST_OUTPUT_DIR}/stored.zip ${RM_TEST_OUTPUT_DIR}/diagnostics.zip)
        set_tests_properties(rm_zip_python_reader PROPERTIES FIXTURES_REQUIRED rm_zip_files)
        # The effects archive the same way (tests/test_effects.cpp leaves it).
        add_test(NAME rm_arc_python_reader
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_arc.py ${RM_TEST_OUTPUT_DIR}/effects.arc)
        set_tests_properties(rm_arc_python_reader PROPERTIES FIXTURES_REQUIRED rm_arc_files)
        # The move poser's reader (scripts/workshop_pictures/lmt_read.py) on archives the check builds itself; with the
        # game on this PC, Wesker's whole list too.
        add_test(NAME rm_lmt_python_reader
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_lmt_read.py)
        # The cue sounds' bank reader and ADPCM decoder (scripts/cues/re5_sound.py) on a bank the check builds itself and
        # make_cues.py's cuts; with the game on this PC, the picked waves against vgmstream's decode and the six files.
        add_test(NAME rm_cues_python_reader
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_cues.py)
        # The shipped economy against the user's targets (guns built all the way a run pays for).
        add_test(NAME rm_economy_math COMMAND ${Python3_EXECUTABLE} -I scripts/economy_math.py --check
                 WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    else()
        message(STATUS "Python3 not found: rm_zip_python_reader test skipped")
    endif()
endif()

# --- simulator -------------------------------------------------------------------------------
if(RM_BUILD_SIM)
    add_executable(rm_sim simulation/rm_sim.cpp)
    target_link_libraries(rm_sim PRIVATE rm_core rm_json)
    rm_project_warnings(rm_sim)
    # Its invariants (exit 0) over a few runs, solo and in local co-op, on the shipped configs.
    if(RM_BUILD_TESTS)
        # 500 runs: the rarest content (two unique affixes, a pool perk bought late) comes up by about 400; at 300 the
        # coverage check flipped whenever new content reshuffled the runs (skins round 1, 2026-11-30).
        add_test(NAME rm_sim_solo COMMAND rm_sim --runs 500 --seed 3 --config ${CMAKE_SOURCE_DIR}/configs
                 --out ${CMAKE_BINARY_DIR}/sim-test-solo --length long)
        add_test(NAME rm_sim_coop COMMAND rm_sim --runs 500 --seed 3 --config ${CMAKE_SOURCE_DIR}/configs
                 --out ${CMAKE_BINARY_DIR}/sim-test-coop --length long --players 2)
    endif()
    # The mod's effects archive from a game's archives, as the adapter builds it (to check by hand).
    add_executable(rm_fxgen tools/fxgen.cpp)
    target_link_libraries(rm_fxgen PRIVATE rm_core)
    rm_project_warnings(rm_fxgen)
    # Your animation edits outside the game (rm/motion_edits.h): make, apply and show an .rmedit by hand.
    add_executable(rm_motionedit tools/rm_motionedit.cpp)
    target_link_libraries(rm_motionedit PRIVATE rm_core)
    rm_project_warnings(rm_motionedit)
endif()

# --- testers' archived logs for tools/bugdesk: RAR and 7z through the mod's own readers --------
if(WIN32)
    add_executable(rm_unpack tools/rm_unpack.cpp adapters/re5/src/mod_extract.cpp)
    target_link_libraries(rm_unpack PRIVATE bcrypt rm_unrar rm_lzma)
    target_compile_definitions(rm_unpack PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_features(rm_unpack PRIVATE cxx_std_20)
    rm_project_warnings(rm_unpack)
endif()

# --- Rogue Launcher (tools/launcher; roadmap a-mod-launcher): installs and updates the mod -------
# x64 only: one exe for everyone, the static CRT (no redistributable), and the tests' tree builds it.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    add_executable(RogueLauncher WIN32
        tools/launcher/app/ui.cpp tools/launcher/app/engine.cpp tools/launcher/app/mods.cpp tools/launcher/app/net.cpp
        tools/launcher/app/cli.cpp tools/launcher/app/launcher.rc
        adapters/re5/src/mod_extract.cpp)  # the game's own RAR and 7z readers: a caught download unpacks as the game would
    target_include_directories(RogueLauncher PRIVATE tools/launcher/app adapters/re5/src)
    target_link_libraries(RogueLauncher PRIVATE rm_core rm_json rm_launcher_sign rm_unrar rm_lzma winhttp bcrypt crypt32 gdiplus shlwapi comctl32
                                                ole32 shell32)
    target_compile_definitions(RogueLauncher PRIVATE NOMINMAX UNICODE _UNICODE)
    target_compile_features(RogueLauncher PRIVATE cxx_std_20)
    target_link_options(RogueLauncher PRIVATE /MANIFEST:NO)  # launcher.rc carries its own (DPI, common controls)
    rm_project_warnings(RogueLauncher)
endif()

# --- RE5 adapter (x86 only; maintained separately) -------------------------------------------
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND EXISTS ${CMAKE_SOURCE_DIR}/adapters/re5/CMakeLists.txt)
    add_subdirectory(adapters/re5)
endif()
