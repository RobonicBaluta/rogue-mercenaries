#include "engine.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "shared_hooks.h"
#include "gameplay.h"

namespace rmre5::engine {
namespace {

Verified g_caps;
constexpr std::size_t kVtableGrenadeFlight = 0x188;  // the hand grenade's flight update (re5::addr::kFnWp06Flight)
// How long VerifySignatures waits for the game's start-up code to write the type records it checks by name (milliseconds after
// the code is unpacked; usually none at all).
constexpr DWORD kTypeRecordWaitMs = 15000;

// The game's bytes; or, for a function another mod may hook first (re5::Signature::shared), its jump at the start and the
// rest the game's (shared_hooks.h: RE5 Photo Mode).
bool SigMatches(const re5::Signature& sig, std::string* actual = nullptr, bool* past = nullptr) {
    if (past) *past = false;
    if (BytesMatch(sig.va, sig.bytes, actual)) return true;
    unsigned char first = 0;
    if (sig.shared == 0 || !SafeCopy(&first, sig.va, 1) || first != 0xE9) return false;
    if (!BytesMatch(sig.va, sharedhooks::WildcardPrefix(sig.bytes, sig.shared).c_str())) return false;
    if (past) *past = true;
    return true;
}

bool SignatureOk(const char* name) {
    for (const auto& sig : re5::kSignatures) {
        if (std::strcmp(sig.name, name) == 0) {
            return SigMatches(sig);
        }
    }
    return false;
}

std::uintptr_t GameWorkObject() {
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    if (!root) {
        return 0;
    }
    return ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0);
}

}  // namespace

const Verified& Caps() { return g_caps; }

bool WalkKeys(int player, float& right, float& forward) {
    if (!g_caps.gameplayWalk || player < 0 || player > 3) return false;
    const auto held = reinterpret_cast<bool(__stdcall*)(int, int)>(re5::addr::kFnMovementKey);
    __try {
        right += static_cast<int>(held(3, player)) - static_cast<int>(held(2, player));
        forward += static_cast<int>(held(0, player)) - static_cast<int>(held(1, player));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_caps.gameplayWalk = false;
        RM_LOGW("gameplay: movement key query failed, walking disabled");
        return false;
    }
}

bool WalkNetwork(std::uintptr_t player, bool send) {
    if (!g_caps.gameplayWalk || !player) return false;
    const auto part = ReadOr<std::uintptr_t>(player + re5::off::kPlayerNetPart, 0);
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    if (!part || !manager || ReadOr<std::uintptr_t>(part + 4, 0) != player) return false;
    using Check = bool(__thiscall*)(std::uintptr_t);
    using Sync = void(__thiscall*)(std::uintptr_t, std::uintptr_t, int, int);
    __try {
        if (!reinterpret_cast<Check>(re5::addr::kFnCanSyncPlayer)(part)) return false;
        if (send) reinterpret_cast<Sync>(re5::addr::kFnSyncPlayer)(manager, player, 4, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_caps.gameplayWalk = false;
        RM_LOGW("gameplay: position sync failed, walking disabled");
        return false;
    }
}

bool VerifySignatures(unsigned timeoutMs) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(re5::kImageBase);
    IMAGE_NT_HEADERS32 nt{};
    if (!SafeRead(re5::kImageBase + dos->e_lfanew, nt)) {
        RM_LOGE("cannot read PE header of host module");
        return false;
    }
    RM_LOGI("host PE TimeDateStamp=0x%08X SizeOfImage=0x%08X", nt.FileHeader.TimeDateStamp,
            nt.OptionalHeader.SizeOfImage);
    {
        // How much memory the game may use (a tester's "ERR08 : Memory overrun", 2026-12-02: a Direct3D allocation that failed
        // in 2 GB; the README suggests the community's 4GB Patch, which sets the exe's large-address-aware flag).
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        const auto top = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
        RM_LOGI("memory: the game may use %u MB (re5dx9.exe large address aware: %s)", static_cast<unsigned>((top >> 20) + 1),
                (nt.FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) != 0 ? "yes" : "no");
    }
    g_caps.buildIdentity = nt.FileHeader.TimeDateStamp == re5::kExpectedTimeDateStamp &&
                           nt.OptionalHeader.SizeOfImage == re5::kExpectedSizeOfImage;
    if (!g_caps.buildIdentity) {
        RM_LOGE("unsupported re5dx9.exe build; all engine capabilities disabled");
        return false;
    }

    // The packer decompresses the code section in chunks after imports (and
    // this DLL) load. Unpacked-but-not-yet-written pages read as zero, so
    // wait until no signature site is all zero before comparing anything.
    // A site whose own first bytes are zero (data: the boss Jill's attack chance table starts with
    // two 0.0 floats) reads the same packed or not and is left out of the wait; it is still compared
    // below. With it in, the wait ran out its whole timeout (2026-11-22: 120 s before the mod started).
    auto allSitesWritten = [] {
        for (const auto& sig : re5::kSignatures) {
            if (std::strncmp(sig.bytes, "00 00 00 00", 11) == 0) continue;
            unsigned char head[4]{};
            if (!SafeCopy(head, sig.va, sizeof(head)) || (head[0] | head[1] | head[2] | head[3]) == 0) {
                return false;
            }
        }
        return true;
    };
    const DWORD start = GetTickCount();
    while (!allSitesWritten()) {
        if (GetTickCount() - start > timeoutMs) {
            RM_LOGE("code was not unpacked within %u ms", timeoutMs);
            break;
        }
        Sleep(50);
    }
    Sleep(100);  // let the chunk containing the last site finish
    RM_LOGI("code unpacked after %lu ms", GetTickCount() - start);

    bool all = true;
    for (const auto& sig : re5::kSignatures) {
        std::string actual;
        bool past = false;
        const bool ok = SigMatches(sig, &actual, &past);
        all &= ok;
        if (ok && past) {
            RM_LOGI("signature %-26s 0x%08X OK past another mod's hook at its start", sig.name, static_cast<unsigned>(sig.va));
        } else if (ok) {
            RM_LOGI("signature %-26s 0x%08X OK", sig.name, static_cast<unsigned>(sig.va));
        } else {
            RM_LOGE("signature %-26s 0x%08X MISMATCH actual=%s", sig.name, static_cast<unsigned>(sig.va),
                    actual.c_str());
        }
    }
    g_caps.players = SignatureOk("splayer_get_player") && SignatureOk("splayer_get_dti") &&
                     SignatureOk("uplayer_get_dti") && SignatureOk("player_sub_hp");
    g_caps.enemies = SignatureOk("uenemy_get_dti") && SignatureOk("character_sub_hp");
    g_caps.enemyOnHit = SignatureOk("enemy_on_hit") && SignatureOk("enemy_apply_damage_subhp");
    g_caps.characterSubHp = SignatureOk("character_sub_hp") && SignatureOk("ucharacter_get_dti");
    g_caps.playerSubHp = SignatureOk("player_sub_hp");
    g_caps.playerAddHp = SignatureOk("player_add_hp");
    g_caps.playerHitReaction = SignatureOk("player_hit_reaction");
    g_caps.pickupItem = SignatureOk("pickup_item") && SignatureOk("item_from_handle");
    g_caps.itemDrops = SignatureOk("item_from_desc") && SignatureOk("item_discard_call");
    g_caps.itemSets = g_caps.itemDrops && SignatureOk("item_set_spawn_call") && SignatureOk("item_of_unit_call");
    g_caps.itemMake = SignatureOk("item_from_desc") && SignatureOk("item_make_at");
    g_caps.itemNet = SignatureOk("item_net_free");
    g_caps.teamDrops = g_caps.itemDrops && SignatureOk("enemy_drop_call") && SignatureOk("drop_roll_call") && SignatureOk("slime_drop_call");
    g_caps.itemTakeOff = g_caps.pickupItem && SignatureOk("item_take_off");
    g_caps.collision = SignatureOk("segment_hit");
    g_caps.dodge = SignatureOk("player_dodge_prep");
    g_caps.turn = SignatureOk("char_turn_to");
    g_caps.actions = g_caps.characterSubHp && SignatureOk("change_action") && SignatureOk("player_change_action") &&
                     SignatureOk("enemy_change_action") && SignatureOk("player_action_table") &&
                     SignatureOk("em10_action_table");
    g_caps.hitAttacker = SignatureOk("hit_get_attacker");
    g_caps.gameWork = SignatureOk("merc_add_time") && SignatureOk("merc_timer_store");
    g_caps.mercCountdown = g_caps.gameWork && SignatureOk("merc_update_countdown");
    g_caps.mercIntro = SignatureOk("merc_start_state");
    g_caps.playMenu = SignatureOk("playmenu_move") && SignatureOk("playmenu_extra_content") && SignatureOk("smessage_load") && SignatureOk("playmenu_decide_mask") &&
                      SignatureOk("playmenu_cursor_count") && SignatureOk("playmenu_label_table") &&
                      SignatureOk("menu_input") && SignatureOk("smessage_get_dti") &&
                      SignatureOk("playmenu_draw") && SignatureOk("playmenu_row_y") &&
                      SignatureOk("playmenu_label_call") && SignatureOk("menu_draw_label") &&
                      SignatureOk("menu_draw_help") && SignatureOk("playmenu_help_call") &&
                      SignatureOk("menu_navigate") && SignatureOk("menu_row_color") &&
                      SignatureOk("menu_sound_decide") && SignatureOk("menu_sound_cancel") &&
                      SignatureOk("menu_sound_deny") && SignatureOk("menu_ball_index") &&
                      SignatureOk("playmenu_cancel_mask");
    g_caps.menuMoveSound = g_caps.playMenu && SignatureOk("menu_sound_move");
    g_caps.musicVolume = SignatureOk("sound_manager_ctor") && SignatureOk("sound_bgm_volume") && SignatureOk("ssound_set_bgm_master");
    g_caps.soundKinds = SignatureOk("sound_manager_ctor") && SignatureOk("sound_se_volume") && SignatureOk("sound_env_volume") &&
                        SignatureOk("sound_voice_volume") && SignatureOk("sound_system_volume") && SignatureOk("ssound_set_se_master") &&
                        SignatureOk("ssound_set_env_master") && SignatureOk("ssound_set_voice_master") &&
                        SignatureOk("ssound_set_system_master");
    g_caps.gameKeys = SignatureOk("save_key_slot_get") && SignatureOk("key_index_codes") && SignatureOk("keyboard_vk_pairs");
    g_caps.setupScreens = g_caps.gameWork && SignatureOk("menu_input") && SignatureOk("startup20_move") &&
                          SignatureOk("startup21_move") && SignatureOk("startup22_move") &&
                          SignatureOk("startup21_stage_write") && SignatureOk("startup22_character_write");
    g_caps.onlineSetupScreen = g_caps.gameWork && SignatureOk("startup25_move") && SignatureOk("online_host_slots_move") &&
                               SignatureOk("online_ready_move") && SignatureOk("online_search_type_move");
    g_caps.onlineBrowserScreen = g_caps.gameWork && SignatureOk("startup26_move");
    g_caps.fader = SignatureOk("startup22_fade_out");
    g_caps.inventory = g_caps.players && SignatureOk("inventory_add_to_stacks") && SignatureOk("inventory_add_ammo") &&
                       SignatureOk("inventory_create") && SignatureOk("player_pickup_inventory") &&
                       SignatureOk("game_notify_item");
    g_caps.flowScript = g_caps.gameWork && SignatureOk("flow_step") && SignatureOk("flow_step20") &&
                        SignatureOk("flow_merc_setup") && SignatureOk("startup21_stage_write") &&
                        SignatureOk("startup22_character_write");
    g_caps.resultsScreen = g_caps.flowScript && SignatureOk("merce_results_move");
    g_caps.splitScreen = g_caps.flowScript && SignatureOk("flow_split_setup");
    g_caps.gameOverCheck = SignatureOk("app_request") && SignatureOk("game_over_check");
    g_caps.mercEndEvent = g_caps.gameOverCheck && SignatureOk("merc_end_event");
    g_caps.appRequestWord = g_caps.gameOverCheck && SignatureOk("app_request_word");
    g_caps.playerDeathChecks = g_caps.gameOverCheck && SignatureOk("player_dead_or_frozen") && SignatureOk("player_in_death");
    g_caps.cockpitRings = g_caps.playerDeathChecks && SignatureOk("cockpit_rings_check");
    g_caps.menuRowGlow = SignatureOk("menu_row_glow") && SignatureOk("layout_name") && SignatureOk("layout_element");
    g_caps.hudNameTables = SignatureOk("inventory_name_read") && SignatureOk("cockpit_name_read");
    g_caps.hudTabNames = g_caps.hudNameTables && SignatureOk("inventory_tab_owner");
    g_caps.hudRingSprites = SignatureOk("cockpit_name_sprite");
    g_caps.besidePictures = SignatureOk("cockpit_item_sprite") && SignatureOk("cockpit_ring_picture") && SignatureOk("cockpit_ring_item") &&
                            SignatureOk("cockpit_ring_copy") && SignatureOk("wpslot_cells") && SignatureOk("wpslot_cell_copy");
    g_caps.seatMenuInput = SignatureOk("menu_input") && SignatureOk("pad_trigger_bits") && SignatureOk("pad_repeat_bits") &&
                           SignatureOk("keyboard_trigger") && SignatureOk("keyboard_repeat") && SignatureOk("menu_list_step") &&
                           SignatureOk("menu_navigate_keyboard") && SignatureOk("menu_direction_masks");
    g_caps.playerMayAct = g_caps.playerDeathChecks && SignatureOk("player_may_act");
    g_caps.jillPrompts = SignatureOk("jill_grab_prompt") && SignatureOk("jill_call_prompt") && SignatureOk("clone_grab_prompt");
    g_caps.pickupPartner = g_caps.playerDeathChecks && SignatureOk("player_partner") && SignatureOk("pickup_partner_call");
    g_caps.weskerTaunt = SignatureOk("wesker_dash_choice");
    g_caps.playerGameOver = g_caps.playerDeathChecks && SignatureOk("player_game_over");
    g_caps.wpSlotUiVisible = g_caps.playerDeathChecks && SignatureOk("wpslot_ui_visible");
    g_caps.gameoverScreen = g_caps.resultsScreen && SignatureOk("gameover_move") && SignatureOk("gameover_move_slot") &&
                            SignatureOk("gameover_decide") && SignatureOk("gameover_decide_block");
    g_caps.gameoverDraw = g_caps.gameoverScreen && SignatureOk("gameover_draw") && SignatureOk("gameover_draw_slot");
    g_caps.pauseScreen = g_caps.playMenu && SignatureOk("pause_move");
    g_caps.pauseRunRow = g_caps.pauseScreen && SignatureOk("pause_mouse_map") && SignatureOk("pause_row_decide") &&
                         SignatureOk("pause_row_switch") && SignatureOk("pause_row_label") && SignatureOk("pause_label_table");
    g_caps.actionPrompts = SignatureOk("action_prompt_draw") && SignatureOk("action_prompt_draw_calls") &&
                           SignatureOk("action_prompt_check") && SignatureOk("action_prompt_check_call");
    g_caps.padImport = SignatureOk("xinput_get_state_jump");
    g_caps.slotClear = g_caps.inventory && SignatureOk("inventory_slot_clear");
    g_caps.gameShop = SignatureOk("shop_create") && SignatureOk("unit_register");
    g_caps.enemySpawn = g_caps.enemies && SignatureOk("enemy_create") && SignatureOk("enemy_set_spawn") &&
                        SignatureOk("class_lookup") && SignatureOk("link_units");
    g_caps.timeBonus = g_caps.mercCountdown && SignatureOk("merc_add_countdown") && SignatureOk("time_bonus_action");
    g_caps.hitCheckProbe = g_caps.enemies && SignatureOk("enemy_hit_check");
    g_caps.enemyDeathMark = g_caps.enemies && SignatureOk("enemy_mark_dead");
    g_caps.bossGunfire = g_caps.enemies && SignatureOk("em82_may_hurt") && SignatureOk("uem82_get_dti");
    g_caps.em45MayHurt = g_caps.enemies && SignatureOk("em45_may_hurt");
    g_caps.aheriMayHurt = g_caps.enemies && SignatureOk("aheri_may_hurt");
    g_caps.em45Brain = g_caps.enemies && SignatureOk("enemy_brain_update") && SignatureOk("enemy_move");
    g_caps.enemyBrains = g_caps.enemies && g_caps.players && SignatureOk("enemy_brain_update");
    g_caps.bossNoRefill = g_caps.enemies && SignatureOk("em41_update") && SignatureOk("em40_update") && SignatureOk("uem41_get_dti");
    g_caps.bossBrain = g_caps.enemies && SignatureOk("em40_can_dive") && SignatureOk("em40_ctor_story_wait") &&
                       SignatureOk("em40_intel_release") && SignatureOk("em40_part_life_apply");
    g_caps.em0bLetGo = g_caps.enemies && SignatureOk("em0b_die_catch_bomb") && SignatureOk("em0b_die_catch_bomb_release");
    g_caps.faderState = SignatureOk("fader_ctor");
    g_caps.fadeUnit = g_caps.faderState && SignatureOk("fade_unit_ctor");
    g_caps.stage308Setup = SignatureOk("s308_setup") && SignatureOk("s308_fuel_read") && SignatureOk("find_model") &&
                           SignatureOk("scene_base_setup") && SignatureOk("as308_get_dti");
    g_caps.stage705Update = SignatureOk("s705_update") && SignatureOk("s705_press_read");
    g_caps.stage705PressParts = g_caps.stage705Update && SignatureOk("stage_collision_part") && SignatureOk("s705_press_parts");
    g_caps.stage705PressWalkMesh = g_caps.stage705PressParts && SignatureOk("path_finder") && SignatureOk("walk_mesh_box") &&
                                   SignatureOk("s705_press_walk_mesh");
    g_caps.stage207Setup = SignatureOk("s207_setup") && SignatureOk("scene_base_setup");
    g_caps.storyGuests = SignatureOk("player_add") && SignatureOk("s203_guest") && SignatureOk("s204_guest") && SignatureOk("s207_guest") &&
                         SignatureOk("s209_guest");
    g_caps.onlineProbe = SignatureOk("network_custom_message");
    g_caps.networkSessionUpdate = SignatureOk("network_session_update") && SignatureOk("network_connection_update");
    g_caps.onlineSessions = SignatureOk("network_create_session") && SignatureOk("network_join_session") &&
                            SignatureOk("network_search_sessions") && SignatureOk("network_inquire_sessions") &&
                            SignatureOk("network_ping_sessions");
    g_caps.onlineSessionActions = SignatureOk("network_request_host") && SignatureOk("network_request_search") &&
                                  SignatureOk("network_request_join");
    g_caps.areaCameras = SignatureOk("area_camera_check") && SignatureOk("area_camera_none") && SignatureOk("area_camera_force") &&
                         SignatureOk("area_camera_set") && SignatureOk("rahcamera_get_dti");
    g_caps.sceneCamera = SignatureOk("camera_view");
    g_caps.sceneLook = SignatureOk("light_apply") && SignatureOk("light_apply_call") && SignatureOk("colour_filter_move");
    g_caps.materialMaps = SignatureOk("material_set_colour_map") && SignatureOk("material_set_normal_map");
    g_caps.models = SignatureOk("model_set") && SignatureOk("model_set_keep") && SignatureOk("model_set_motion") &&
                    SignatureOk("model_set_layers") && SignatureOk("prop_new") && SignatureOk("unit_register") &&
                    SignatureOk("unit_attach") && SignatureOk("motion_list_set") && SignatureOk("resource_get") &&
                    SignatureOk("joint_link_apply");
    g_caps.fatalHandler = SignatureOk("game_fatal_error");
    g_caps.bufferLocks = SignatureOk("vertex_buffer_lock") && SignatureOk("index_buffer_lock");
    g_caps.modelLoad = SignatureOk("model_load") && SignatureOk("model_load_merge_bit");
    g_caps.waitForCard = SignatureOk("wait_for_card");
    g_caps.stageLayouts = SignatureOk("stage_layouts") && SignatureOk("register_layout");
    g_caps.itemBox = SignatureOk("itembox_create") && SignatureOk("unit_register");
    g_caps.matchSetup = g_caps.gameWork && SignatureOk("merc_match_setup") && SignatureOk("merc_stage_table_use");
    g_caps.worldObjects = SignatureOk("obj_create") && SignatureOk("obj_set_spawn") && SignatureOk("set_record") && SignatureOk("set_record_count") &&
                          SignatureOk("obj_model_vtable") && SignatureOk("class_lookup") &&
                          SignatureOk("item_create") && SignatureOk("item_set_spawn") && SignatureOk("item_vtable") &&
                          SignatureOk("hourglass_ctor");
    g_caps.resources = g_caps.gameWork && SignatureOk("load_list_commit") && SignatureOk("load_class_archive") &&
                       SignatureOk("load_unit_archive") && SignatureOk("load_request") && SignatureOk("loader_instance_use") && SignatureOk("class_lookup") &&
                       SignatureOk("class_by_id");
    g_caps.mercHud = g_caps.mercCountdown && SignatureOk("merc_kill_cap") && SignatureOk("cockpit_draw_timer") &&
                     SignatureOk("cockpit_move_slot") && SignatureOk("merce_hud_draw") &&
                     SignatureOk("layout_page_elements") && SignatureOk("layout_set_element_draw") &&
                     SignatureOk("layout_element_count") && SignatureOk("cockpit_digit_templates") &&
                     SignatureOk("cockpit_digit_targets");
    g_caps.ownRings = SignatureOk("cockpit_move_slot") && SignatureOk("cockpit_given_item") && SignatureOk("cockpit_given_call") &&
                      SignatureOk("cockpit_flash_sprite") && SignatureOk("player_dying_time");
    // After gameWork and itemBox: computed before them, these three were always off (the pause
    // menu's quit wrote the game's save, the Organize screen kept Buy and Upgrade, user playtest
    // 2026-11-03).
    g_caps.matchQuit = g_caps.gameWork && SignatureOk("match_quit_state");
    g_caps.saveGuard = SignatureOk("save_file_write");
    g_caps.appRequest = SignatureOk("app_request");
    g_caps.itemBoxGuard = g_caps.itemBox && SignatureOk("itembox_panel_update") && SignatureOk("itembox_panel_tab");
    g_caps.itemBoxPictures = g_caps.itemBox && SignatureOk("itembox_picture_name");
    // The type records checked by name below are written by the game's own start-up code (its static initialisers: rMotionList's
    // at 0x00E9E4F1, uWp06's 0x00F02C16, uWp76's 0x00F045D6), not by the unpack. Read before the game got there, a name was still
    // empty and its capability off for the whole session: no borrowed motion played, no effect shown (Discord
    // 1585657372183887963, Mew's 0.4.0 as another loader's plugin: Twin Fury's damage without her moves, the Demolition Charge
    // with no explosion). Waited for here, up to kTypeRecordWaitMs.
    {
        struct TypeRecord {
            std::uintptr_t dti;
            const char* name;
        };
        static constexpr TypeRecord kRecords[] = {{re5::addr::kDtiMotionList, "rMotionList"},
                                                  {re5::addr::kDtiEffectList, "rEffectList"},
                                                  {re5::addr::kDtiWp76, "uWp76"},
                                                  {re5::addr::kDtiWp06, "uWp06"}};
        auto unwritten = [] {
            std::string names;
            for (const TypeRecord& r : kRecords) {
                if (DtiName(r.dti) != r.name) names += std::string(names.empty() ? "" : ", ") + r.name;
            }
            return names;
        };
        const DWORD since = GetTickCount();
        const std::string first = unwritten();
        std::string left = first;
        while (!left.empty() && GetTickCount() - since < kTypeRecordWaitMs) {
            Sleep(10);
            left = unwritten();
        }
        if (!first.empty() && left.empty()) {
            RM_LOGI("type records: %s written by the game's start-up %lu ms after the code check", first.c_str(),
                    GetTickCount() - since);
        } else if (!left.empty()) {
            RM_LOGW("type records: %s not written after %lu ms (rMotionList reads \"%s\"); what checks them stays off", left.c_str(),
                    GetTickCount() - since, DtiName(re5::addr::kDtiMotionList).c_str());
        }
    }
    // The motion list type is data: its name is checked too.
    const auto motionListName = ReadOr<std::uintptr_t>(re5::addr::kDtiMotionList + 4, 0);
    g_caps.motions = g_caps.players && SignatureOk("resource_get") && SignatureOk("resource_release") &&
                     SignatureOk("motion_list_set") && SignatureOk("char_set_motion") && motionListName &&
                     ReadCString(motionListName, 16) == "rMotionList";
    if (!g_caps.motions) {
        // Every borrowed move then logs only "no boss move for ... (motion signatures missing)": the reason is here.
        RM_LOGW("motions: borrowed motions and effects off from the start (players %s, signatures %s, the type record \"%s\"): "
                "skills and specials hit without their animation",
                g_caps.players ? "on" : "off",
                SignatureOk("resource_get") && SignatureOk("resource_release") && SignatureOk("motion_list_set") &&
                        SignatureOk("char_set_motion")
                    ? "OK"
                    : "missing",
                ReadCString(motionListName, 16).c_str());
    }
    g_caps.effects = g_caps.motions && SignatureOk("effect_create") && SignatureOk("effect_call_site") &&
                     ReadCString(ReadOr<std::uintptr_t>(re5::addr::kDtiEffectList + 4, 0), 16) == "rEffectList";
    g_caps.effectStop = g_caps.effects && SignatureOk("effect_stop");
    g_caps.effectsAt = g_caps.effects && SignatureOk("effect_create_at");
    g_caps.unitDraw = SignatureOk("unit_set_draw");
    g_caps.flameStream = g_caps.effectStop && SignatureOk("wp21_fire");
    g_caps.flameCharge = SignatureOk("wp21_charge");
    g_caps.giveGuard = g_caps.inventory && SignatureOk("give_item") && SignatureOk("net_give_item") && SignatureOk("net_receive_item");
    g_caps.partner = g_caps.players && g_caps.gameWork && SignatureOk("player_add") && SignatureOk("class_by_id");
    g_caps.partnerDeath = g_caps.partner && SignatureOk("player_death_event");
    g_caps.partnerCamera = g_caps.partnerDeath && SignatureOk("viewports_camera") && SignatureOk("death_camera_reset");
    g_caps.dyingView = g_caps.players && SignatureOk("dying_view_restore");
    g_caps.viewCamera = g_caps.players && SignatureOk("viewport_camera_set");
    g_caps.equipCell = g_caps.inventory && SignatureOk("player_equip_cell");
    g_caps.coopSendRecord = g_caps.inventory && SignatureOk("coop_send_record");
    g_caps.physicsShots = SignatureOk("physics_shot_pass") && SignatureOk("physics_shots_clear");
    g_caps.weaponLevels = g_caps.inventory && SignatureOk("weapon_reload_levels") && SignatureOk("weapon_capacity_levels");
    g_caps.infiniteAmmo = g_caps.inventory && SignatureOk("weapon_infinite_check") && SignatureOk("shot_infinite_check");
    g_caps.em84DieBlow = SignatureOk("em84_dieblow_gameover");
    g_caps.em82Tuning = SignatureOk("em82_set_pose") && SignatureOk("em82_pick_rage") && SignatureOk("em82_rage_timer");
    g_caps.renderDevice = SignatureOk("render_instance_store") && SignatureOk("render_create_device");
    g_caps.em84Tuning = SignatureOk("em84_chance_read") && SignatureOk("em84_cooldown_a_read") && SignatureOk("em84_cooldown_b_read") &&
                        SignatureOk("em84_chance_data") && SignatureOk("em84_cooldown_a_data") && SignatureOk("em84_cooldown_b_data");
    g_caps.weaponScope = g_caps.inventory && g_caps.actions && SignatureOk("weapon_record") && SignatureOk("weapon_scope_read");
    const bool gameplayMode = g_caps.players && g_caps.gameWork && SignatureOk("gameplay_mode") && SignatureOk("gameplay_versus");
    g_caps.gameplayTint = gameplayMode && g_caps.sceneLook && SignatureOk("stage_colours");
    const bool normalCamera = gameplayMode && g_caps.weaponScope && SignatureOk("camera_normal") && SignatureOk("qol_action_ids");
    g_caps.gameplayView = normalCamera && SignatureOk("camera_projection");
    g_caps.gameplaySight = normalCamera && SignatureOk("aim_beam") && SignatureOk("aim_reticle") &&
                           SignatureOk("aim_laser_fields") && SignatureOk("qol_pad_mode") &&
                           SignatureOk("aim_laser_update") && SignatureOk("aim_laser_fade") && SignatureOk("aim_laser_base_rgb") &&
                           SignatureOk("aim_laser_owner_rgb") && SignatureOk("aim_laser_other_rgb") && SignatureOk("aim_laser_live_rgb") &&
                           SignatureOk("aim_laser_inner_rgb") && SignatureOk("aim_laser_outer_rgb") && SignatureOk("aim_laser_dot_draw") &&
                           SignatureOk("aim_laser_weapon_ready") && SignatureOk("aim_laser_disabled") && SignatureOk("aim_laser_input_mode") &&
                           SignatureOk("aim_laser_mouse_hit") && SignatureOk("aim_dot_count") && SignatureOk("aim_dot_parts") &&
                           SignatureOk("aim_dot_stride") && SignatureOk("aim_dot_channels") && SignatureOk("aim_dot_type") &&
                           SignatureOk("aim_dot_next");
    g_caps.gameplayAim = g_caps.gameplaySight && SignatureOk("aim_controls") && SignatureOk("aim_angles") &&
                         SignatureOk("aim_mouse_reverse") &&
                         SignatureOk("aim_ray") && SignatureOk("aim_cursor") && SignatureOk("aim_split") &&
                         SignatureOk("aim_pose") && SignatureOk("qol_step_clock") && SignatureOk("qol_input_lock") &&
                         SignatureOk("qol_freeze") && SignatureOk("qol_local_input");
    g_caps.gameplayWalk = normalCamera && SignatureOk("qol_ready_begin") && SignatureOk("qol_ready_loop") &&
                          SignatureOk("qol_fire") && SignatureOk("qol_reload") && SignatureOk("qol_step_clock") &&
                          SignatureOk("qol_local_input") && SignatureOk("qol_move_axes") && SignatureOk("qol_move_key") &&
                          SignatureOk("qol_input_update") && SignatureOk("qol_dead_zone") && SignatureOk("qol_right_axes") &&
                          SignatureOk("qol_control_type") && SignatureOk("qol_pad_mode") && SignatureOk("qol_aim_stick") &&
                          SignatureOk("qol_zoom_input") &&
                          SignatureOk("qol_freeze") && SignatureOk("qol_input_lock") && SignatureOk("qol_suppressed") &&
                          SignatureOk("qol_leg_solve") && SignatureOk("qol_leg_call") && SignatureOk("qol_can_sync") &&
                          SignatureOk("qol_sync") && SignatureOk("qol_send_position") && SignatureOk("qol_receive_position");
    g_caps.twinGuns = SignatureOk("item_unit_create") && SignatureOk("unit_set_euler") && SignatureOk("unit_attach") &&
                      SignatureOk("wp76_fire") && DtiName(re5::addr::kDtiWp76) == "uWp76";
    g_caps.jointPosition = SignatureOk("joint_position");
    // The hand grenade's flight update as the layout reads it, its class by name and its vtable's flight slot.
    g_caps.grenadeBlasts = SignatureOk("item_unit_create") && SignatureOk("wp06_flight") && SignatureOk("wp06_flight_live") &&
                           SignatureOk("wp06_flight_fuse") && SignatureOk("wp06_flight_attack") && SignatureOk("wp06_flight_sound") &&
                           DtiName(re5::addr::kDtiWp06) == "uWp06" &&
                           ReadOr<std::uintptr_t>(re5::addr::kVtableWp06 + kVtableGrenadeFlight, 0) == re5::addr::kFnWp06Flight;
    return all;
}

std::uintptr_t DtiOf(std::uintptr_t object) {
    const auto vtable = ReadOr<std::uintptr_t>(object, 0);
    const auto getDti = ReadOr<std::uintptr_t>(vtable + re5::off::kVtableGetDti, 0);
    // getDTI is a `mov eax, imm32; ret` stub on every class seen so far; read
    // the immediate instead of calling into the game.
    unsigned char stub[6]{};
    if (!getDti || !SafeCopy(stub, getDti, sizeof(stub)) || stub[0] != 0xB8 || stub[5] != 0xC3) {
        return 0;
    }
    std::uintptr_t dti = 0;
    std::memcpy(&dti, stub + 1, sizeof(dti));
    return dti;
}

bool IsKindOf(std::uintptr_t object, std::uintptr_t dti) {
    auto current = DtiOf(object);
    for (int depth = 0; current && depth < 24; ++depth) {
        if (current == dti) {
            return true;
        }
        current = ReadOr<std::uintptr_t>(current + re5::off::kDtiParent, 0);
    }
    return false;
}

std::string DtiName(std::uintptr_t dti) {
    return dti ? ReadCString(ReadOr<std::uintptr_t>(dti + re5::off::kDtiName, 0)) : std::string{};
}

std::string ClassName(std::uintptr_t object) { return DtiName(DtiOf(object)); }

bool InMeleeAction(std::uintptr_t player) {
    const auto action = player ? ReadOr<std::uintptr_t>(player + re5::off::kPlayerAction, 0) : 0;
    const std::uintptr_t dti = action ? DtiOf(action) : 0;
    if (!dti) return false;
    // One name read per action class.
    static std::mutex mutex;
    static std::map<std::uintptr_t, bool> melee;
    std::lock_guard lock(mutex);
    const auto it = melee.find(dti);
    if (it != melee.end()) return it->second;
    const std::string name = DtiName(dti);
    // Excella's injection too (the user, 2026-12-02: "the excella injection ... doesn't count for the upgrade"): taken to be
    // its Plaga syringe, pl_act_plaga_stick_in/out (no attack_ name; the kill log's `kill: by` line shows the action).
    const bool hit = name.rfind("cPlAction_pl_act_attack", 0) == 0 || name == "cPlAction_pl_act_knife_attack" ||
                     name.rfind("cPlAction_pl_act_plaga_stick", 0) == 0;
    melee.emplace(dti, hit);
    return hit;
}

std::optional<CharacterHp> ReadHp(std::uintptr_t character) {
    std::int16_t hp = 0;
    std::int16_t max = 0;
    if (!SafeRead(character + re5::off::kHp, hp) || !SafeRead(character + re5::off::kMaxHp, max) || max <= 0) {
        return std::nullopt;
    }
    return CharacterHp{hp, max};
}

bool WriteHp(std::uintptr_t character, int hp) {
    const auto current = ReadHp(character);
    if (!current) {
        return false;
    }
    const auto clamped = static_cast<std::int16_t>(hp < 0 ? 0 : (hp > current->max ? current->max : hp));
    return SafeStore(character + re5::off::kHp, clamped);
}

bool SegmentResult::Blocked() const { return (flags & re5::off::kSegmentBlocked) != 0; }

namespace {

// The query runs on the collision singleton the caller leaves in ECX (the game's callers load
// [kCollision] just before; the inner query 0x004B95A0 stores ECX as its world): a thiscall.
using SegmentHitFn = unsigned(__thiscall*)(std::uintptr_t collision, const float* seg, float* hit, float* out2, void* out3,
                                           int a5, std::uint32_t mask, int a7);

bool CallSegmentHit(std::uintptr_t collision, const float* seg, float* hit, float* out2, void* out3, StageMesh mesh, unsigned& flags) {
    __try {
        flags = reinterpret_cast<SegmentHitFn>(re5::addr::kFnSegmentHit)(collision, seg, hit, out2, out3, static_cast<int>(mesh),
                                                                        re5::off::kCollisionMask, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

using ChangeActionFn = bool(__thiscall*)(std::uintptr_t self, int id, int a2, std::uintptr_t requester, int priority, int a5);

// The file name of the loaded module (not the game's) whose executable code holds `fn`, else "".
std::string ForeignCodeModule(std::uintptr_t fn) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!fn || VirtualQuery(reinterpret_cast<const void*>(fn), &mbi, sizeof(mbi)) != sizeof(mbi) || mbi.State != MEM_COMMIT ||
        !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
        return {};
    }
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(fn), &module) ||
        module == nullptr || module == GetModuleHandleW(nullptr)) {
        return {};
    }
    char path[MAX_PATH] = {};
    if (!GetModuleFileNameA(module, path, MAX_PATH)) return "a module";
    const char* name = std::strrchr(path, '\\');
    return name ? name + 1 : path;
}

// The mod's own ChangeAction calls under way on this thread (InModActionRequest).
thread_local int t_modActionRequests = 0;

bool CallChangeAction(std::uintptr_t fn, std::uintptr_t self, int id, bool& started) {
    __try {
        started = reinterpret_cast<ChangeActionFn>(fn)(self, id, 0, 0, -1, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool Finite(float v) { return v == v && v > -1.0e9f && v < 1.0e9f; }

using MayHurtFn = std::uint32_t(__thiscall*)(std::uintptr_t self, std::uint32_t region, std::uint32_t amount);

bool CallMayHurt(std::uintptr_t fn, std::uintptr_t self, int region, int amount, std::uint32_t& out) {
    __try {
        out = reinterpret_cast<MayHurtFn>(fn)(self, static_cast<std::uint32_t>(region), static_cast<std::uint32_t>(amount));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

}  // namespace

std::optional<std::uint32_t> EnemyMayHurt(std::uintptr_t enemy, int region, int amount) {
    const auto vtable = enemy ? ReadOr<std::uintptr_t>(enemy, 0) : 0;
    const auto fn = vtable ? ReadOr<std::uintptr_t>(vtable + re5::off::kVtableMayHurt, 0) : 0;
    if (fn < 0x00400000 || fn > 0x01000000) return std::nullopt;
    std::uint32_t out = 0;
    if (!CallMayHurt(fn, enemy, region, amount, out)) return std::nullopt;
    return out & 0xFFu;  // a bool in AL (Aheri's: MOV AL,1 / XOR AL,AL)
}

std::optional<SegmentResult> CastSegment(const float from[3], const float to[3], StageMesh mesh) {
    if (!g_caps.collision) return std::nullopt;
    for (int k = 0; k < 3; ++k) {
        if (!Finite(from[k]) || !Finite(to[k])) return std::nullopt;
    }
    alignas(16) float seg[8] = {from[0], from[1], from[2], 0.0f, to[0], to[1], to[2], 0.0f};
    alignas(16) float hit[4] = {};
    alignas(16) float out2[4] = {};
    alignas(16) unsigned char out3[32] = {};
    const auto collision = ReadOr<std::uintptr_t>(re5::addr::kCollision, 0);
    if (!collision) return std::nullopt;  // no world loaded
    SegmentResult r;
    if (!CallSegmentHit(collision, seg, hit, out2, out3, mesh, r.flags)) {
        RM_LOGW("collision: segment query faulted; casts off");
        g_caps.collision = false;
        return std::nullopt;
    }
    for (int k = 0; k < 3; ++k) r.hit[k] = hit[k];
    std::memcpy(&r.surface, out3, sizeof r.surface);
    return r;
}

bool InModActionRequest() { return t_modActionRequests > 0; }

bool StartAction(std::uintptr_t character, int id, const char* expectedClass, bool atZeroHp) {
    const auto hp = character ? ReadHp(character) : std::nullopt;
    if (!hp || hp->hp < 0 || (hp->hp == 0 && !atZeroHp)) return false;
    return StartPartAction(character, id, expectedClass);
}

bool StartPartAction(std::uintptr_t character, int id, const char* expectedClass) {
    if (!g_caps.actions || !character || id < 0) return false;
    const auto count = ReadOr<std::uint32_t>(character + re5::off::kCharActionCount, 0);
    const auto data = ReadOr<std::uintptr_t>(character + re5::off::kCharActionData, 0);
    if (static_cast<std::uint32_t>(id) >= count || count > 512 || !data) return false;
    const auto action = ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(id) * 4, 0);
    if (!action || ClassName(action) != expectedClass) return false;
    const auto vtable = ReadOr<std::uintptr_t>(character, 0);
    const auto fn = vtable ? ReadOr<std::uintptr_t>(vtable + re5::off::kVtableChangeAction, 0) : 0;
    if (fn != re5::addr::kFnPlayerChangeAction && fn != re5::addr::kFnEnemyChangeAction && fn != re5::addr::kFnChangeAction) {
        // Another mod's function in the slot (Enhanced Movement 3.5 on the user's Deck, 2026-11-29: every boss move's hold,
        // the Uroboros form's strikes and end and the online weapon switch were refused there): the game calls the slot as
        // it is, so this does too, once it is code inside a loaded module other than the game's.
        const std::string module = ForeignCodeModule(fn);
        static std::uintptr_t told = 0;
        if (module.empty()) {
            if (std::exchange(told, fn) != fn) {
                RM_LOGW("actions: %s has ChangeAction %08X, not a known one nor another module's code; not called", ClassName(character).c_str(),
                        static_cast<unsigned>(fn));
            }
            return false;
        }
        if (std::exchange(told, fn) != fn) {
            RM_LOGI("actions: %s's ChangeAction is %08X in %s (another mod's); called as the game calls it", ClassName(character).c_str(),
                    static_cast<unsigned>(fn), module.c_str());
        }
    }
    bool started = false;
    ++t_modActionRequests;
    const bool called = CallChangeAction(fn, character, id, started);
    --t_modActionRequests;
    if (!called) {
        RM_LOGW("actions: ChangeAction faulted; actions off");
        g_caps.actions = false;
        return false;
    }
    return started;
}

namespace {
bool CallMarkDead(std::uintptr_t brain) {
    using MarkDeadFn = void(__thiscall*)(std::uintptr_t brain);
    __try {
        reinterpret_cast<MarkDeadFn>(re5::addr::kFnEnemyMarkDead)(brain);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}
}  // namespace

bool DeathMarked(std::uintptr_t enemy) {
    return enemy != 0 && (ReadOr<std::uint32_t>(enemy + re5::off::kEnemyHitFlags, 0) & re5::off::kEnemyDeathMark) != 0;
}

bool MarkDead(std::uintptr_t enemy) {
    if (!enemy) return false;
    if (DeathMarked(enemy)) return true;
    if (!g_caps.enemyDeathMark) return false;
    const auto brain = ReadOr<std::uintptr_t>(enemy + re5::off::kEnemyBrain, 0);
    if (!brain || ReadOr<std::uintptr_t>(brain + re5::off::kBrainUnit, 0) != enemy || ClassName(brain).rfind("uEmIntel", 0) != 0) return false;
    if (!CallMarkDead(brain)) {
        RM_LOGW("enemies: the game's death mark faulted; off");
        g_caps.enemyDeathMark = false;
        return false;
    }
    return DeathMarked(enemy);
}

bool EnemyOwnedHere(std::uintptr_t enemy) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kSEnemyInstance, 0);
    const auto units = manager ? ReadOr<std::uintptr_t>(manager + re5::off::kSEnemyNetUnits, 0) : 0;
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto work = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
    if (!enemy || !units || !work) return true;
    const auto entry = units + static_cast<std::size_t>(ReadOr<std::uint32_t>(enemy + re5::off::kUnitNetworkId, 0)) * re5::off::kNetUnitSize;
    if (ReadOr<std::uintptr_t>(entry + re5::off::kNetUnitUnit, 0) != enemy) return true;
    return ReadOr<std::uint8_t>(entry + re5::off::kNetUnitOwner, 0) == ReadOr<std::uint32_t>(work + re5::off::kGameOwnSlot, 0);
}

std::vector<int> ActionIdsOf(std::uintptr_t character, const char* cls) {
    std::vector<int> ids;
    if (!character || !cls) return ids;
    const auto count = ReadOr<std::uint32_t>(character + re5::off::kCharActionCount, 0);
    const auto data = ReadOr<std::uintptr_t>(character + re5::off::kCharActionData, 0);
    if (count > 512 || !data) return ids;
    for (std::uint32_t id = 0; id < count; ++id) {
        const auto action = ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(id) * 4, 0);
        if (action && ClassName(action) == cls) ids.push_back(static_cast<int>(id));
    }
    return ids;
}

std::vector<std::string> ActionNames(std::uintptr_t character) {
    std::vector<std::string> names;
    if (!character) return names;
    const auto count = ReadOr<std::uint32_t>(character + re5::off::kCharActionCount, 0);
    const auto data = ReadOr<std::uintptr_t>(character + re5::off::kCharActionData, 0);
    if (count > 512 || !data) return names;
    for (std::uint32_t id = 0; id < count; ++id) {
        const auto action = ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(id) * 4, 0);
        names.push_back(action ? ClassName(action) : std::string());
    }
    return names;
}

int CurrentActionId(std::uintptr_t character) {
    const auto current = character ? ReadOr<std::uintptr_t>(character + re5::off::kPlayerAction, 0) : 0;
    if (!current) return -1;
    const auto count = ReadOr<std::uint32_t>(character + re5::off::kCharActionCount, 0);
    const auto data = ReadOr<std::uintptr_t>(character + re5::off::kCharActionData, 0);
    if (count > 512 || !data) return -1;
    for (std::uint32_t id = 0; id < count; ++id) {
        if (ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(id) * 4, 0) == current) return static_cast<int>(id);
    }
    return -1;
}

namespace {

using ActionStartFn = std::uintptr_t(__fastcall*)(std::uintptr_t action);
bool g_holdStartTried = false;
bool g_holdStartIn = false;

// The hold's start: the game's own, then the done bit the old action's end left is cleared (the
// game's other starts clear the whole word, 0x00B7A240).
std::uintptr_t __fastcall HoldStart(std::uintptr_t action) {
    const auto result = reinterpret_cast<ActionStartFn>(re5::addr::kFnPlActTestStart)(action);
    const auto player = ReadOr<std::uintptr_t>(action + re5::off::kActionPlayer, 0);
    if (player) {
        const auto flags = ReadOr<std::uint32_t>(player + re5::off::kPlayerActionFlags, 0);
        if (flags & re5::off::kActionDone) SafeStore<std::uint32_t>(player + re5::off::kPlayerActionFlags, flags & ~re5::off::kActionDone);
    }
    return result;
}

}  // namespace

bool EnsureHoldStartClearsDone(std::uintptr_t player) {
    if (g_holdStartIn) return true;
    if (g_holdStartTried || !player) return false;
    const auto count = ReadOr<std::uint32_t>(player + re5::off::kCharActionCount, 0);
    const auto data = ReadOr<std::uintptr_t>(player + re5::off::kCharActionData, 0);
    if (!data || count <= static_cast<std::uint32_t>(re5::off::kPlActHold) || count > 512) return false;
    g_holdStartTried = true;
    const auto action = ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(re5::off::kPlActHold) * 4, 0);
    const auto vtable = action ? ReadOr<std::uintptr_t>(action, 0) : 0;
    const std::uintptr_t slotAt = re5::addr::kVtablePlActTest + re5::off::kActionSlotStart;
    const auto start = ReadOr<std::uintptr_t>(slotAt, 0);
    const auto update = ReadOr<std::uintptr_t>(slotAt + 4, 0);
    const auto done = ReadOr<std::uintptr_t>(slotAt + 0x10, 0);  // slot 10
    const std::string cls = action ? ClassName(action) : "";
    const bool expected = cls == "cPlAction_pl_act_test" && vtable == re5::addr::kVtablePlActTest &&
                          start == re5::addr::kFnPlActTestStart && update == re5::addr::kFnPlActTestUpdate &&
                          done == re5::addr::kFnActionDefaultDone;
    if (!expected) {
        RM_LOGW("actions: the hold's start left as it is: action 0xA8 %s, vtable %08X, start %08X, update %08X, slot 10 %08X",
                cls.c_str(), static_cast<unsigned>(vtable), static_cast<unsigned>(start), static_cast<unsigned>(update),
                static_cast<unsigned>(done));
        return false;
    }
    const auto ours = reinterpret_cast<std::uintptr_t>(&HoldStart);
    auto* p = reinterpret_cast<void*>(slotAt);
    DWORD old = 0;
    if (!VirtualProtect(p, sizeof(ours), PAGE_READWRITE, &old)) {
        RM_LOGW("actions: the hold's start left as it is (its vtable is not writable)");
        return false;
    }
    const bool ok = SafeStore<std::uintptr_t>(slotAt, ours);
    VirtualProtect(p, sizeof(ours), old, &old);
    g_holdStartIn = ok && ReadOr<std::uintptr_t>(slotAt, 0) == ours;
    RM_LOGI("actions: the hold's start (vtable %08X slot 6) %s", static_cast<unsigned>(re5::addr::kVtablePlActTest),
            g_holdStartIn ? "now clears the done bit after its own" : "could not be replaced");
    return g_holdStartIn;
}

namespace {

using DodgePrepFn = void(__thiscall*)(std::uintptr_t self, std::uintptr_t player);

bool CallDodgePrep(std::uintptr_t self, std::uintptr_t player) {
    __try {
        reinterpret_cast<DodgePrepFn>(re5::addr::kFnPlayerDodgePrep)(self, player);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

}  // namespace

bool StartDodge(std::uintptr_t player, const float toward[3]) {
    if (!g_caps.dodge || !g_caps.actions || !player) return false;
    for (int k = 0; k < 3; ++k) {
        if (!Finite(toward[k])) return false;
    }
    for (int k = 0; k < 3; ++k) SafeStore<float>(player + re5::off::kPlayerThreatPoint + static_cast<std::size_t>(k) * 4, toward[k]);
    const auto owner = ReadOr<std::uintptr_t>(player + re5::off::kPlayerDodgeOwner, 0);
    if (owner && !CallDodgePrep(owner + re5::off::kDodgePrepOffset, player)) {
        RM_LOGW("dodge: prep faulted; dodges off");
        g_caps.dodge = false;
        return false;
    }
    return StartAction(player, re5::off::kPlActAvoidFront, "cPlAction_pl_act_avoid_front");
}

std::string CurrentActionName(std::uintptr_t character) {
    const auto action = character ? ReadOr<std::uintptr_t>(character + re5::off::kPlayerAction, 0) : 0;
    return action ? ClassName(action) : std::string();
}

namespace {

using TurnToFn = void(__thiscall*)(std::uintptr_t character, unsigned frames);

bool CallTurnTo(std::uintptr_t fn, std::uintptr_t character, unsigned frames) {
    __try {
        reinterpret_cast<TurnToFn>(fn)(character, frames);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

}  // namespace

// Writes code bytes over the ones expected there; false (nothing written) when they differ.
bool WriteCode(std::uintptr_t address, const char* expectedHex, const unsigned char* bytes, std::size_t size) {
    if (!BytesMatch(address, expectedHex)) return false;
    auto* p = reinterpret_cast<void*>(address);
    DWORD old = 0;
    if (!VirtualProtect(p, size, PAGE_EXECUTE_READWRITE, &old)) return false;
    const bool ok = SafeWrite(address, bytes, size);
    VirtualProtect(p, size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, size);
    return ok;
}

// Only while a managed online group occupies an extra seat. Compare every site before
// changing any of them, and only undo our own changes. Leave normal pairs alone.
namespace {
struct PartySite {
    std::uintptr_t address;
    const char* before;
    const char* during;
    int offset;
    unsigned char from;
    unsigned char to;
};
constexpr PartySite kPartySites[] = {
    {re5::addr::kPartyMirror, "83 F9 02 89 4C 24 14 0F 8C D2 FE FF FF", "83 F9 04 89 4C 24 14 0F 8C D2 FE FF FF", 2, 2, 4},
    // Mercenaries has mode != 1. SETNE supplies one to the loader's 2 + 2 * flag.
    {re5::addr::kPartyLoad, "83 79 58 01 0F 94 C2 33 DB 33 F6 8D 54 12 02", "83 79 58 01 0F 95 C2 33 DB 33 F6 8D 54 12 02", 5, 0x94, 0x95},
    {re5::addr::kPartyFall, "39 5A 58 74 54", "39 5A 58 EB 54", 3, 0x74, 0xEB},
    {re5::addr::kPartyDying, "39 59 58 74 3A", "39 59 58 EB 3A", 3, 0x74, 0xEB},
};
std::mutex g_partyLock;
unsigned g_partySites = 0;
bool SetPartySite(const PartySite& site, bool on) {
    if (!BytesMatch(site.address, on ? site.before : site.during)) return false;
    char expected[3]{};
    std::snprintf(expected, sizeof(expected), "%02X", static_cast<unsigned>(on ? site.from : site.to));
    return WriteCode(site.address + site.offset, expected, on ? &site.to : &site.from, 1);
}
bool PartyAvailable() {
    for (const auto& site : kPartySites)
        if (!BytesMatch(site.address, site.before)) return false;
    return true;
}
}  // namespace

bool PartySupported() {
    std::lock_guard lock(g_partyLock);
    return !g_partySites && PartyAvailable();
}
bool PartyMode(bool enabled) {
    std::lock_guard lock(g_partyLock);
    constexpr unsigned all = (1u << std::size(kPartySites)) - 1;
    if (enabled && g_partySites == all) return true;
    if (enabled && !g_partySites && PartyAvailable()) {
        for (unsigned i = 0; i < std::size(kPartySites); ++i) {
            if (!SetPartySite(kPartySites[i], true)) break;
            g_partySites |= 1u << i;
        }
        if (g_partySites == all) {
            RM_LOGI("online trial: four native seats active for this group");
            return true;
        }
    }
    if (g_partySites) {
        for (unsigned i = 0; i < std::size(kPartySites); ++i)
            if ((g_partySites & (1u << i)) && SetPartySite(kPartySites[i], false)) g_partySites &= ~(1u << i);
        if (!g_partySites) RM_LOGI("online trial: native pair rules restored");
        else RM_LOGW("online trial: could not restore changed seat rules 0x%X", g_partySites);
    }
    return !enabled && !g_partySites;
}
void EndPartyMode() { PartyMode(false); }

void ApplyCodeFixes() {
    // Excella's finisher ends a Majini in its bomb death, whose effect in mode 2 is a file the PC
    // game lacks: the death takes the mode-5 (Reunion) choice instead, uEm14's em140a from her own
    // archive (re5_layout.h, kDeadBombModeJump).
    if (SignatureOk("dead_bomb_mode_check")) {
        static const unsigned char kNops[] = {0x90, 0x90};
        const bool ok = WriteCode(re5::addr::kDeadBombModeJump, "75 0B", kNops, sizeof(kNops));
        RM_LOGI("code fix: a Majini's bomb death takes Reunion's effect (Excella's finisher): %s", ok ? "applied" : "failed");
    } else {
        RM_LOGW("code fix: the bomb death's mode check is not as expected; Excella's finisher on a Majini may end the game");
    }
    // The flamethrower ties its gun to the player's hand every frame with the hand's offset picked by the body, not by
    // the hand: Jill, Excella and Rebecca (Sheva's body, Chris's hand) held it turned round, its flame going behind or
    // beside them. Its check reads the hand's flag instead (re5_layout.h, kWp21HandLinkBodyCheck); Chris and Sheva
    // are as before.
    if (SignatureOk("wp21_hand_link_body") && SignatureOk("wp21_hand_link_hand")) {
        static const unsigned char kHandFlag[] = {0x80, 0xBB, 0xF9, 0x1A, 0x00, 0x00, 0x00};
        const bool ok = WriteCode(re5::addr::kWp21HandLinkBodyCheck, "80 BB F8 1A 00 00 00", kHandFlag, sizeof(kHandFlag));
        RM_LOGI("code fix: the flamethrower's hand offset follows the hand (Jill, Excella, Rebecca hold it the right way): %s",
                ok ? "applied" : "failed");
    } else {
        RM_LOGW("code fix: the flamethrower's hand link is not as expected; Jill, Excella and Rebecca may hold it turned round");
    }
    // Mercenaries' cockpit loads the plain life layout, which has no name sprites for Barry, Josh, Excella and Rebecca:
    // their rings (and Piers's, on Barry's costume) named nobody (the user, 2026-12-07: "The Ring says nothing"). Mode 2
    // takes the Gold edition's layout as Reunion (mode 5) does: the same HUD with the Reunion four's names (re5_layout.h,
    // kCockpitLayoutModeCheck). Modes 0 and 1 (the campaign) keep the plain one.
    if (SignatureOk("cockpit_layout_mode")) {
        static const unsigned char kModes2To5[] = {0x83, 0xE8, 0x02, 0x83, 0xF8, 0x03, 0x76, 0x10, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
        const bool ok = WriteCode(re5::addr::kCockpitLayoutModeCheck, "83 F8 03 74 13 83 F8 04 74 0E 83 F8 05 74 09", kModes2To5,
                                  sizeof(kModes2To5));
        RM_LOGI("code fix: Mercenaries' cockpit takes the Gold edition's life layout (Barry's, Josh's, Excella's and Rebecca's rings "
                "name them): %s",
                ok ? "applied" : "failed");
    } else {
        RM_LOGW("code fix: the cockpit's layout choice is not as expected; Barry's, Josh's, Excella's and Rebecca's rings stay unnamed");
    }
}

bool TurnTo(std::uintptr_t character, float yaw, int frames) {
    if (!g_caps.turn || !character || !(yaw > -7.0f && yaw < 7.0f)) return false;
    // Only through the character's own virtual, when it is the routine the signature checked.
    const auto vtable = ReadOr<std::uintptr_t>(character, 0);
    const auto fn = vtable ? ReadOr<std::uintptr_t>(vtable + re5::off::kVtableTurnTo, 0) : 0;
    if (fn != re5::addr::kFnCharTurnTo) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            RM_LOGW("turn: %s has %08X at the turn's slot, not the known one; not called", ClassName(character).c_str(),
                    static_cast<unsigned>(fn));
        }
        return false;
    }
    if (!SafeStore(character + re5::off::kCharYaw, yaw)) return false;
    if (!CallTurnTo(fn, character, static_cast<unsigned>(std::max(0, frames)))) {
        RM_LOGW("turn: the turn faulted; turning off");
        g_caps.turn = false;
        return false;
    }
    return true;
}

namespace {

using ResourceGetFn = std::uintptr_t(__thiscall*)(std::uintptr_t manager, std::uintptr_t dti, const char* path, unsigned flags);
using MotionListSetFn = void(__thiscall*)(std::uintptr_t model, std::uintptr_t list, int slot);
using CharSetMotionFn = void(__thiscall*)(std::uintptr_t character, int layer, unsigned id, float blend, float start, float speed,
                                          unsigned flags);
constexpr unsigned kLookupOnly = 0x80;    // the get's flags: never load
constexpr unsigned kPlayOnce = 4;         // the motion call's flags
constexpr std::size_t kListMotions = 0x60;  // rMotionList: its motion data (u16 count at +6, pointers from +8)
constexpr std::size_t kTrackSize = 0x20;    // a motion's track: +1 type (0..2 a bone's, 3..4 the root's), +3 bone id
constexpr std::uint8_t kBodyBones = 64;     // bone ids 0..63: every player rig's body (the rest: clothing, hair)

bool CallResourceGetTyped(std::uintptr_t manager, std::uintptr_t dti, const char* path, unsigned flags, std::uintptr_t& out) {
    __try {
        out = reinterpret_cast<ResourceGetFn>(re5::addr::kFnResourceGet)(manager, dti, path, flags);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallResourceGet(std::uintptr_t manager, const char* path, std::uintptr_t& out) {
    __try {
        out = reinterpret_cast<ResourceGetFn>(re5::addr::kFnResourceGet)(manager, re5::addr::kDtiMotionList, path, kLookupOnly);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallResourceRelease(std::uintptr_t manager, std::uintptr_t resource) {
    const std::uintptr_t fn = re5::addr::kFnResourceRelease;
    __try {
        // The release takes the manager in EAX and the resource in EDI.
        __asm {
            mov eax, manager
            mov edi, resource
            call fn
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallMotionListSet(std::uintptr_t model, std::uintptr_t list, int slot) {
    __try {
        reinterpret_cast<MotionListSetFn>(re5::addr::kFnMotionListSet)(model, list, slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallCharSetMotion(std::uintptr_t character, unsigned id, float blend, float speed, float startFrame = 0.0f) {
    __try {
        reinterpret_cast<CharSetMotionFn>(re5::addr::kFnCharSetMotion)(character, 0, id, blend, startFrame, speed, kPlayOnce);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// The motion record of `index` in the unit's slot (0: none).
std::uintptr_t MotionRecord(std::uintptr_t unit, int slot, int index) {
    if (!unit || slot < 0 || slot >= re5::off::kMotionListSlots || index < 0 || index > 0xFF) return 0;
    const auto list = ReadOr<std::uintptr_t>(unit + re5::off::kMotionLists + static_cast<std::size_t>(slot) * 4, 0);
    const auto motions = list ? ReadOr<std::uintptr_t>(list + kListMotions, 0) : 0;
    if (!motions || index >= ReadOr<std::uint16_t>(motions + 6, 0)) return 0;
    return ReadOr<std::uintptr_t>(motions + 8 + static_cast<std::size_t>(index) * 4, 0);
}

}  // namespace

std::uintptr_t LoadedMotionList(const char* path) {
    if (!g_caps.motions || !path) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager) return 0;
    std::uintptr_t list = 0;
    if (!CallResourceGet(manager, path, list)) {
        RM_LOGW("motions: the resource lookup faulted; borrowed motions off");
        g_caps.motions = false;
        return 0;
    }
    if (list && DtiOf(list) != re5::addr::kDtiMotionList && !IsKindOf(list, re5::addr::kDtiMotionList)) {
        RM_LOGW("motions: %s is a %s, not a motion list; not used", path, ClassName(list).c_str());
        ReleaseResource(list);
        return 0;
    }
    return list;
}

std::uintptr_t EffectList(const char* path, bool load) {
    if (!g_caps.motions || !path) return 0;  // the same get and release as the motions'
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager) return 0;
    std::uintptr_t list = 0;
    if (!CallResourceGetTyped(manager, re5::addr::kDtiEffectList, path, kLookupOnly, list)) {
        RM_LOGW("effects: the lookup of %s faulted", path);
        return 0;
    }
    if (list || !load) return list;
    if (!EffectFileExists(path)) {
        RM_LOGW("effects: %s.efl is not in nativePC_MT; not loaded", path);
        return 0;
    }
    if (!CallResourceGetTyped(manager, re5::addr::kDtiEffectList, path, 0, list)) {
        RM_LOGW("effects: loading %s faulted", path);
        return 0;
    }
    return list;
}

namespace {

using EffectCreateFn = std::uint32_t(__thiscall*)(std::uintptr_t manager, std::uintptr_t list, std::uintptr_t unit, int joint,
                                                  std::uintptr_t offset, int mode, std::uintptr_t settings, int group);
using EffectCreateAtFn = std::uint32_t(__thiscall*)(std::uintptr_t manager, std::uintptr_t list, std::uintptr_t position,
                                                    std::uintptr_t offset, int mode, std::uintptr_t settings, int group);

bool CallEffectCreateAt(std::uintptr_t manager, std::uintptr_t list, std::uintptr_t position, int group, std::uintptr_t settings,
                        std::uint32_t& id) {
    __try {
        id = reinterpret_cast<EffectCreateAtFn>(re5::addr::kFnEffectCreateAt)(manager, list, position, re5::addr::kEffectOffsetZero, 2,
                                                                             settings, group);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallPhysicsShotsClear(std::uintptr_t physics) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t)>(re5::addr::kFnPhysicsShotsClear)(physics);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// The physics system when it is the one the shot pass belongs to (its vtable is sBioHavok's), else 0.
std::uintptr_t PhysicsSystem() {
    const auto physics = ReadOr<std::uintptr_t>(re5::addr::kSystemPhysics, 0);
    return physics && ReadOr<std::uintptr_t>(physics, 0) == re5::addr::kVtblPhysics ? physics : 0;
}

bool CallUnitSetDraw(std::uintptr_t unit, bool drawn) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int)>(re5::addr::kFnUnitSetDraw)(unit, drawn ? 1 : 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallEffectCreate(std::uintptr_t manager, std::uintptr_t list, std::uintptr_t unit, int joint, int group, std::uintptr_t settings,
                      std::uint32_t& id) {
    __try {
        id = reinterpret_cast<EffectCreateFn>(re5::addr::kFnEffectCreate)(manager, list, unit, joint, re5::addr::kEffectOffsetZero, 4,
                                                                         settings, group);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallEffectStop(std::uintptr_t manager, std::uint32_t id) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, std::uint32_t)>(re5::addr::kFnEffectStop)(manager, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

}  // namespace

std::uint32_t StartEffect(const char* path, std::uintptr_t unit, int joint, float scale) {
    if (!g_caps.effects || !path || !*path || !unit) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kEffectManager, 0);
    if (!manager) return 0;
    const std::uintptr_t list = EffectList(path, false);  // lookup-only: a list not in memory is skipped
    if (!list) return 0;
    // The group the game's own starters give it (0x00770650): core lists 0x12, stage ones 0x14, others 0x13.
    const std::string_view p(path);
    const int group = p.rfind("effect\\efl\\core", 0) == 0 ? 0x12 : p.rfind("effect\\efl\\stage", 0) == 0 ? 0x14 : 0x13;
    // The game's own settings (two masks, a scale, a time rate), the scale ours when asked.
    alignas(16) std::uint32_t settings[12] = {};
    for (std::size_t i = 0; i < 12; ++i) settings[i] = ReadOr<std::uint32_t>(re5::addr::kEffectSettingsDefault + i * 4, 0);
    if (scale != 1.0f && scale > 0.0f) {
        for (std::size_t i = 4; i < 7; ++i) std::memcpy(&settings[i], &scale, 4);
    }
    std::uint32_t id = 0;
    const bool ok = CallEffectCreate(manager, list, unit, joint, group, reinterpret_cast<std::uintptr_t>(settings), id);
    ReleaseResource(list);
    if (!ok) {
        RM_LOGW("effects: starting %s faulted; the elements' looks are off", path);
        g_caps.effects = false;
        return 0;
    }
    return id != 0 ? id : 1;  // started (an id of 0 would read as "not started")
}

bool PlayEffect(const char* path, std::uintptr_t unit) { return StartEffect(path, unit, -1) != 0; }

std::uint32_t StartEffectAt(const char* path, const float pos[3], float scale) {
    if (!g_caps.effectsAt || !path || !*path || !pos) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kEffectManager, 0);
    if (!manager) return 0;
    const std::uintptr_t list = EffectList(path, false);  // lookup-only: a list not in memory is skipped
    if (!list) return 0;
    const std::string_view p(path);
    const int group = p.rfind("effect\\efl\\core", 0) == 0 ? 0x12 : p.rfind("effect\\efl\\stage", 0) == 0 ? 0x14 : 0x13;
    alignas(16) std::uint32_t settings[12] = {};
    for (std::size_t i = 0; i < 12; ++i) settings[i] = ReadOr<std::uint32_t>(re5::addr::kEffectSettingsDefault + i * 4, 0);
    if (scale != 1.0f && scale > 0.0f) {
        for (std::size_t i = 4; i < 7; ++i) std::memcpy(&settings[i], &scale, 4);
    }
    alignas(16) float where[4] = {pos[0], pos[1], pos[2], 0.0f};
    std::uint32_t id = 0;
    const bool ok = CallEffectCreateAt(manager, list, reinterpret_cast<std::uintptr_t>(where), group,
                                       reinterpret_cast<std::uintptr_t>(settings), id);
    ReleaseResource(list);
    if (!ok) {
        RM_LOGW("effects: starting %s at a place faulted; effects at a place are off", path);
        g_caps.effectsAt = false;
        return 0;
    }
    return id != 0 ? id : 1;
}

bool SetUnitDrawn(std::uintptr_t unit, bool drawn) {
    const auto vtable = unit ? ReadOr<std::uintptr_t>(unit, 0) : 0;
    if (!g_caps.unitDraw || !vtable || ReadOr<std::uintptr_t>(vtable + re5::addr::kUnitVtableSetDraw, 0) != re5::addr::kFnUnitSetDraw) return false;
    if (!CallUnitSetDraw(unit, drawn)) {
        RM_LOGW("models: a unit's draw switch faulted; it is off");
        g_caps.unitDraw = false;
        return false;
    }
    return true;
}


QueuedShots ReadQueuedShots(std::uintptr_t owner) {
    QueuedShots out;
    const auto physics = g_caps.physicsShots ? PhysicsSystem() : 0;
    if (!physics) return out;
    const int count = ReadOr<std::int32_t>(physics + re5::off::kPhysicsShotCount, -1);
    const auto array = ReadOr<std::uintptr_t>(physics + re5::off::kPhysicsShots, 0);
    if (count < 0 || count > 4096 || (count > 0 && !array)) return out;
    out.count = count;
    for (int i = 0; owner && i < count; ++i) {
        const auto entry = ReadOr<std::uintptr_t>(array + static_cast<std::size_t>(i) * 4, 0);
        const auto gun = entry ? ReadOr<std::uintptr_t>(entry + re5::off::kPhysicsShotGun, 0) : 0;
        if (gun && ReadOr<std::uintptr_t>(gun + re5::off::kWeaponOwner, 0) == owner) ++out.fromOwner;
    }
    return out;
}

bool DropQueuedShots() {
    const auto physics = g_caps.physicsShots ? PhysicsSystem() : 0;
    if (!physics) return false;
    if (!CallPhysicsShotsClear(physics)) {
        RM_LOGW("physics: dropping the queued shots faulted; it is off");
        g_caps.physicsShots = false;
        return false;
    }
    return true;
}

bool StopEffect(std::uint32_t id) {
    if (!g_caps.effectStop || id == 0 || id == 1) return false;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kEffectManager, 0);
    if (!manager) return false;
    if (!CallEffectStop(manager, id)) {
        RM_LOGW("effects: stopping effect %u faulted; stopping is off", id);
        g_caps.effectStop = false;
        return false;
    }
    return true;
}

bool EffectInMemory(const char* path) {
    const std::uintptr_t list = EffectList(path, false);
    if (!list) return false;
    ReleaseResource(list);
    return true;
}

bool ReadCameraView(CameraView& out) {
    const auto views = ReadCameraViews();
    if (views.empty()) return false;
    out = views.front();
    return true;
}

std::vector<CameraView> ReadCameraViews() {
    std::vector<CameraView> views;
    const auto system = ReadOr<std::uintptr_t>(re5::addr::kSCameraInstance, 0);
    if (!system) return views;
    for (int i = 0; i < re5::off::kSCameraViewportCount; ++i) {
        const std::uintptr_t viewport = system + re5::off::kSCameraViewports + static_cast<std::size_t>(i) * re5::off::kViewportSize;
        const auto camera = ReadOr<std::uintptr_t>(viewport + re5::off::kViewportCamera, 0);
        if (ReadOr<std::uint8_t>(viewport + re5::off::kViewportActive, 0) == 0 || camera < 0x10000) continue;
        CameraView v;
        v.viewport = i;
        v.camera = camera;
        for (int k = 0; k < 3; ++k) {
            v.eye[k] = ReadOr<float>(camera + re5::off::kCameraEye + static_cast<std::size_t>(k) * 4, 0.0f);
            v.target[k] = ReadOr<float>(camera + re5::off::kCameraTarget + static_cast<std::size_t>(k) * 4, 0.0f);
            v.up[k] = ReadOr<float>(camera + re5::off::kCameraUp + static_cast<std::size_t>(k) * 4, 0.0f);
        }
        v.fov = gameplay::ViewDegrees(camera, ReadOr<float>(camera + re5::off::kCameraFov, 0.0f));
        v.aspect = ReadOr<float>(camera + re5::off::kCameraAspect, 0.0f);
        v.nearPlane = ReadOr<float>(camera + re5::off::kCameraNear, 0.0f);
        v.farPlane = ReadOr<float>(camera + re5::off::kCameraFar, 0.0f);
        for (int k = 0; k < 4; ++k) v.region[k] = ReadOr<std::int32_t>(viewport + re5::off::kViewportRegion + static_cast<std::size_t>(k) * 4, 0);
        if (!(v.fov > 1.0f && v.fov < 179.0f && v.aspect > 0.1f && v.aspect < 10.0f && v.nearPlane > 0.0f && v.farPlane > v.nearPlane)) continue;
        views.push_back(v);
    }
    return views;
}

std::vector<std::string> LoadedEffectLists() {
    std::vector<std::string> out;
    if (!g_caps.effects) return out;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    const auto type = ReadOr<std::uint32_t>(re5::addr::kDtiEffectList + re5::addr::kDtiTypeHash, 0);
    if (!manager || !type) return out;
    for (int i = 0; i < re5::addr::kResourceTableSlots; ++i) {
        const auto resource = ReadOr<std::uintptr_t>(manager + re5::addr::kResourceTable + static_cast<std::size_t>(i) * 4, 0);
        if (!resource || ReadOr<std::uint32_t>(resource + re5::addr::kResourceTypeHash, 0) != type) continue;
        std::string path = ReadCString(resource + re5::addr::kResourcePath, 64);
        if (path.rfind("effect\\efl\\", 0) == 0) out.push_back(std::move(path));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool EffectFileExists(const std::string& path) {
    wchar_t exe[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH) == 0) return false;
    std::filesystem::path file = std::filesystem::path(exe).parent_path() / "nativePC_MT" / (path + ".efl");
    std::error_code ec;
    return std::filesystem::is_regular_file(file, ec);
}

std::uintptr_t TextureResource(const char* path) {
    if (!g_caps.materialMaps || !path) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager) return 0;
    std::uintptr_t texture = 0;
    if (!CallResourceGetTyped(manager, re5::addr::kDtiTexture, path, kLookupOnly, texture)) return 0;
    if (!texture && !CallResourceGetTyped(manager, re5::addr::kDtiTexture, path, 1, texture)) return 0;
    if (texture && !IsKindOf(texture, re5::addr::kDtiTexture)) {
        ReleaseResource(texture);
        return 0;
    }
    return texture;
}

namespace {
using MaterialSetMapFn = void(__thiscall*)(std::uintptr_t material, std::uintptr_t texture);
bool CallMaterialSet(std::uintptr_t fn, std::uintptr_t material, std::uintptr_t texture) {
    __try {
        reinterpret_cast<MaterialSetMapFn>(fn)(material, texture);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}
}  // namespace

bool SetMaterialMaps(std::uintptr_t material, std::uintptr_t colour, std::uintptr_t normal) {
    if (!g_caps.materialMaps || !material) return false;
    const bool ok = CallMaterialSet(re5::addr::kFnMaterialSetColourMap, material, colour) &&
                    CallMaterialSet(re5::addr::kFnMaterialSetNormalMap, material, normal);
    if (!ok) {
        RM_LOGW("materials: a map setter faulted; material maps off");
        g_caps.materialMaps = false;
    }
    return ok;
}

void ReleaseResource(std::uintptr_t resource) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!g_caps.motions || !resource || !manager) return;
    if (!CallResourceRelease(manager, resource)) {
        RM_LOGW("motions: a resource release faulted; borrowed motions off");
        g_caps.motions = false;
    }
}

std::string ResourcePath(std::uintptr_t resource) { return resource ? ReadCString(resource + re5::addr::kResourcePath, 64) : std::string(); }

std::string MotionListPathAt(std::uintptr_t unit, int slot) {
    if (!unit || slot < 0 || slot >= re5::off::kMotionListSlots) return {};
    return ResourcePath(ReadOr<std::uintptr_t>(unit + re5::off::kMotionLists + static_cast<std::size_t>(slot) * 4, 0));
}

bool SetMotionListAt(std::uintptr_t unit, int slot, std::uintptr_t list) {
    if (!g_caps.motions || !unit || !list || slot < 0 || slot >= re5::off::kMotionListSlots) return false;
    if (!CallMotionListSet(unit, list, slot)) {
        RM_LOGW("motions: the motion list setter faulted; borrowed motions off");
        g_caps.motions = false;
        return false;
    }
    return ReadOr<std::uintptr_t>(unit + re5::off::kMotionLists + static_cast<std::size_t>(slot) * 4, 0) == list;
}

int BindMotionList(std::uintptr_t unit, std::uintptr_t list) {
    if (!g_caps.motions || !unit || !list) return -1;
    int freeSlot = -1;
    for (int slot = 0; slot < re5::off::kMotionListSlots; ++slot) {
        const auto held = ReadOr<std::uintptr_t>(unit + re5::off::kMotionLists + static_cast<std::size_t>(slot) * 4, 1);
        if (held == list) return slot;
        if (held == 0) freeSlot = slot;  // the highest free one
    }
    if (freeSlot < 0) return -1;
    if (!CallMotionListSet(unit, list, freeSlot)) {
        RM_LOGW("motions: the motion list setter faulted; borrowed motions off");
        g_caps.motions = false;
        return -1;
    }
    return ReadOr<std::uintptr_t>(unit + re5::off::kMotionLists + static_cast<std::size_t>(freeSlot) * 4, 0) == list ? freeSlot : -1;
}

std::optional<MotionFit> CheckMotion(std::uintptr_t unit, int slot, int index) {
    const std::uintptr_t motion = MotionRecord(unit, slot, index);
    if (!motion) return std::nullopt;
    const auto tracks = ReadOr<std::uintptr_t>(motion, 0);
    const int count = ReadOr<std::int32_t>(motion + 4, 0);
    const auto remap = ReadOr<std::uintptr_t>(unit + re5::off::kModelBoneToJoint, 0);
    const auto joints = ReadOr<std::uint32_t>(unit + re5::off::kModelJointCount, 0);
    if (!tracks || count <= 0 || count > 1024 || !remap) return std::nullopt;
    MotionFit fit;
    fit.frames = static_cast<float>(ReadOr<std::int32_t>(motion + 8, 0));
    for (int t = 0; t < count; ++t) {
        const std::uintptr_t track = tracks + static_cast<std::size_t>(t) * kTrackSize;
        if (ReadOr<std::uint8_t>(track + 1, 0xFF) > 2) continue;  // the root's, or unreadable
        const std::uint8_t bone = ReadOr<std::uint8_t>(track + 3, 0xFF);
        const std::uint8_t joint = ReadOr<std::uint8_t>(remap + bone, 0xFF);
        const bool reaches = joint != 0xFF && joint < joints;
        ++fit.tracks;
        fit.mapped += reaches ? 1 : 0;
        if (bone < kBodyBones) {
            ++fit.bodyTracks;
            fit.bodyMapped += reaches ? 1 : 0;
        }
    }
    return fit;
}

bool PlayMotion(std::uintptr_t unit, int slot, int index, float blendFrames, float speed, float startFrame) {
    if (!g_caps.motions || !MotionRecord(unit, slot, index) || ReadOr<std::uint32_t>(unit + re5::off::kMotionLayerCount, 0) == 0) {
        return false;
    }
    const unsigned id = static_cast<unsigned>(slot) << 8 | static_cast<unsigned>(index);
    if (!CallCharSetMotion(unit, id, blendFrames, speed, std::max(0.0f, startFrame))) {
        RM_LOGW("motions: the motion call faulted; borrowed motions off");
        g_caps.motions = false;
        return false;
    }
    return ReadOr<std::uint16_t>(unit + re5::off::kMotionLayer0Id, 0xFFFF) == id;
}

std::optional<BodyMotion> ReadBodyMotion(std::uintptr_t unit) {
    if (!unit || ReadOr<std::uint32_t>(unit + re5::off::kMotionLayerCount, 0) == 0) return std::nullopt;
    BodyMotion m;
    m.id = ReadOr<std::uint16_t>(unit + re5::off::kMotionLayer0Id, 0xFFFF);
    m.frame = ReadOr<float>(unit + re5::off::kMotionLayer0Frame, 0.0f);
    m.frames = ReadOr<float>(unit + re5::off::kMotionLayer0Frames, 0.0f);
    return m;
}

namespace {

using PlayerAddFn = std::uintptr_t(__thiscall*)(std::uintptr_t players, int slot, int character, int costume, int arg);
using ClassByIdFn = std::uintptr_t(__cdecl*)(std::uint32_t classId);
constexpr std::size_t kPlayerAreaStart = 0x23300;  // the add's entry table base (save + slot data + this)
constexpr std::size_t kPlayerAreaSize = 0x1600;    // entries, items, counts and the slots' extra blocks

bool CallPlayerAdd(std::uintptr_t players, int slot, int character, int costume, std::uintptr_t& out) {
    __try {
        out = reinterpret_cast<PlayerAddFn>(re5::addr::kFnPlayerAdd)(players, slot, character, costume, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

std::uintptr_t ClassById(std::uint32_t classId) {
    __try {
        return reinterpret_cast<ClassByIdFn>(re5::addr::kFnClassById)(classId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// The save's option block (its language, music and effects volumes), as 0x007A2F90 reads it: [kSaveData] + [+0x20] * 0x8C74.
std::uintptr_t SaveOptions() {
    const auto save = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    if (!save) return 0;
    const auto slot = ReadOr<std::int32_t>(save + re5::off::kSaveSlotIndex, -1);
    if (slot < 0 || slot > 7) return 0;
    return save + static_cast<std::size_t>(slot) * re5::off::kSaveLanguageStride;
}

std::uintptr_t PlayerAreaBase() {
    const auto save = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    if (!save) return 0;
    const auto slot = ReadOr<std::int32_t>(save + re5::off::kSaveSlot, -1);
    if (slot < 0 || slot > 7) return 0;
    return save + static_cast<std::size_t>(slot) * re5::off::kSaveSlotStride + kPlayerAreaStart;
}

}  // namespace

namespace {

using ItemUnitCreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t manager, std::uintptr_t dti, int arg);
using UnitAttachFn = void(__thiscall*)(std::uintptr_t unit, std::uintptr_t parent, int joint);
using UnitSetEulerFn = void(__thiscall*)(std::uintptr_t unit, const float* euler);
using GunFireFn = int(__thiscall*)(std::uintptr_t gun, const float* muzzle, const float* dir, int value, unsigned mode);
using UnitVoidFn = void(__thiscall*)(std::uintptr_t unit);
using UnitIntFn = void(__thiscall*)(std::uintptr_t unit, int value);
constexpr std::size_t kUnitOwner = 0xFDC;      // the boss's guns and their shots: who they belong to
constexpr std::size_t kVtableUnitAttach = 0x34;
constexpr std::size_t kVtableUnitEnable = 0x88;  // the boss calls it with 1 after the create
constexpr std::size_t kVtableUnitDelete = 0x30;
constexpr std::size_t kVtableGunFire = 0x1C0;
constexpr unsigned kGunFireMode = 3;           // the boss's ordinary shot (4: another aim mode)

std::uintptr_t VtableSlot(std::uintptr_t object, std::size_t slot) {
    const auto vtable = ReadOr<std::uintptr_t>(object, 0);
    return vtable ? ReadOr<std::uintptr_t>(vtable + slot, 0) : 0;
}

}  // namespace

std::uintptr_t CreateTwinGun() {
    if (!g_caps.twinGuns) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    if (!manager) return 0;
    std::uintptr_t gun = 0;
    __try {
        gun = reinterpret_cast<ItemUnitCreateFn>(re5::addr::kFnItemUnitCreate)(manager, re5::addr::kDtiWp76, 0);
        if (gun) {
            const auto enable = VtableSlot(gun, kVtableUnitEnable);
            if (enable) reinterpret_cast<UnitIntFn>(enable)(gun, 1);
            *reinterpret_cast<std::uint32_t*>(gun + 4) &= ~0x2000u;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RM_LOGW("twin guns: the create faulted; off");
        g_caps.twinGuns = false;
        return 0;
    }
    return gun;
}

bool AttachTwinGun(std::uintptr_t gun, std::uintptr_t parent, int joint, const float offset[3], const float euler[3]) {
    if (!g_caps.twinGuns || !gun || !parent || VtableSlot(gun, kVtableUnitAttach) != re5::addr::kFnUnitAttach) return false;
    __try {
        reinterpret_cast<UnitAttachFn>(re5::addr::kFnUnitAttach)(gun, parent, joint);
        *reinterpret_cast<std::uintptr_t*>(gun + kUnitOwner) = parent;
        for (int k = 0; k < 3; ++k) *reinterpret_cast<float*>(gun + re5::off::kUnitPosition + k * 4) = offset[k];
        reinterpret_cast<UnitSetEulerFn>(re5::addr::kFnUnitSetEuler)(gun, euler);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RM_LOGW("twin guns: the attach faulted; off");
        g_caps.twinGuns = false;
        return false;
    }
    return true;
}

void DetachTwinGun(std::uintptr_t gun) {
    // As the engine lets go of a parent that is going away (0x0060DAC7): the unit's own matrix update (0x0048ABAC) reads no parent then.
    if (!gun || VtableSlot(gun, kVtableUnitAttach) != re5::addr::kFnUnitAttach) return;
    SafeStore<std::uintptr_t>(gun + 0x18, 0);  // the unit's parent (kFnUnitAttach)
    SafeStore<std::uintptr_t>(gun + kUnitOwner, 0);
}

bool FireTwinGun(std::uintptr_t gun, const float muzzle[3], const float dir[3]) {
    if (!g_caps.twinGuns || !gun || VtableSlot(gun, kVtableGunFire) != re5::addr::kFnWp76Fire) return false;
    // As the boss fires hers (0x0093C2E0): the gun's own fire action (10, 1, 0, -1), then the shot.
    const auto change = VtableSlot(gun, re5::off::kVtableChangeAction);
    __try {
        if (change == re5::addr::kFnChangeAction) reinterpret_cast<ChangeActionFn>(change)(gun, 10, 1, 0, -1, 0);
        reinterpret_cast<GunFireFn>(re5::addr::kFnWp76Fire)(gun, muzzle, dir, 0, kGunFireMode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RM_LOGW("twin guns: the shot faulted; off");
        g_caps.twinGuns = false;
        return false;
    }
    return true;
}

namespace {
bool IsBlastGrenade(std::uintptr_t grenade) {
    return grenade != 0 && ReadOr<std::uintptr_t>(grenade, 0) == re5::addr::kVtableWp06 &&
           VtableSlot(grenade, kVtableGrenadeFlight) == re5::addr::kFnWp06Flight;
}
std::uintptr_t CreateItemUnit(std::uintptr_t manager, std::uintptr_t dti, bool& faulted) {
    __try {
        return reinterpret_cast<ItemUnitCreateFn>(re5::addr::kFnItemUnitCreate)(manager, dti, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        faulted = true;
        return 0;
    }
}
// As the boss's guns: taken off hold (+4 bit 0x2000), so it moves; not drawn (it is never seen before it goes off); at
// `pos`; its blast attacks off.
bool PlaceBlastGrenade(std::uintptr_t grenade, const float pos[3]) {
    __try {
        *reinterpret_cast<std::uint32_t*>(grenade + 4) &= ~0x2000u;
        for (int k = 0; k < 3; ++k) *reinterpret_cast<float*>(grenade + re5::off::kUnitPosition + k * 4) = pos[k];
        for (int k = 0; k < 4; ++k) *reinterpret_cast<std::int32_t*>(grenade + re5::off::kGrenadeAttackIds + k * 4) = -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}
}  // namespace

std::uintptr_t MakeBlastGrenade(const float pos[3]) {
    if (!g_caps.grenadeBlasts || !pos) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    if (!manager) return 0;
    bool faulted = false;
    const std::uintptr_t grenade = CreateItemUnit(manager, re5::addr::kDtiWp06, faulted);
    if (faulted) {
        RM_LOGW("grenade blasts: the create faulted; off");
        g_caps.grenadeBlasts = false;
        return 0;
    }
    if (!grenade) return 0;
    if (!IsBlastGrenade(grenade)) {
        RM_LOGW("grenade blasts: sItem's create gave a %s, not a hand grenade; off", ClassName(grenade).c_str());
        g_caps.grenadeBlasts = false;
        return 0;
    }
    if (!PlaceBlastGrenade(grenade, pos)) {
        RM_LOGW("grenade blasts: placing it faulted; off");
        g_caps.grenadeBlasts = false;
        return 0;
    }
    return grenade;
}

bool BlastGrenadeSoundReady(std::uintptr_t grenade) {
    return IsBlastGrenade(grenade) && ReadOr<std::uintptr_t>(grenade + re5::off::kGrenadeSoundRequest, 0) != 0;
}

bool SetOffBlastGrenade(std::uintptr_t grenade, std::uintptr_t owner) {
    if (!g_caps.grenadeBlasts || !IsBlastGrenade(grenade)) return false;
    const float end = ReadOr<float>(grenade + re5::off::kGrenadeFuseEnd, 0.0f);
    __try {
        // Its attacks again (its setup may have run after the create): it hurts nobody.
        for (int k = 0; k < 4; ++k) *reinterpret_cast<std::int32_t*>(grenade + re5::off::kGrenadeAttackIds + k * 4) = -1;
        *reinterpret_cast<std::uintptr_t*>(grenade + re5::off::kGrenadeOwner) = owner;
        *reinterpret_cast<float*>(grenade + re5::off::kGrenadeFuse) = std::isfinite(end) && end > 0.0f ? end : 1000.0f;
        *reinterpret_cast<std::uint8_t*>(grenade + re5::off::kGrenadeLive) = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RM_LOGW("grenade blasts: the set-off faulted; off");
        g_caps.grenadeBlasts = false;
        return false;
    }
    return true;
}

bool BlastGrenadeGoneOff(std::uintptr_t grenade) {
    return IsBlastGrenade(grenade) && ReadOr<std::uint8_t>(grenade + re5::off::kGrenadeGoneOff, 0) != 0;
}

bool BlastGrenadeThere(std::uintptr_t grenade) { return IsBlastGrenade(grenade); }

bool JointPosition(std::uintptr_t unit, int bone, float out[3]) {
    if (!g_caps.jointPosition || !unit || bone < 0 || !out) return false;
    using JointPositionFn = void(__thiscall*)(std::uintptr_t unit, float* out, int bone, const float* offset);
    alignas(16) static const float kNoOffset[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // the boss's (0x01249CF0)
    alignas(16) float at[4] = {};
    __try {
        reinterpret_cast<JointPositionFn>(re5::addr::kFnJointPosition)(unit, at, bone, kNoOffset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RM_LOGW("joint position faulted; off");
        g_caps.jointPosition = false;
        return false;
    }
    for (int k = 0; k < 3; ++k) {
        if (!(at[k] == at[k]) || at[k] < -1.0e7f || at[k] > 1.0e7f) return false;
        out[k] = at[k];
    }
    return true;
}

bool UnitWorldPosition(std::uintptr_t unit, float out[3]) {
    static const float kOrigin[3] = {0.0f, 0.0f, 0.0f};
    return UnitWorldPoint(unit, kOrigin, out);
}

bool UnitWorldPoint(std::uintptr_t unit, const float local[3], float out[3]) {
    if (!g_caps.jointPosition || !unit || !out || !local) return false;
    using JointPositionFn = void(__thiscall*)(std::uintptr_t unit, float* out, int bone, const float* offset);
    alignas(16) const float offset[4] = {local[0], local[1], local[2], 0.0f};
    alignas(16) float at[4] = {};
    __try {
        reinterpret_cast<JointPositionFn>(re5::addr::kFnJointPosition)(unit, at, -1, offset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;  // a unit without the matrix: the caller has its own way
    }
    for (int k = 0; k < 3; ++k) {
        if (!(at[k] == at[k]) || at[k] < -1.0e7f || at[k] > 1.0e7f) return false;
        out[k] = at[k];
    }
    return true;
}

bool DeleteUnit(std::uintptr_t unit) {
    const auto del = unit ? VtableSlot(unit, kVtableUnitDelete) : 0;
    if (!del) return false;
    __try {
        *reinterpret_cast<std::uint32_t*>(unit + 4) &= ~0x2000u;
        reinterpret_cast<UnitVoidFn>(del)(unit);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

namespace {
using ModelSetFn = void(__thiscall*)(std::uintptr_t unit, std::uintptr_t model);
using ModelSetLayersFn = void(__thiscall*)(std::uintptr_t unit, int count);
using ModelSetMotionFn = bool(__thiscall*)(std::uintptr_t unit, unsigned layer, unsigned id, float blend, float start, float speed,
                                            unsigned flags);
using PropNewFn = std::uintptr_t(__cdecl*)();
using UnitRegisterFn = bool(__thiscall*)(std::uintptr_t manager, int group, std::uintptr_t unit);
using UnitFlagFn = void(__thiscall*)(std::uintptr_t unit, int flag);
constexpr std::size_t kVtableModelSetKeep = 0x48;
constexpr std::size_t kVtableModelSet = 0x4C;
constexpr std::size_t kUnitParent = 0x18;  // an attached unit's parent (kFnUnitAttach), +0x1C its joint
constexpr std::size_t kModelJoints = 0x318;  // the joints, kJointSize each (count re5::off::kModelJointCount)
constexpr std::size_t kJointSize = 0x90;
constexpr std::size_t kJointLink = 0xC;      // a joint's constraint (applied by the matrix update 0x0058B340)
constexpr std::size_t kJointLinkSize = 0x30;  // a ConstraintJointToJoint

bool CallModelSet(std::uintptr_t unit, std::uintptr_t model) {
    __try {
        reinterpret_cast<ModelSetFn>(re5::addr::kFnModelSetKeep)(unit, model);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool CallModelSetMotion(std::uintptr_t unit, unsigned id, float blend, float speed, unsigned flags) {
    __try {
        reinterpret_cast<ModelSetMotionFn>(re5::addr::kFnModelSetMotion)(unit, 0, id, blend, 0.0f, speed, flags);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// The prop's making (CreateProp), faults caught: 0 and `made` the object if it got that far.
std::uintptr_t MakeProp(std::uintptr_t model, std::uintptr_t parent, int joint, std::uintptr_t& made) {
    __try {
        const std::uintptr_t obj = reinterpret_cast<PropNewFn>(re5::addr::kFnPropNew)();
        made = obj;
        if (!obj || *reinterpret_cast<std::uintptr_t*>(obj) != re5::addr::kVtableProp) return 0;
        reinterpret_cast<ModelSetLayersFn>(re5::addr::kFnModelSetLayers)(obj, 1);
        const auto manager = *reinterpret_cast<std::uintptr_t*>(re5::addr::kUnitManager);
        if (!manager || !reinterpret_cast<UnitRegisterFn>(re5::addr::kFnUnitRegister)(manager, re5::addr::kPropUnitGroup, obj)) return 0;
        reinterpret_cast<UnitFlagFn>(VtableSlot(obj, kVtableUnitEnable))(obj, 1);
        reinterpret_cast<ModelSetFn>(re5::addr::kFnModelSetKeep)(obj, model);
        for (int k = 0; k < 3; ++k) *reinterpret_cast<float*>(obj + re5::off::kUnitPosition + k * 4) = 0.0f;
        static const float kNoTurn[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        reinterpret_cast<UnitSetEulerFn>(re5::addr::kFnUnitSetEuler)(obj, kNoTurn);
        for (int k = 0; k < 3; ++k) {
            float& scale = *reinterpret_cast<float*>(obj + re5::off::kUnitScale + k * 4);
            if (!(scale > 0.01f)) scale = 1.0f;
        }
        if (parent) reinterpret_cast<UnitAttachFn>(re5::addr::kFnUnitAttach)(obj, parent, joint);
        return obj;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
}  // namespace

std::uintptr_t LoadedModel(const char* path) {
    if (!g_caps.models || !g_caps.motions || !path) return 0;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager) return 0;
    std::uintptr_t model = 0;
    if (!CallResourceGetTyped(manager, re5::addr::kDtiModel, path, kLookupOnly, model)) {
        RM_LOGW("models: the lookup of %s faulted", path);
        return 0;
    }
    if (model && !IsKindOf(model, re5::addr::kDtiModel)) {
        RM_LOGW("models: %s is a %s, not a model; not used", path, ClassName(model).c_str());
        ReleaseResource(model);
        return 0;
    }
    return model;
}

std::vector<std::string> ResourcesUnder(const std::string& prefix, std::size_t most) {
    std::vector<std::string> out;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager || prefix.empty()) return out;
    const std::size_t head = std::min<std::size_t>(prefix.size(), 63);
    for (int i = 0; i < re5::addr::kResourceTableSlots; ++i) {
        const auto resource = ReadOr<std::uintptr_t>(manager + re5::addr::kResourceTable + static_cast<std::size_t>(i) * 4, 0);
        if (!resource) continue;
        // Its first characters alone first: most of the table's thousands are not under the prefix.
        if (_strnicmp(ReadCString(resource + re5::addr::kResourcePath, head).c_str(), prefix.c_str(), head) != 0) continue;
        const std::string path = ReadCString(resource + re5::addr::kResourcePath, 64);
        if (path.size() < prefix.size() || _strnicmp(path.c_str(), prefix.c_str(), prefix.size()) != 0) continue;
        char line[112];
        std::snprintf(line, sizeof line, "%s (%08X)", path.c_str(), ReadOr<std::uint32_t>(resource + re5::addr::kResourceTypeHash, 0));
        out.emplace_back(line);
    }
    std::sort(out.begin(), out.end());
    if (out.size() > most) {
        const std::size_t more = out.size() - most;
        out.resize(most);
        out.push_back("and " + std::to_string(more) + " more");
    }
    return out;
}

std::vector<std::string> VoiceResources(std::size_t most) {
    // Static analysis 2026-12-18 (research/re5-engine-map.md "Archives: the first copy wins"): a resource's references at
    // +0x44, its flags at +0x48 (bit 7: made by an archive's load, 0x00448840), its state at +0x4C (bit 0 loaded); a sound
    // stream request (rSoundStreamRequest, 'STRQ') its lines at +0x84 (0x398 bytes each, the file at +4), their count +0x88.
    struct Kind {
        std::uint32_t hash;
        const char* name;
    };
    static constexpr Kind kKinds[] = {{0x7E33A16C, "pkg"},    {0x1BCC4966, "req"},  {0x4CA26828, "motion"},
                                      {0x07437CCE, "attr"},   {0x2D12E086, "data"}, {0x167DBBFF, "stream"}};
    std::vector<std::string> out;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager) return out;
    for (int i = 0; i < re5::addr::kResourceTableSlots; ++i) {
        const auto resource = ReadOr<std::uintptr_t>(manager + re5::addr::kResourceTable + static_cast<std::size_t>(i) * 4, 0);
        if (!resource) continue;
        static constexpr char kSe[] = "sound\\se\\pl\\se_pl", kEmo[] = "sound\\bgm\\emo_vo";
        const std::string head = ReadCString(resource + re5::addr::kResourcePath, sizeof kSe);
        if (_strnicmp(head.c_str(), kSe, sizeof kSe - 1) != 0 && _strnicmp(head.c_str(), kEmo, sizeof kEmo - 1) != 0) continue;
        const std::string path = ReadCString(resource + re5::addr::kResourcePath, 64);
        const auto type = ReadOr<std::uint32_t>(resource + re5::addr::kResourceTypeHash, 0);
        const char* kind = nullptr;
        for (const Kind& k : kKinds) kind = k.hash == type ? k.name : kind;
        char typeText[12];
        std::snprintf(typeText, sizeof typeText, "%08X", type);
        const auto flags = ReadOr<std::uint32_t>(resource + 0x48, 0);
        char line[200];
        std::snprintf(line, sizeof line, "%s %s %s state %X refs %d", path.c_str(), kind ? kind : typeText, (flags & 0x80) ? "arc" : "loose",
                      ReadOr<std::uint32_t>(resource + 0x4C, 0) & 0xFF, ReadOr<int>(resource + 0x44, 0));
        std::string text = line;
        if (type == 0x167DBBFF) {
            const auto lines = ReadOr<std::uintptr_t>(resource + 0x84, 0);
            const int count = ReadOr<int>(resource + 0x88, 0);
            if (lines && count > 0 && count < 4096) text += " (" + std::to_string(count) + " lines, the first " + ReadCString(lines + 4, 64) + ")";
        }
        out.push_back(std::move(text));
    }
    std::sort(out.begin(), out.end());
    if (out.size() > most) {
        const std::size_t more = out.size() - most;
        out.resize(most);
        out.push_back("and " + std::to_string(more) + " more");
    }
    return out;
}

std::uintptr_t ArchiveResource(const char* path, bool& loaded) {
    loaded = false;
    if (!g_caps.models || !g_caps.motions || !path) return 0;  // LoadedModel's and ReleaseResource's own checks
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kResourceManager, 0);
    if (!manager || ReadOr<std::uint32_t>(re5::addr::kDtiArchive + re5::addr::kDtiTypeHash, 0) != re5::addr::kArchiveTypeHash) return 0;
    std::uintptr_t archive = 0;
    if (!CallResourceGetTyped(manager, re5::addr::kDtiArchive, path, kLookupOnly, archive)) {
        RM_LOGW("models: the lookup of the archive %s faulted", path);
        return 0;
    }
    if (!archive) {
        if (!CallResourceGetTyped(manager, re5::addr::kDtiArchive, path, 0, archive)) {
            RM_LOGW("models: loading the archive %s faulted", path);
            return 0;
        }
        loaded = archive != 0;
    }
    if (archive && !IsKindOf(archive, re5::addr::kDtiArchive)) {
        RM_LOGW("models: %s is a %s, not an archive; not used", path, ClassName(archive).c_str());
        ReleaseResource(archive);
        return 0;
    }
    return archive;
}

std::uintptr_t HoldModel(std::uintptr_t unit) {
    const auto model = unit ? ReadOr<std::uintptr_t>(unit + re5::addr::kUnitModel, 0) : 0;
    if (!model) return 0;
    const std::string path = ReadCString(model + re5::addr::kResourcePath, 64);
    const std::uintptr_t held = path.empty() ? 0 : LoadedModel(path.c_str());
    if (held != model) {
        RM_LOGW("models: the unit's model %08X (%s) not found again by its path (%08X)", static_cast<unsigned>(model), path.c_str(),
                static_cast<unsigned>(held));
        ReleaseResource(held);
        return 0;
    }
    return held;
}

bool SetModel(std::uintptr_t unit, std::uintptr_t model) {
    if (!g_caps.models || !unit || !model || VtableSlot(unit, kVtableModelSetKeep) != re5::addr::kFnModelSetKeep ||
        VtableSlot(unit, kVtableModelSet) != re5::addr::kFnModelSet) {
        return false;
    }
    if (!CallModelSet(unit, model)) {
        RM_LOGW("models: the model set faulted; model swaps off");
        g_caps.models = false;
        return false;
    }
    return ReadOr<std::uintptr_t>(unit + re5::addr::kUnitModel, 0) == model;
}

std::uintptr_t CreateProp(std::uintptr_t model, std::uintptr_t parent, int joint) {
    if (!g_caps.models || !model || !parent) return 0;
    std::uintptr_t made = 0;
    const std::uintptr_t obj = MakeProp(model, parent, joint, made);
    if (!obj) {
        RM_LOGW("models: a bare model unit was not made (%08X, vtable %08X); bare model units off", static_cast<unsigned>(made),
                made ? static_cast<unsigned>(ReadOr<std::uintptr_t>(made, 0)) : 0u);
        g_caps.models = false;
        return 0;
    }
    return obj;
}

bool WorldPropMatches(std::uintptr_t prop, std::uintptr_t model) {
    return prop && model && ReadOr<std::uintptr_t>(prop, 0) == re5::addr::kVtableProp &&
           ReadOr<std::uintptr_t>(prop + kUnitParent, 1) == 0 &&
           ReadOr<std::uintptr_t>(prop + re5::addr::kUnitModel, 0) == model;
}

std::uintptr_t CreateWorldProp(std::uintptr_t model) {
    if (!g_caps.models || !model) return 0;
    std::uintptr_t made = 0;
    const auto unit = MakeProp(model, 0, -1, made);
    if (WorldPropMatches(unit, model)) return unit;
    if (unit) DeleteUnit(unit);
    return 0;
}

int LinkJoints(std::uintptr_t unit, std::uintptr_t parent, const JointLink* pairs, int count, void* links) {
    if (!g_caps.models || !unit || !parent || !pairs || !links || count <= 0) return 0;
    if (ReadOr<std::uintptr_t>(re5::addr::kVtableJointLink + 0x14, 0) != re5::addr::kFnJointLinkApply) return 0;
    const auto joints = ReadOr<std::uintptr_t>(unit + kModelJoints, 0);
    const auto map = ReadOr<std::uintptr_t>(unit + re5::off::kModelBoneToJoint, 0);
    const auto jointCount = ReadOr<std::uint32_t>(unit + re5::off::kModelJointCount, 0);
    if (!joints || !map) return 0;
    int linked = 0;
    for (int i = 0; i < count; ++i) {
        const auto index = ReadOr<std::uint8_t>(map + static_cast<std::uint8_t>(pairs[i].own), 0xFF);
        if (index == 0xFF || index >= jointCount) continue;
        auto* link = reinterpret_cast<std::uint32_t*>(static_cast<unsigned char*>(links) + static_cast<std::size_t>(i) * kJointLinkSize);
        std::memset(link, 0, kJointLinkSize);
        link[0] = static_cast<std::uint32_t>(re5::addr::kVtableJointLink);
        link[1] = static_cast<std::uint32_t>(parent);
        link[2] = static_cast<std::uint32_t>(pairs[i].parent);
        const std::uintptr_t joint = joints + static_cast<std::size_t>(index) * kJointSize;
        // As uEm8c's start sets each: its position zero, its turn none (x, y, z, w), the link.
        static const float kRest[8] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        if (!SafeWrite(joint + 0x20, kRest, 16) || !SafeWrite(joint + 0x40, kRest + 4, 12) ||
            !SafeStore<std::uintptr_t>(joint + kJointLink, reinterpret_cast<std::uintptr_t>(link))) {
            continue;
        }
        ++linked;
    }
    return linked;
}

void UnlinkJoints(std::uintptr_t unit, const void* links, int count) {
    const auto joints = unit ? ReadOr<std::uintptr_t>(unit + kModelJoints, 0) : 0;
    const auto jointCount = unit ? ReadOr<std::uint32_t>(unit + re5::off::kModelJointCount, 0) : 0;
    if (!joints || !links || jointCount > 1024) return;
    const auto lo = reinterpret_cast<std::uintptr_t>(links);
    const auto hi = lo + static_cast<std::size_t>(count) * kJointLinkSize;
    for (std::uint32_t j = 0; j < jointCount; ++j) {
        const std::uintptr_t joint = joints + static_cast<std::size_t>(j) * kJointSize;
        const auto link = ReadOr<std::uintptr_t>(joint + kJointLink, 0);
        if (link >= lo && link < hi) SafeStore<std::uintptr_t>(joint + kJointLink, 0);
    }
}

namespace {
// Where joint `number` of the unit's model is (0: no such joint).
std::uintptr_t ModelJointAt(std::uintptr_t unit, int number) {
    const auto joints = unit ? ReadOr<std::uintptr_t>(unit + kModelJoints, 0) : 0;
    const auto count = unit ? ReadOr<std::uint32_t>(unit + re5::off::kModelJointCount, 0) : 0;
    if (!joints || number < 0 || static_cast<std::uint32_t>(number) >= count || count > 256) return 0;
    return joints + static_cast<std::size_t>(number) * kJointSize;
}

std::optional<backgun::Joint> ReadModelJoint(std::uintptr_t unit, int number) {
    const std::uintptr_t at = ModelJointAt(unit, number);
    backgun::JointBytes raw{};
    if (!at || !SafeRead(at, raw)) return std::nullopt;
    return backgun::ReadJoint(raw);
}

// The two joints the player's back gun hangs on; none on Sheva's body (the game hangs hers on the chest's own joint).
backgun::Rig BackGunRig(std::uintptr_t player) {
    if (!player || ReadOr<std::uint8_t>(player + re5::off::kPlayerBody, 1) != 0) return {};
    const auto map = ReadOr<std::uintptr_t>(player + re5::off::kModelBoneToJoint, 0);
    const auto count = ReadOr<std::uint32_t>(player + re5::off::kModelJointCount, 0);
    if (!map || count == 0 || count > 256) return {};
    return backgun::FindRig(ReadOr<std::uint8_t>(map + backgun::kGunBone, backgun::kNone),
                            ReadOr<std::uint8_t>(map + backgun::kHolderBone, backgun::kNone), static_cast<int>(count),
                            [player](int number) { return ReadModelJoint(player, number).value_or(backgun::Joint{}); });
}
}  // namespace

std::uintptr_t JointTarget(std::uintptr_t unit, unsigned bone) {
    const auto map = ReadOr<std::uintptr_t>(unit + re5::off::kModelBoneToJoint, 0);
    if (!map || bone >= backgun::kBodyBones) return 0;
    const auto index = ReadOr<std::uint8_t>(map + bone, backgun::kNone);
    const auto joint = index != backgun::kNone ? ModelJointAt(unit, index) : 0;
    return joint ? joint + backgun::kJointAt : 0;
}

backgun::Kept KeepBackGun(std::uintptr_t player) {
    struct Joints {
        std::uintptr_t unit = 0;
        std::uintptr_t matrices = 0;
        std::optional<backgun::Joint> Read(int number) const { return ReadModelJoint(unit, number); }
        std::optional<std::array<float, 16>> Matrix(int number) const {
            std::array<float, 16> matrix{};
            if (!matrices || !SafeRead(matrices + static_cast<std::size_t>(number) * sizeof(matrix), matrix)) return std::nullopt;
            return matrix;
        }
        bool Flags(int number, std::uint8_t value) const {
            const std::uintptr_t at = ModelJointAt(unit, number);
            return at && SafeStore<std::uint8_t>(at + backgun::kJointFlags, value);
        }
        bool Put(int number, const std::array<float, 4>& turn, const float (&place)[3]) const {
            const std::uintptr_t at = ModelJointAt(unit, number);
            return at && SafeWrite(at + backgun::kJointTurn, turn.data(), sizeof(turn)) &&
                   SafeWrite(at + backgun::kJointAt, place, sizeof(place));
        }
    };
    const backgun::Rig rig = BackGunRig(player);
    if (!rig.Here()) return {};
    const auto model = ReadOr<std::uintptr_t>(player + re5::addr::kUnitModel, 0);
    return backgun::Keep(rig, Joints{player, model ? ReadOr<std::uintptr_t>(model + re5::off::kModelRestMatrices, 0) : 0});
}

bool ResendMercTimeUp(float countdown) {
    if (!SignatureOk("merc_end_send")) return false;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    if (!manager) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, float)>(re5::addr::kFnMercEndSend)(manager, 0, countdown);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

int PlayerInDeath(std::uintptr_t player) {
    if (!player || ReadOr<std::uintptr_t>(player, 0) < re5::kImageBase) return -1;
    __try {
        return reinterpret_cast<unsigned(__fastcall*)(std::uintptr_t)>(re5::addr::kFnPlayerInDeath)(player) & 0xFF ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool ShowCameraInViewports(std::uintptr_t camera) {
    const auto cameras = ReadOr<std::uintptr_t>(re5::addr::kSCameraInstance, 0);
    if (!g_caps.partnerCamera || !cameras || !camera || ReadOr<std::uintptr_t>(camera, 0) < re5::kImageBase) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, std::uintptr_t)>(re5::addr::kFnViewportsCamera)(cameras, camera);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool ResetDeathCamera() {
    const auto cameras = ReadOr<std::uintptr_t>(re5::addr::kSCameraInstance, 0);
    if (!g_caps.partnerCamera || !cameras) return false;
    __try {
        reinterpret_cast<void(__fastcall*)(std::uintptr_t)>(re5::addr::kFnDeathCameraReset)(cameras);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool RestoreDyingViews() {
    const auto cameras = ReadOr<std::uintptr_t>(re5::addr::kSCameraInstance, 0);
    if (!g_caps.dyingView || !cameras) return false;
    __try {
        reinterpret_cast<void(__fastcall*)(std::uintptr_t)>(re5::addr::kFnDyingViewRestore)(cameras);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_caps.dyingView = false;  // not asked again
        return false;
    }
    return true;
}

bool ShowCameraInViewport(int viewport, std::uintptr_t camera) {
    const auto cameras = ReadOr<std::uintptr_t>(re5::addr::kSCameraInstance, 0);
    if (!g_caps.viewCamera || !cameras || !camera || viewport < 0 || viewport >= re5::off::kSCameraViewportCount ||
        ReadOr<std::uintptr_t>(camera, 0) < re5::kImageBase)
        return false;
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, std::uintptr_t)>(re5::addr::kFnViewportCameraSet)(cameras, viewport, camera);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_caps.viewCamera = false;  // not asked again
        return false;
    }
    return true;
}

bool PropAttachedTo(std::uintptr_t prop, std::uintptr_t parent) {
    return prop && parent && ReadOr<std::uintptr_t>(prop, 0) == re5::addr::kVtableProp &&
           ReadOr<std::uintptr_t>(prop + kUnitParent, 0) == parent;
}

bool PlayLayerMotion(std::uintptr_t unit, int slot, int index, float blend, float speed, bool loop) {
    if (!g_caps.models || !MotionRecord(unit, slot, index) || ReadOr<std::uint32_t>(unit + re5::off::kMotionLayerCount, 0) == 0) {
        return false;
    }
    const unsigned id = static_cast<unsigned>(slot) << 8 | static_cast<unsigned>(index);
    if (!CallModelSetMotion(unit, id, blend, speed, loop ? 0u : kPlayOnce)) {
        RM_LOGW("models: a layer's motion call faulted; model swaps off");
        g_caps.models = false;
        return false;
    }
    return ReadOr<std::uint16_t>(unit + re5::off::kMotionLayer0Id, 0xFFFF) == id;
}

std::uintptr_t AddPlayer(int slot, int character, int costume) {
    if (!g_caps.partner || slot < 0 || slot > 3 || character < 0 || character > 0x20 || costume < 0 || costume > 0x10) return 0;
    const auto players = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
    if (!players || !PlayerAreaBase()) return 0;
    std::uintptr_t unit = 0;
    if (!CallPlayerAdd(players, slot, character, costume, unit)) {
        RM_LOGW("partner: the game's add-player faulted; partners off");
        g_caps.partner = false;
        return 0;
    }
    return unit;
}

std::vector<std::uint8_t> SavePlayerArea() {
    const std::uintptr_t base = PlayerAreaBase();
    std::vector<std::uint8_t> copy(kPlayerAreaSize);
    if (!base || !SafeCopy(copy.data(), base, copy.size())) return {};
    return copy;
}

bool RestorePlayerArea(const std::vector<std::uint8_t>& copy) {
    const std::uintptr_t base = PlayerAreaBase();
    return base && copy.size() == kPlayerAreaSize && SafeWrite(base, copy.data(), copy.size());
}

std::string PlayerClassName(int character, int costume) {
    const std::uint32_t id = (0x10000u | static_cast<std::uint32_t>(character & 0xFFFF)) << 8 | static_cast<std::uint32_t>(costume & 0xFF);
    const std::uintptr_t dti = ClassById(id);
    const auto name = dti ? ReadOr<std::uintptr_t>(dti + 4, 0) : 0;
    return name ? ReadCString(name, 64) : std::string();
}

std::vector<std::size_t> PositionCopies(std::uintptr_t unit) {
    std::vector<std::size_t> copies;
    if (!unit) return copies;
    const float x = ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f);
    const float y = ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f);
    const float z = ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f);
    // A unit not placed yet stands at the origin, and every run of zeros in it (null pointers,
    // counters) would pass for a copy of its position: writing them ended the game on a match's
    // first frame (Steel Docks, 1189 "copies", a coordinate read as a pointer). Wait until it is.
    constexpr float kUnplaced = 50.0f;  // engine units (half a metre) from the origin
    if (std::fabs(x) < kUnplaced && std::fabs(y) < kUnplaced && std::fabs(z) < kUnplaced) return copies;
    // None when there are implausibly many (2 to 12 seen).
    constexpr std::size_t kMaxCopies = 24;
    for (std::size_t off = 0; off < 0x4000; off += 4) {
        const float cx = ReadOr<float>(unit + off, 0.0f), cy = ReadOr<float>(unit + off + 4, 0.0f), cz = ReadOr<float>(unit + off + 8, 0.0f);
        if (std::fabs(cx - x) < 1.0f && std::fabs(cy - y) < 1.0f && std::fabs(cz - z) < 1.0f) {
            copies.push_back(off);
            off += 8;
        }
    }
    if (copies.size() > kMaxCopies) {
        RM_LOGW("warp: %zu places hold the unit's position %.0f %.0f %.0f, more than a unit has; not moved", copies.size(), x, y, z);
        copies.clear();
    }
    return copies;
}

int WritePositionCopies(std::uintptr_t unit, const std::vector<std::size_t>& copies, const float pos[3]) {
    if (!unit) return 0;
    for (const std::size_t off : copies) {
        for (int i = 0; i < 3; ++i) SafeStore(unit + off + static_cast<std::size_t>(i) * 4, pos[i]);
    }
    return static_cast<int>(copies.size());
}

int WarpUnit(std::uintptr_t unit, const float pos[3]) {
    // The copies first, then the writes.
    return WritePositionCopies(unit, PositionCopies(unit), pos);
}

bool SetHealth(std::uintptr_t character, int hp) {
    if (!ReadHp(character) || hp <= 0) {
        return false;
    }
    const auto value = static_cast<std::int16_t>(hp > 32767 ? 32767 : hp);
    return SafeStore(character + re5::off::kMaxHp, value) && SafeStore(character + re5::off::kHp, value);
}

PlayersSnapshot ReadPlayers() {
    PlayersSnapshot snap;
    if (!g_caps.players) {
        return snap;
    }
    const auto sp = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
    if (!sp) {
        return snap;
    }
    const auto count = ReadOr<std::uint32_t>(sp + re5::off::kSPlayerCount, 0);
    snap.count = count > 4 ? 4 : static_cast<int>(count);
    for (int i = 0; i < 4; ++i) {
        const auto object = ReadOr<std::uintptr_t>(sp + re5::off::kSPlayerList + i * 4, 0);
        if (!object || !IsKindOf(object, re5::addr::kDtiUPlayer)) {
            continue;
        }
        auto& info = snap.players[i];
        info.object = object;
        info.slot = i;
        info.number = ReadOr<std::uint8_t>(object + re5::off::kPlayerNumber, 0xFF);
        info.control = ReadOr<std::int32_t>(object + re5::off::kPlayerControl, -1);
        info.hp = ReadHp(object).value_or(CharacterHp{});
        info.className = ClassName(object);
    }
    // Hypothesis under test: control 0 marks the locally controlled player and
    // 2 the AI partner. Fall back to the first listed player.
    for (const auto& info : snap.players) {
        if (info.object && info.control == 0) {
            snap.localSlot = info.slot;
            break;
        }
    }
    if (snap.localSlot < 0) {
        for (const auto& info : snap.players) {
            if (info.object) {
                snap.localSlot = info.slot;
                break;
            }
        }
    }
    return snap;
}

namespace {
thread_local std::uintptr_t t_actingPlayer = 0;  // ActingPlayerScope
}  // namespace

ActingPlayerScope::ActingPlayerScope(std::uintptr_t unit) : previous_(t_actingPlayer) {
    if (unit) t_actingPlayer = unit;
}

ActingPlayerScope::~ActingPlayerScope() { t_actingPlayer = previous_; }

// The mod's online run in a match (SetRogueOnlineMatch): the tick of the last "on", 0 for off.
std::atomic<ULONGLONG> g_rogueOnlineMatchAt{0};
void SetRogueOnlineMatch(bool on) { g_rogueOnlineMatchAt.store(on ? GetTickCount64() : 0, std::memory_order_relaxed); }
bool RogueOnlineMatch() {
    const ULONGLONG at = g_rogueOnlineMatchAt.load(std::memory_order_relaxed);
    return at != 0 && GetTickCount64() - at <= 1500;
}

const std::array<std::uintptr_t, 4>& HumanPlayers();

std::uintptr_t GameD3dDevice() {
    if (!g_caps.renderDevice) return 0;
    const auto render = ReadOr<std::uintptr_t>(re5::addr::kRenderInstance, 0);
    return render ? ReadOr<std::uintptr_t>(render + re5::off::kRenderDevice, 0) : 0;
}

std::uintptr_t LocalPlayer() {
    if (t_actingPlayer) return t_actingPlayer;
    // The first human player (the cached scan, M10), else ReadPlayers' pick (the first listed).
    for (const std::uintptr_t human : HumanPlayers()) {
        if (human) return human;
    }
    const auto snap = ReadPlayers();
    return snap.localSlot >= 0 ? snap.players[snap.localSlot].object : 0;
}

// The human players by sPlayer slot (control 0), read at most once every 2 ms on a thread: the
// co-op turns ask for them many times a tick (ReadPlayers also reads names and health).
const std::array<std::uintptr_t, 4>& HumanPlayers() {
    thread_local std::array<std::uintptr_t, 4> humans{};
    thread_local LARGE_INTEGER readAt{};
    static const LONGLONG window = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f.QuadPart / 500;  // 2 ms
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (readAt.QuadPart != 0 && now.QuadPart - readAt.QuadPart < window) return humans;
    readAt = now;
    humans.fill(0);
    if (!g_caps.players) return humans;
    const auto sp = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
    if (!sp) return humans;
    for (int i = 0; i < 4; ++i) {
        const auto object = ReadOr<std::uintptr_t>(sp + re5::off::kSPlayerList + i * 4, 0);
        if (!object || ReadOr<std::int32_t>(object + re5::off::kPlayerControl, -1) != 0) continue;
        if (!IsKindOf(object, re5::addr::kDtiUPlayer)) continue;
        humans[static_cast<std::size_t>(i)] = object;
    }
    return humans;
}

int HumanPlayerSlot(std::uintptr_t unit) {
    if (!unit) return -1;
    const auto& humans = HumanPlayers();
    for (int i = 0; i < 4; ++i) {
        if (humans[static_cast<std::size_t>(i)] == unit) return i;
    }
    return -1;
}

std::uintptr_t HumanPlayerInSlot(int slot) {
    if (slot < 0 || slot >= 4) return 0;
    return HumanPlayers()[static_cast<std::size_t>(slot)];
}

EnemiesSnapshot ReadEnemies() {
    EnemiesSnapshot snap;
    if (!g_caps.enemies) {
        return snap;
    }
    const auto se = ReadOr<std::uintptr_t>(re5::addr::kSEnemyInstance, 0);
    if (!se) {
        return snap;
    }
    const auto count = ReadOr<std::uint32_t>(se + re5::off::kSEnemyCount, 0);
    const auto array = ReadOr<std::uintptr_t>(se + re5::off::kSEnemyArray, 0);
    if (!array || count > 512) {
        return snap;
    }
    snap.listed = static_cast<int>(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto enemy = ReadOr<std::uintptr_t>(array + i * 4, 0);
        if (!enemy || !IsKindOf(enemy, re5::addr::kDtiUEnemy)) {
            continue;
        }
        const auto hp = ReadHp(enemy);
        if (hp && hp->hp > 0) {
            ++snap.alive;
        }
    }
    return snap;
}

std::vector<EnemyState> ReadEnemyStates() {
    std::vector<EnemyState> out;
    if (!g_caps.enemies) return out;
    const auto se = ReadOr<std::uintptr_t>(re5::addr::kSEnemyInstance, 0);
    if (!se) return out;
    const auto count = ReadOr<std::uint32_t>(se + re5::off::kSEnemyCount, 0);
    const auto array = ReadOr<std::uintptr_t>(se + re5::off::kSEnemyArray, 0);
    if (!array || count > 512) return out;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto enemy = ReadOr<std::uintptr_t>(array + i * 4, 0);
        if (!enemy || !IsKindOf(enemy, re5::addr::kDtiUEnemy)) continue;
        const auto hp = ReadHp(enemy);
        if (hp) out.push_back(EnemyState{enemy, hp->hp, hp->max});
    }
    return out;
}

std::optional<GameWork> ReadGameWork() {
    if (!g_caps.gameWork) {
        return std::nullopt;
    }
    GameWork work;
    work.object = GameWorkObject();
    if (!work.object) {
        return std::nullopt;
    }
    work.mode = ReadOr<std::int32_t>(work.object + re5::off::kGameMode, -1);
    work.mercMode = ReadOr<std::int32_t>(work.object + re5::off::kGameWorkMercMode, -1);
    work.stage = ReadOr<std::int32_t>(work.object + re5::off::kGameStage, -1);
    work.mercTimer = ReadOr<float>(work.object + re5::off::kMercTimer, 0.0f);
    work.mercScore = ReadOr<std::int32_t>(work.object + re5::off::kMercScore, 0);
    work.mercKills = ReadOr<std::int32_t>(work.object + re5::off::kMercKills, 0);
    return work;
}

bool WriteMercTimer(float seconds) {
    const auto object = g_caps.gameWork ? GameWorkObject() : 0;
    return object && SafeStore(object + re5::off::kMercTimer, seconds);
}

std::uintptr_t HitAttacker(std::uintptr_t hit) {
    if (!g_caps.hitAttacker || !hit) {
        return 0;
    }
    using Fn = std::uintptr_t(__thiscall*)(std::uintptr_t);
    __try {
        return reinterpret_cast<Fn>(re5::addr::kFnHitGetAttacker)(hit);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

HitPart ReadHitPart(std::uintptr_t unit, std::uintptr_t hit) {
    HitPart out;
    std::uint8_t region = 0;
    if (!unit || !hit || !SafeRead(hit + re5::off::kHitRegion, region)) return out;
    out.region = region;
    if (region >= re5::off::kRegionPartsFrom) return out;  // a part's own region: its own table
    const std::uintptr_t table = unit + re5::off::kEnemyPartTable;
    std::int32_t count = 0;
    std::uintptr_t kinds = 0;
    if (!SafeRead(table + re5::off::kPartTableCount, count) || !SafeRead(table + re5::off::kPartTableKinds, kinds)) return out;
    if (region >= count || kinds == 0 || count <= 0 || count > 0x3C) {
        if (region >= count && count > 0 && count <= 0x3C) out.kind = 0;  // past the table: the game's own answer, 0
        return out;
    }
    std::int32_t kind = 0;
    if (SafeRead(kinds + static_cast<std::uintptr_t>(region) * 4u, kind)) out.kind = kind;
    return out;
}

std::string CharacterIdForClass(const std::string& className) {
    // Costume variants are subclasses (e.g. uPl00ChrisNormal), so match on the
    // uPlNN number prefix.
    static constexpr struct {
        const char* prefix;
        const char* id;
    } kMap[] = {
        {"uPl00", "chris"}, {"uPl01", "sheva"},   {"uPl02", "jill"},    {"uPl03", "wesker"}, {"uPl04", "josh"},
        {"uPl05", "excella"}, {"uPl06", "barry"}, {"uPl07", "rebecca"}, {"uPl86", "irving"},
    };
    for (const auto& entry : kMap) {
        if (className.rfind(entry.prefix, 0) == 0) {
            return entry.id;
        }
    }
    return {};
}

namespace {
using SteamFriendsFn = std::uintptr_t(__cdecl*)();
using PersonaNameFn = void(__cdecl*)(char* buffer, int size);

bool CallPersonaName(char* buffer, int size) {
    __try {
        const auto friendsOf = *reinterpret_cast<SteamFriendsFn*>(re5::addr::kSteamFriendsImport);
        if (friendsOf == nullptr || friendsOf() == 0) return false;  // no Steam: its interface is null
        reinterpret_cast<PersonaNameFn>(re5::addr::kFnSteamPersonaName)(buffer, size);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}
}  // namespace

int OptionsMusicVolume() {
    const std::uintptr_t options = SaveOptions();
    if (!options) return -1;
    const auto v = ReadOr<std::int32_t>(options + re5::off::kSaveMusicVolume, -1);
    return v >= 0 && v <= 100 ? v : -1;
}

int OptionsEffectsVolume() {
    const std::uintptr_t options = SaveOptions();
    if (!options) return -1;
    const auto v = ReadOr<std::int32_t>(options + re5::off::kSaveEffectsVolume, -1);
    return v >= 0 && v <= 100 ? v : -1;
}

namespace {
// Each kind's place in the sound manager and sSound (re5_layout.h), by SoundKind.
struct SoundKindPlace {
    const char* name;
    std::size_t scale, fade, master;
    bool music;  // the music option (else the effects option)
};
constexpr SoundKindPlace kSoundKindPlaces[] = {
    {"effects", re5::off::kSoundSeScale, re5::off::kSoundSeFade, re5::off::kSSoundSeMaster, false},
    {"music", re5::off::kSoundBgmScale, re5::off::kSoundBgmFade, re5::off::kSSoundBgmMaster, true},
    {"ambience", re5::off::kSoundEnvScale, re5::off::kSoundEnvFade, re5::off::kSSoundEnvMaster, false},
    {"voices", re5::off::kSoundVoiceScale, re5::off::kSoundVoiceFade, re5::off::kSSoundVoiceMaster, false},
    {"menu sounds", re5::off::kSoundSystemScale, re5::off::kSoundSystemFade, re5::off::kSSoundSystemMaster, false},
};
}  // namespace

bool SetSoundScale(SoundKind kind, float scale, bool now) {
    const auto k = static_cast<std::size_t>(kind);
    if (k >= std::size(kSoundKindPlaces)) return false;
    const SoundKindPlace& place = kSoundKindPlaces[k];
    bool& cap = place.music ? g_caps.musicVolume : g_caps.soundKinds;
    if (!cap) return false;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kSoundManager, 0);
    if (!manager || ReadOr<std::uintptr_t>(manager, 0) != 0x00F602A0) return false;  // not made yet (its vtable, re5_layout.h)
    scale = std::clamp(scale, 0.0f, 1.0f);
    if (ReadOr<float>(manager + place.scale, -1.0f) == scale && !now) return true;
    if (!SafeStore<float>(manager + place.scale, scale)) {
        RM_LOGW("sound volume: the sound manager's %s scale could not be written; the SOUND tab leaves the game's sounds as they are",
                place.name);
        cap = false;
        return false;
    }
    if (!now) return true;
    // sSound's master at once, as the manager's next update sets it (0x007A2F90): a frame of the old level at most, and the
    // same level if that update is not running under a screen. The fade is the game's (0 in the background, re5_layout.h).
    const int option = place.music ? OptionsMusicVolume() : OptionsEffectsVolume();
    const auto fade = ReadOr<float>(manager + place.fade, -1.0f);
    const auto sound = ReadOr<std::uintptr_t>(re5::addr::kSSound, 0);
    if (option >= 0 && fade >= 0.0f && fade <= 1.0f && sound) {
        const float level = static_cast<float>(option) * 0.01f * scale * fade * 127.0f;
        const auto master = static_cast<std::int32_t>(std::clamp(level, 0.0f, 127.0f));  // truncated, as the game's
        SafeStore<std::int32_t>(sound + place.master, master);
    }
    return true;
}

bool SetMusicScale(float scale) { return SetSoundScale(SoundKind::Music, scale, true); }

int AimInversion() {
    const auto options = SaveOptions();
    return options && g_caps.gameplayAim ? ReadOr<int>(options + re5::off::kSaveAimReverse, 0) : 0;
}

bool ReadGameKeys(std::array<std::vector<int>, 40>& out) {
    for (auto& codes : out) codes.clear();
    if (!g_caps.gameKeys) return false;
    const std::uintptr_t options = SaveOptions();
    if (!options) return false;
    static_assert(re5::off::kSaveKeyCount == 40, "40 key slots");
    for (int s = 0; s < re5::off::kSaveKeyCount; ++s) {
        const auto index = ReadOr<std::int32_t>(options + re5::off::kSaveKeys + 4u * static_cast<std::size_t>(s), 0);
        if (index <= 0 || index >= re5::off::kKeyIndexCount) continue;  // none, or a value the save's load let through
        const auto code = ReadOr<std::uint32_t>(re5::addr::kKeyIndexCodes + 4u * static_cast<std::size_t>(index), 0);
        auto& codes = out[static_cast<std::size_t>(s)];
        if (index >= 98) {
            if (code <= 2) codes.push_back(0x100 + static_cast<int>(code));  // left, right, middle (the wheel's turns: none of the mod's)
            continue;
        }
        for (int p = 0; p < re5::off::kKeyboardVkPairCount; ++p) {
            const auto vk = ReadOr<std::uint8_t>(re5::addr::kKeyboardVkPairs + 2u * static_cast<std::size_t>(p), 0);
            const auto dik = ReadOr<std::uint8_t>(re5::addr::kKeyboardVkPairs + 2u * static_cast<std::size_t>(p) + 1u, 0);
            if (vk != 0 && vk == code && dik != 0) codes.push_back(dik);
        }
    }
    return true;
}

std::string SteamPersonaName() {
    if (!BytesMatch(re5::addr::kFnSteamPersonaName, re5::addr::kSteamPersonaNameBytes)) return {};
    char buffer[128] = {};
    if (!CallPersonaName(buffer, static_cast<int>(sizeof(buffer)))) return {};
    buffer[sizeof(buffer) - 1] = 0;
    return buffer;
}

}  // namespace rmre5::engine
