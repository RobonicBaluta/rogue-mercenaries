#include "settings.h"

#include <windows.h>

#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>

#include "nlohmann/json.hpp"
#include "own_hud.h"
#include "test_checks.h"

namespace rmre5 {

namespace {

// "kind or element" -> path entries of `json[key]` into `into` ("" removes one).
void MergeLooks(const nlohmann::json& json, const char* key, std::map<std::string, std::string>& into) {
    if (!json.contains(key) || !json[key].is_object()) return;
    for (const auto& [name, path] : json[key].items()) {
        if (!path.is_string()) continue;
        if (path.get<std::string>().empty()) {
            into.erase(name);
        } else {
            into[name] = path.get<std::string>();
        }
    }
}

Settings LoadAdapterSettings(const Paths& paths, std::string* error);

// DRONE FLIGHT's and DRONE PAD's saved names (drone_flight.h FlightKey, LayoutKey); another: as it was.
constexpr const char* kDroneFlightKeys[] = {"level", "angle", "acro"};
constexpr const char* kDronePadKeys[] = {"trigger", "radio"};
template <std::size_t N>
int IndexOfKey(const char* const (&keys)[N], const std::string& key, int fallback) {
    for (std::size_t i = 0; i < N; ++i) {
        if (key == keys[i]) return static_cast<int>(i);
    }
    return fallback;
}
int DroneFlightFromKey(const std::string& key, int fallback) { return IndexOfKey(kDroneFlightKeys, key, fallback); }
int DronePadFromKey(const std::string& key, int fallback) { return IndexOfKey(kDronePadKeys, key, fallback); }
const char* DroneFlightKey(int i) { return kDroneFlightKeys[std::clamp(i, 0, 2)]; }
const char* DronePadKey(int i) { return kDronePadKeys[std::clamp(i, 0, 1)]; }

}  // namespace

Settings LoadSettings(const Paths& paths, std::string* error) {
    Settings settings = LoadAdapterSettings(paths, error);
    {
        std::ifstream in(paths.dataDir / L"menu_settings.json");
        if (in) {
            try {
                const auto json = nlohmann::json::parse(in);
                settings.sniperNormalAim = json.value("sniper_normal_aim", settings.sniperNormalAim);
                gameplay::Load(json, settings.gameplay);
                aim::Load(json, settings.aiming);
                settings.musicRotation = json.value("music_rotation", settings.musicRotation);
                settings.music = json.value("music", settings.music);
                if (const auto on = json.find("music_on"); on != json.end() && on->is_array()) {
                    settings.musicOn.clear();
                    for (const auto& id : *on) {
                        if (id.is_string() && !id.get<std::string>().empty()) settings.musicOn.push_back(id.get<std::string>());
                    }
                    settings.musicOnSaved = true;
                }
                if (const auto offered = json.find("music_offered"); offered != json.end() && offered->is_array()) {
                    for (const auto& id : *offered) {
                        if (id.is_string() && !id.get<std::string>().empty()) settings.musicOffered.push_back(id.get<std::string>());
                    }
                }
                settings.emLimitsTold = json.value("em_limits_told", settings.emLimitsTold);  // the EM version a run's note told about
                settings.qolLimitsTold = json.value("qol_limits_told", settings.qolLimitsTold);  // and QOL Fixes' (version, switches)
                settings.splitMenuTextSize = std::clamp(json.value("split_menu_text_size", settings.splitMenuTextSize), 0, 2);
                settings.hudLook = ownhud::LookFromKey(json.value("hud", std::string()), settings.hudLook);
                // Not there (a file from 0.3.9h or before): what MENU TEXT was, which sized the fight too.
                settings.hudSize = ownhud::ClampSize(json.value("hud_size", settings.splitMenuTextSize));
                // Not there (a file from 0.3.6c or before): MENUS ONLY, the default (the workshop "Top Right Text").
                settings.topRightText = toprighttext::FromKey(json.value("top_right_text", std::string()), settings.topRightText);
                // Test builds (the Online: What's Next workshop, T1 and T3): ONLINE CO-OP's TEST BUILD row, MOD SETTINGS' SEND LOGS.
                settings.testBuildOnline = json.value("test_build_online", settings.testBuildOnline);
                settings.sendLogsAuto = json.value("send_logs", std::string("auto")) != "off";
                settings.testGuide = json.value("test_guide", settings.testGuide);  // MOD SETTINGS' TEST GUIDE (T5 "ingame")
                if (const std::string d = json.value("discord_lobbies", std::string("ask")); d == "name" || d == "anon" || d == "off")
                    settings.discordLobbies = d;  // MOD SETTINGS' DISCORD LOBBIES (F1 "post"); anything else: ask
                // The last online partner (better join): a Steam id of digits alone, and a name the menus can show.
                if (const auto last = json.find("last_partner"); last != json.end() && last->is_object()) {
                    const auto id = last->find("id"), name = last->find("name");
                    const std::string digits = id != last->end() && id->is_string() ? id->get<std::string>() : std::string();
                    if (!digits.empty() && digits.size() <= 20 && digits.find_first_not_of("0123456789") == std::string::npos) {
                        settings.lastPartner = digits;
                        if (name != last->end() && name->is_string() && name->get<std::string>().size() <= 64)
                            settings.lastPartnerName = name->get<std::string>();  // whole or not at all: never cut inside a character
                    }
                }
                if (const std::string o = json.value("online_logs", std::string("ask")); o == "always" || o == "off")
                    settings.onlineLogs = o;  // MOD SETTINGS' ONLINE LOGS (P1 "ask", public builds); anything else: ask
                settings.hitShake = json.value("hit_shake", settings.hitShake);     // MOD SETTINGS' HIT SHAKE
                // MOD SETTINGS > KEYS' DRONE FLIGHT and DRONE PAD; not there (a file from 0.4.0 or before): LEVEL, TRIGGER.
                settings.droneFlight = DroneFlightFromKey(json.value("drone_flight", std::string()), settings.droneFlight);
                settings.dronePad = DronePadFromKey(json.value("drone_pad", std::string()), settings.dronePad);
                // The voices (rm/voices.h): the SHOP's VOICES picks and MOD SETTINGS' VOICES volumes.
                settings.voiceMerchant = json.value("voice_merchant", settings.voiceMerchant);
                settings.voiceAnnouncer = json.value("voice_announcer", settings.voiceAnnouncer);
                settings.voiceMerchantVolume = std::clamp(json.value("voice_merchant_volume", settings.voiceMerchantVolume), 0, 10);
                settings.voiceAnnouncerVolume = std::clamp(json.value("voice_announcer_volume", settings.voiceAnnouncerVolume), 0, 10);
                // MOD SETTINGS' HOURGLASS SIGNS; not there (a file from 0.3.9f or before): AFTER FIGHTS, the default.
                settings.hourglassSigns = hgsigns::FromKey(json.value("hourglass_signs", std::string()), settings.hourglassSigns);
                // MOD SETTINGS' GUNS GO TO; not there (a file from 0.3.9i or before): AUTO, the default.
                settings.gunsGoTo = guncells::FromKey(json.value("guns_go_to", std::string()), settings.gunsGoTo);
                // MOD SETTINGS' SOUND rows (rm/sound_mix.h); not there (a file from 0.3.9l or before): the defaults.
                for (const rm::soundmix::Field& f : rm::soundmix::kFields) {
                    int& level = settings.sound.*(f.level);
                    const auto it = json.find(std::string(f.key));
                    if (it != json.end() && it->is_number_integer()) level = rm::soundmix::Clamp(it->get<int>());
                }
                // MOD SETTINGS' KEYS (rm/key_binds.h): the keys and combos changed there, over adapter.json's.
                rm::keybinds::Keys keys = KeysOf(settings);
                if (const auto k = json.find("keys"); k != json.end() && k->is_object()) {
                    for (const auto& [id, code] : k->items()) {
                        const auto bind = rm::keybinds::FromId(id);
                        if (!bind || !code.is_number_integer() || !rm::keybinds::Pickable(code.get<int>())) continue;
                        keys.key[static_cast<std::size_t>(*bind)] = code.get<int>();
                        settings.keysFromMenu |= 1u << static_cast<unsigned>(*bind);
                    }
                }
                if (const auto p = json.find("pads"); p != json.end() && p->is_object()) {
                    for (const auto& [id, button] : p->items()) {
                        const auto bind = rm::keybinds::FromId(id);
                        if (!bind || rm::keybinds::PadFixed(*bind) || !button.is_string()) continue;
                        const std::string b = button.get<std::string>();
                        if (std::find(rm::keybinds::kPadButtons.begin(), rm::keybinds::kPadButtons.end(), b) == rm::keybinds::kPadButtons.end()) continue;
                        keys.pad[static_cast<std::size_t>(*bind)] = b;
                        settings.padsFromMenu |= 1u << static_cast<unsigned>(*bind);
                    }
                }
                SetKeys(settings, keys);
            } catch (const std::exception&) {
                // A broken per-user file leaves adapter.json's values and defaults in place.
            }
        }
    }
    // T1 "beta": the host's online bosses and champion fights, adapter.json's own value or a test build's TEST BUILD row
    // (test_checks.h). More enemy types are adapter.json's alone (on unless it says false).
    settings.onlineBosses = testbuild::Bosses(settings.onlineBossesConfig, settings.TestBuild(), settings.testBuildOnline);
    std::ifstream in(paths.dataDir / L"element_looks.json");
    if (in) {
        try {
            const auto json = nlohmann::json::parse(in);
            MergeLooks(json, "element_effects", settings.elementEffects);
            MergeLooks(json, "flame_streams", settings.flameStreams);
        } catch (const std::exception&) {
            // A broken file: the defaults and adapter.json's looks.
        }
    }
    return settings;
}

bool SaveElementLook(const Paths& paths, const std::vector<std::string>& kinds, const std::string& streamElement,
                     const std::string& path) {
    const auto file = paths.dataDir / L"element_looks.json";
    nlohmann::json json = nlohmann::json::object();
    {
        std::ifstream in(file);
        if (in) {
            try {
                json = nlohmann::json::parse(in);
            } catch (const std::exception&) {
                json = nlohmann::json::object();
            }
        }
    }
    if (!json.is_object()) json = nlohmann::json::object();
    for (const std::string& kind : kinds) json["element_effects"][kind] = path;
    if (!streamElement.empty()) json["flame_streams"][streamElement] = path;
    std::error_code ec;
    std::filesystem::create_directories(paths.dataDir, ec);
    std::ofstream out(file, std::ios::trunc);
    if (!out) return false;
    out << json.dump(2) << "\n";
    return static_cast<bool>(out);
}

bool SaveMenuSettings(const Paths& paths, const Settings& settings) {
    std::error_code ec;
    std::filesystem::create_directories(paths.dataDir, ec);
    if (ec) return false;
    // A failed reset or undo must leave the last good settings file readable.
    static std::mutex writing;
    std::lock_guard lock(writing);
    const auto file = paths.dataDir / L"menu_settings.json";
    const auto temp = paths.dataDir / L"menu_settings.json.tmp";
    std::ofstream out(temp, std::ios::trunc);
    if (!out) return false;
    nlohmann::json json = {
        {"sniper_normal_aim", settings.sniperNormalAim},
        {"split_menu_text_size", std::clamp(settings.splitMenuTextSize, 0, 2)},
        {"hud", ownhud::LookKey(settings.hudLook)},            // MOD SETTINGS' HUD: "rogue" or "re5"
        {"hud_size", ownhud::ClampSize(settings.hudSize)},     // MOD SETTINGS' HUD SIZE
        {"music_rotation", settings.musicRotation},  // older builds read this one
        {"music", settings.music},
        {"top_right_text", toprighttext::Key(settings.topRightText)},
        {"test_build_online", settings.testBuildOnline},  // ONLINE CO-OP's TEST BUILD (test builds)
        {"send_logs", settings.sendLogsAuto ? "auto" : "off"},  // MOD SETTINGS' SEND LOGS (test builds)
        {"test_guide", settings.testGuide},  // MOD SETTINGS' TEST GUIDE (test builds)
        {"discord_lobbies", settings.discordLobbies},  // MOD SETTINGS' DISCORD LOBBIES (F1 "post")
        {"online_logs", settings.onlineLogs},  // MOD SETTINGS' ONLINE LOGS (P1 "ask", public builds)
        {"hit_shake", settings.hitShake},    // MOD SETTINGS' HIT SHAKE (his Uroboros form's big hits)
        {"drone_flight", DroneFlightKey(settings.droneFlight)},  // MOD SETTINGS > KEYS' DRONE FLIGHT
        {"drone_pad", DronePadKey(settings.dronePad)},           // and DRONE PAD
        {"hourglass_signs", hgsigns::Key(settings.hourglassSigns)},  // MOD SETTINGS' HOURGLASS SIGNS
        {"guns_go_to", guncells::Key(settings.gunsGoTo)},  // MOD SETTINGS' GUNS GO TO
        {"voice_merchant", settings.voiceMerchant},      // the SHOP's VOICES tab (rm/voices.h)
        {"voice_announcer", settings.voiceAnnouncer},
        {"voice_merchant_volume", std::clamp(settings.voiceMerchantVolume, 0, 10)},  // MOD SETTINGS' VOICES
        {"voice_announcer_volume", std::clamp(settings.voiceAnnouncerVolume, 0, 10)},
    };
    if (!settings.lastPartner.empty()) json["last_partner"] = {{"id", settings.lastPartner}, {"name", settings.lastPartnerName}};  // better join
    if (settings.musicOnSaved) json["music_on"] = settings.musicOn;  // the MUSIC screen's tiles on
    if (!settings.musicOffered.empty()) json["music_offered"] = settings.musicOffered;  // the new tiles switched on once
    if (!settings.emLimitsTold.empty()) json["em_limits_told"] = settings.emLimitsTold;  // the EM version a run's note told about
    if (!settings.qolLimitsTold.empty()) json["qol_limits_told"] = settings.qolLimitsTold;  // and QOL Fixes' (version, switches)
    for (const rm::soundmix::Field& f : rm::soundmix::kFields) json[std::string(f.key)] = rm::soundmix::Clamp(settings.sound.*(f.level));
    // The keys changed in the KEYS tab alone: the others stay adapter.json's.
    gameplay::Save(json, settings.gameplay);
    aim::Save(json, settings.aiming);
    const rm::keybinds::Keys keys = KeysOf(settings);
    for (int i = 0; i < rm::keybinds::kBindCount; ++i) {
        const auto bind = static_cast<rm::keybinds::Bind>(i);
        const std::string id(rm::keybinds::Id(bind));
        if (settings.keysFromMenu & (1u << i)) json["keys"][id] = keys.key[static_cast<std::size_t>(i)];
        if ((settings.padsFromMenu & (1u << i)) && !rm::keybinds::PadFixed(bind)) json["pads"][id] = keys.pad[static_cast<std::size_t>(i)];
    }
    out << json.dump(2) << "\n";
    out.close();
    if (out && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    std::filesystem::remove(temp, ec);
    return false;
}

int VirtualKeyOf(int code) {
    if (code == rm::keybinds::kMouseMiddle) return VK_MBUTTON;
    if (code == rm::keybinds::kMouse4) return VK_XBUTTON1;
    if (code == rm::keybinds::kMouse5) return VK_XBUTTON2;
    if (code <= 0 || code > 0xFF) return 0;
    // DirectInput's 0x80 and up are the E0-prefixed scan codes (the arrows, the right Ctrl, the keypad's Enter).
    const UINT scan = static_cast<UINT>((code & 0x7F) | ((code & 0x80) ? 0xE000 : 0));
    return static_cast<int>(MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX));
}

int CodeOfVirtualKey(int vk) {
    if (vk == VK_MBUTTON) return rm::keybinds::kMouseMiddle;
    if (vk == VK_XBUTTON1) return rm::keybinds::kMouse4;
    if (vk == VK_XBUTTON2) return rm::keybinds::kMouse5;
    const UINT scan = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC_EX);
    if (scan == 0) return 0;
    return static_cast<int>((scan & 0x7F) | ((scan & 0xFF00) == 0xE000 ? 0x80 : 0));
}

namespace {
using rm::keybinds::Bind;
// A combo's second button as the KEYS tab keeps it: LB + one button; anything else (an adapter.json combo of its own) "".
std::string PadButton(const std::vector<std::string>& names) {
    return names.size() == 2 && names[0] == "LB" ? names[1] : std::string();
}
void SetPad(std::vector<std::string>& names, const std::string& button) {
    if (button.empty()) return;  // one of adapter.json's own: as it is
    names = {"LB", button};
}
}  // namespace

rm::keybinds::Keys KeysOf(const Settings& s) {
    rm::keybinds::Keys k;
    const auto set = [&](Bind b, int key, const std::vector<std::string>* pad) {
        k.key[static_cast<std::size_t>(b)] = key;
        if (pad != nullptr) k.pad[static_cast<std::size_t>(b)] = PadButton(*pad);
    };
    set(Bind::Skill, s.specialKey, &s.specialPad);
    set(Bind::Second, s.special2Key, &s.special2Pad);
    set(Bind::Third, s.special3Key, &s.special3Pad);
    set(Bind::Fourth, s.special4Key, &s.special4Pad);
    for (int i = 0; i < rm::keybinds::kFormCount; ++i) {
        const auto b = static_cast<Bind>(static_cast<int>(Bind::Form1) + i);
        set(b, i < static_cast<int>(s.formKeys.size()) ? s.formKeys[static_cast<std::size_t>(i)] : 0,
            i < static_cast<int>(s.formPads.size()) ? &s.formPads[static_cast<std::size_t>(i)] : nullptr);
    }
    set(Bind::Taunt, s.tauntKey, nullptr);
    set(Bind::Scope, s.scopeKey, nullptr);
    set(Bind::RunCard, CodeOfVirtualKey(s.overlayKey), nullptr);
    for (int i = 0; i < rm::keybinds::kDroneCount; ++i)
        set(static_cast<Bind>(static_cast<int>(Bind::DroneSwitch) + i), s.droneKeys[static_cast<std::size_t>(i)], nullptr);
    return k;
}

void SetKeys(Settings& s, const rm::keybinds::Keys& k) {
    const auto key = [&](Bind b) { return k.key[static_cast<std::size_t>(b)]; };
    const auto pad = [&](Bind b) -> const std::string& { return k.pad[static_cast<std::size_t>(b)]; };
    s.specialKey = key(Bind::Skill);
    s.special2Key = key(Bind::Second);
    s.special3Key = key(Bind::Third);
    s.special4Key = key(Bind::Fourth);
    SetPad(s.specialPad, pad(Bind::Skill));
    SetPad(s.special2Pad, pad(Bind::Second));
    SetPad(s.special3Pad, pad(Bind::Third));
    SetPad(s.special4Pad, pad(Bind::Fourth));
    if (s.formKeys.size() < static_cast<std::size_t>(rm::keybinds::kFormCount)) s.formKeys.resize(rm::keybinds::kFormCount, 0);
    if (s.formPads.size() < static_cast<std::size_t>(rm::keybinds::kFormCount)) s.formPads.resize(rm::keybinds::kFormCount);
    for (int i = 0; i < rm::keybinds::kFormCount; ++i) {
        const auto b = static_cast<Bind>(static_cast<int>(Bind::Form1) + i);
        s.formKeys[static_cast<std::size_t>(i)] = key(b);
        SetPad(s.formPads[static_cast<std::size_t>(i)], pad(b));
    }
    s.tauntKey = key(Bind::Taunt);
    s.scopeKey = key(Bind::Scope);
    if (const int vk = VirtualKeyOf(key(Bind::RunCard)); vk != 0) s.overlayKey = vk;
    for (int i = 0; i < rm::keybinds::kDroneCount; ++i)
        s.droneKeys[static_cast<std::size_t>(i)] = key(static_cast<Bind>(static_cast<int>(Bind::DroneSwitch) + i));
}

Paths ResolvePaths(void* module) {
    Paths paths;
    wchar_t buffer[MAX_PATH];
    // The game's folder is the executable's: the mod's DLL may be the game's dinput8.dll or a
    // plugin another loader loaded from a subfolder (plugins\, scripts\; 2026-11-18, a player:
    // the RE5 input fixes need their own dinput8.dll).
    (void)module;
    GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    paths.gameDir = std::filesystem::path(buffer).parent_path();
    paths.modDir = paths.gameDir / L"RogueMercenaries";
    paths.configDir = paths.modDir / L"configs";

    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        paths.dataDir = std::filesystem::path(local) / L"RogueMercenaries";
        CoTaskMemFree(local);
    } else {
        paths.dataDir = paths.modDir / L"data";
    }
    paths.logDir = paths.dataDir / L"logs";
    return paths;
}

namespace {

Settings LoadAdapterSettings(const Paths& paths, std::string* error) {
    Settings settings;
    const auto file = paths.modDir / L"adapter.json";
    std::ifstream in(file);
    if (!in) {
        if (error) {
            *error = "adapter.json not found; using defaults";
        }
        return settings;
    }
    try {
        const auto json = nlohmann::json::parse(in);
        settings.logLevel = json.value("log_level", settings.logLevel);
        settings.overlayKey = json.value("overlay_key_vk", settings.overlayKey);
        settings.developerMode = json.value("developer_mode", settings.developerMode);
        const float holdSeconds = json.value("timer_hold_seconds", settings.timerHoldSeconds);
        if (std::isfinite(holdSeconds) && holdSeconds >= 1.0f) settings.timerHoldSeconds = holdSeconds;
        settings.mercHud = json.value("merc_hud", settings.mercHud);
        settings.endMatchOnClear = json.value("end_match_on_clear", settings.endMatchOnClear);
        settings.stagePerArena = json.value("stage_per_arena", settings.stagePerArena);
        settings.campaignArenas = json.value("campaign_arenas", settings.campaignArenas);
        settings.nativeItemBox = json.value("native_item_box", settings.nativeItemBox);
        settings.hudRight = json.value("hud_right", settings.hudRight);
        settings.nativeMatchUi = json.value("native_match_ui", settings.nativeMatchUi);
        settings.director = json.value("director", settings.director);
        settings.nativeMenu = json.value("native_menu", settings.nativeMenu);
        settings.directStart = json.value("direct_start", settings.directStart);
        settings.stageCount = json.value("stage_count", settings.stageCount);
        settings.specialKey = json.value("special_key_scancode", settings.specialKey);
        if (json.contains("special_pad") && json["special_pad"].is_array()) {
            settings.specialPad.clear();
            for (const auto& b : json["special_pad"]) {
                if (b.is_string()) settings.specialPad.push_back(b.get<std::string>());
            }
        }
        settings.special2Key = json.value("special2_key_scancode", settings.special2Key);
        settings.sniperNormalAim = json.value("sniper_normal_aim", settings.sniperNormalAim);
        gameplay::Load(json, settings.gameplay);
        settings.everythingUnlocked = json.value("everything_unlocked", settings.everythingUnlocked);
        settings.mapEditor = json.value("map_editor", settings.mapEditor);
        settings.onlineMoreEnemies = json.value("online_more_enemies", settings.onlineMoreEnemies);
        // adapter.json's own (a test build's row may add to it); an explicit online_more_enemies true still brings them.
        const auto flag = [&](const char* key) {
            return json.contains(key) && json[key].is_boolean() ? std::optional<bool>(json[key].get<bool>()) : std::nullopt;
        };
        settings.onlineBossesConfig = testbuild::BossesConfigured(flag("online_bosses"), flag("online_more_enemies"));
        settings.testBuild = json.value("test_build", settings.testBuild);  // the closed-beta packages (T1)
        settings.onlineElites = json.value("online_elites", settings.onlineElites);
        // M11b B8: the probe is on only when adapter.json names it (or the host's F7 panel picks it). Until 2026-12-10 the
        // developer config probed Wesker by itself; the 9 Dec tester logs (lobby 243754637611098) showed that host's lobby
        // publishing probe 506 and its run planning Wesker where the bosses go, so a developer's online run did not play
        // the real online bosses a tester build plays. The Online: The Next Level workshop decided it leaves online runs.
        settings.onlineBossProbe = json.value("online_boss_probe", settings.onlineBossProbe);
        settings.onlineLobbyCheck = json.value("online_lobby_check", settings.onlineLobbyCheck);
        settings.testCharacter = json.value("test_character", settings.testCharacter);
        settings.testProjectBingo = json.value("test_project_bingo", settings.testProjectBingo);
        settings.testNightmareGigante = json.value("test_nightmare_gigante", settings.testNightmareGigante);
        settings.testNightmareU8 = json.value("test_nightmare_u8", settings.testNightmareU8);
        settings.testNemesis = json.value("test_nemesis", settings.testNemesis);
        settings.infoPanel = json.value("info_panel", settings.infoPanel);
        settings.scopeKey = json.value("scope_key_scancode", settings.scopeKey);
        settings.effectGallery = json.value("effect_gallery", settings.effectGallery);
        settings.customEffects = json.value("custom_effects", settings.customEffects);
        settings.elementArcs = json.value("element_arcs", settings.elementArcs);
        settings.enemyTints = json.value("enemy_tints", settings.enemyTints);
        settings.elementLights = json.value("element_lights", settings.elementLights);
        if (json.contains("gun_looks") && json["gun_looks"].is_object()) {
            const auto& gl = json["gun_looks"];
            settings.gunPictures = gl.value("pictures", settings.gunPictures);
            settings.gunModels = gl.value("models", settings.gunModels);
            settings.gunPictureTint = std::clamp(gl.value("picture_tint", settings.gunPictureTint), 0.0f, 1.0f);
            settings.gunModelTint = std::clamp(gl.value("model_tint", settings.gunModelTint), 0.0f, 1.0f);
            settings.gunEvolvedExtra = std::clamp(gl.value("evolved_extra", settings.gunEvolvedExtra), 0.0f, 1.0f);
        }
        settings.musicRotation = json.value("music_rotation", settings.musicRotation);
        settings.flameStreamScale = json.value("flame_stream_scale", settings.flameStreamScale);
        settings.flameStreamCompanion = json.value("flame_stream_companion", settings.flameStreamCompanion);
        settings.flameStreamSound = json.value("flame_stream_sound", settings.flameStreamSound);
        MergeLooks(json, "element_effects", settings.elementEffects);  // "": no look for that kind
        MergeLooks(json, "flame_streams", settings.flameStreams);      // "": the flame for that element
        if (json.contains("special2_pad") && json["special2_pad"].is_array()) {
            settings.special2Pad.clear();
            for (const auto& b : json["special2_pad"]) {
                if (b.is_string()) settings.special2Pad.push_back(b.get<std::string>());
            }
        }
        settings.special3Key = json.value("special3_key_scancode", settings.special3Key);
        if (json.contains("special3_pad") && json["special3_pad"].is_array()) {
            settings.special3Pad.clear();
            for (const auto& b : json["special3_pad"]) {
                if (b.is_string()) settings.special3Pad.push_back(b.get<std::string>());
            }
        }
        settings.tauntKey = json.value("taunt_key_scancode", settings.tauntKey);
        settings.special4Key = json.value("special4_key_scancode", settings.special4Key);
        if (json.contains("special4_pad") && json["special4_pad"].is_array()) {
            settings.special4Pad.clear();
            for (const auto& b : json["special4_pad"]) {
                if (b.is_string()) settings.special4Pad.push_back(b.get<std::string>());
            }
        }
        if (json.contains("form_keys") && json["form_keys"].is_array() && json["form_keys"].size() == 4) {
            for (std::size_t i = 0; i < 4; ++i) {
                if (json["form_keys"][i].is_number_integer()) settings.formKeys[i] = json["form_keys"][i].get<int>();
            }
        }
        if (json.contains("form_pads") && json["form_pads"].is_array() && json["form_pads"].size() == 4) {
            for (std::size_t i = 0; i < 4; ++i) {
                const auto& pad = json["form_pads"][i];
                if (!pad.is_array()) continue;
                settings.formPads[i].clear();
                for (const auto& b : pad) {
                    if (b.is_string()) settings.formPads[i].push_back(b.get<std::string>());
                }
            }
        }
        if (json.contains("dev")) {
            const auto& dev = json["dev"];
            settings.probeIntervalMs = dev.value("probe_interval_ms", settings.probeIntervalMs);
            settings.probeHits = dev.value("probe_hits", settings.probeHits);
            settings.devNoExtraContent = dev.value("no_extra_content", settings.devNoExtraContent);
            settings.devMercenariesLocked = dev.value("mercenaries_locked", settings.devMercenariesLocked);
            settings.muteAudio = dev.value("mute_audio", settings.muteAudio);
            settings.disableInputHooks = dev.value("disable_input_hooks", settings.disableInputHooks);
            settings.disableD3d9Hooks = dev.value("disable_d3d9_hooks", settings.disableD3d9Hooks);
            settings.disableCombatHooks = dev.value("disable_combat_hooks", settings.disableCombatHooks);
            settings.disableOverlayDraw = dev.value("disable_overlay_draw", settings.disableOverlayDraw);
            settings.uiDemo = dev.value("ui_demo", settings.uiDemo);
            settings.devInvulnerable = dev.value("invulnerable", settings.devInvulnerable);
            settings.devOnlineLocalInvulnerable = dev.value("online_local_invulnerable", settings.devOnlineLocalInvulnerable);
            settings.devOnlineTestHydra = dev.value("online_test_hydra", settings.devOnlineTestHydra);
            settings.devOnlineTestStuck = dev.value("online_test_stuck", settings.devOnlineTestStuck);
            settings.devOnlineStandIn = dev.value("online_stand_in", settings.devOnlineStandIn);
            settings.devHideLabel = dev.value("hide_label", settings.devHideLabel);
            settings.devOutgoingMultiplier = dev.value("outgoing_multiplier", settings.devOutgoingMultiplier);
            settings.devIncomingMultiplier = dev.value("incoming_multiplier", settings.devIncomingMultiplier);
            settings.devGrantPerks = dev.value("grant_perks", settings.devGrantPerks);
            settings.devMenuProbe = dev.value("menu_probe", settings.devMenuProbe);
        }
    } catch (const std::exception& e) {
        if (error) {
            *error = std::string("adapter.json invalid: ") + e.what();
        }
        return Settings{};
    }
    return settings;
}

}  // namespace

}  // namespace rmre5
