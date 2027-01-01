#pragma once

// MOD SETTINGS' tabs (the user, 2026-12-20: "add an option in mod settings to use either our HUD or the game one (for the hp
// and all that) and make different tabs for settings, they are starting to be many options"): each row by its key, the tab it
// is in and its place there. One tab shows at a time (nativemenu::Screen::oneTab); LB and RB, or a click on its name, open
// another. A tab with no row (MODS with no mod there) has no name either. Pure: mod.cpp makes the rows and does what they say,
// by the same keys, whatever else the screen holds.

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "native_menu.h"

namespace rmre5::settingstabs {

inline constexpr const char* kHudTab = "HUD";        // what the fight and the menus show, and how large
inline constexpr const char* kGameTab = "GAME";      // how it plays
inline constexpr const char* kKeysTab = "KEYS";      // the mod's keys and combos (rm/key_binds.h; the Sound and keys workshop)
inline constexpr const char* kSoundTab = "SOUND";
inline constexpr const char* kOnlineTab = "ONLINE";
inline constexpr const char* kModsTab = "MODS";      // the lines of the other mods that are there: they only tell
inline constexpr const char* kHelpTab = "HELP";      // a bug report, the logs; a test build's own rows

// The rows' keys.
inline constexpr const char* kHud = "set/hud";
inline constexpr const char* kHudSize = "set/hud-size";
inline constexpr const char* kMenuText = "set/menu-text";
inline constexpr const char* kTopRight = "set/top-right";
inline constexpr const char* kAiming = "set/aiming";
inline constexpr const char* kResetAll = "set/reset-all";
inline constexpr const char* kSniper = "set/sniper";
inline constexpr const char* kField = "set/field-of-view";
inline constexpr const char* kAimView = "set/aim-view";
inline constexpr const char* kTint = "set/colour-tint";
inline constexpr const char* kAimWalk = "set/move-while-aiming";
inline constexpr const char* kHitShake = "set/hit-shake";
inline constexpr const char* kHourglass = "set/hourglass";
inline constexpr const char* kGunCells = "set/gun-cells";
inline constexpr const char* kMusic = "set/music";
inline constexpr const char* kMerchant = "set/merchant";
inline constexpr const char* kAnnouncer = "set/announcer";
// The SOUND tab's volumes (rm/sound_mix.h; the Sound and keys workshop, 2026-12-22): "MASTER on top, then MUSIC, MUSIC VOLUME,
// EFFECTS, CHARACTER VOICES, AMBIENCE, MENU SOUNDS, MERCHANT VOICE, ANNOUNCER, STYLE VOICE", CUES, and RESET SOUND last.
inline constexpr const char* kMaster = "set/sound-master";
inline constexpr const char* kMusicVolume = "set/sound-music";
inline constexpr const char* kEffects = "set/sound-effects";
inline constexpr const char* kVoices = "set/sound-voices";
inline constexpr const char* kAmbience = "set/sound-ambience";
inline constexpr const char* kMenuSounds = "set/sound-menu";
inline constexpr const char* kStyleVoice = "set/sound-style";
inline constexpr const char* kCues = "set/sound-cues";
inline constexpr const char* kDroneSound = "set/sound-drone";  // DRONE (desk drone-flight-modes-and-a-drone-you-can-s)
inline constexpr const char* kResetSound = "set/sound-reset";
// The KEYS tab: one row per key ("key/" + rm::keybinds::Id), RESET KEYS last.
inline constexpr const char* kKeySkill = "key/skill";
inline constexpr const char* kKeySecond = "key/second";
inline constexpr const char* kKeyThird = "key/third";
inline constexpr const char* kKeyFourth = "key/fourth";
inline constexpr const char* kKeyForm1 = "key/form1";
inline constexpr const char* kKeyForm2 = "key/form2";
inline constexpr const char* kKeyForm3 = "key/form3";
inline constexpr const char* kKeyForm4 = "key/form4";
inline constexpr const char* kKeyTaunt = "key/taunt";
inline constexpr const char* kKeyScope = "key/scope";
inline constexpr const char* kKeyRunCard = "key/run_card";
// The camera's while down online (desk drone-view, rm::keybinds::Bind::DroneSwitch ... DroneFast).
inline constexpr const char* kKeyDroneSwitch = "key/drone_switch";
inline constexpr const char* kKeyDronePing = "key/drone_ping";
inline constexpr const char* kKeyDroneUp = "key/drone_up";
inline constexpr const char* kKeyDroneDown = "key/drone_down";
inline constexpr const char* kKeyDroneFast = "key/drone_fast";
inline constexpr const char* kKeyDroneMode = "key/drone_mode";
inline constexpr const char* kKeyDroneFlip = "key/drone_flip";
inline constexpr const char* kKeyDroneHorn = "key/drone_horn";
// The drone's flight (desk drone-flight-modes-and-a-drone-you-can-s): DRONE FLIGHT, the mode it starts in, and DRONE PAD, the
// controller's layout in ANGLE and ACRO; above the drone's keys.
inline constexpr const char* kDroneFlight = "set/drone-flight";
inline constexpr const char* kDronePad = "set/drone-pad";
inline constexpr const char* kResetKeys = "key/reset";
inline constexpr std::string_view kKeyPrefix = "key/";
inline constexpr const char* kBoards = "set/boards";
inline constexpr const char* kName = "set/name";
inline constexpr const char* kLobbies = "set/lobbies";
inline constexpr const char* kSeasonTag = "season/tag";     // season_menus.h TagRow
inline constexpr const char* kSteamLink = "season/link";    // season_menus.h SteamLinkRow
inline constexpr const char* kMovement = "set/movement";
inline constexpr const char* kQol = "set/qol";  // QOL Fixes (qol_limits.h)
inline constexpr const char* kBingo = "set/bingo";
inline constexpr const char* kEnemyMods = "set/enemy-mods";
inline constexpr const char* kFanMaps = "set/fan-maps";
inline constexpr const char* kReport = "set/report";

struct Place {
    const char* key;
    const char* tab;
};
inline constexpr Place kPlaces[] = {
    {kHud, kHudTab},          {kHudSize, kHudTab},       {kMenuText, kHudTab},     {kTopRight, kHudTab},
    {kGunCells, kGameTab},    {kSniper, kGameTab},       {kAiming, kGameTab},       {kHitShake, kGameTab},    {kHourglass, kGameTab},
    {kField, kGameTab},       {kAimView, kGameTab},      {kTint, kGameTab},        {kAimWalk, kGameTab},      {kResetAll, kGameTab},
    {kKeySkill, kKeysTab},    {kKeySecond, kKeysTab},    {kKeyThird, kKeysTab},    {kKeyFourth, kKeysTab},
    {kKeyForm1, kKeysTab},    {kKeyForm2, kKeysTab},     {kKeyForm3, kKeysTab},    {kKeyForm4, kKeysTab},
    {kKeyTaunt, kKeysTab},    {kKeyScope, kKeysTab},     {kKeyRunCard, kKeysTab},
    {kDroneFlight, kKeysTab}, {kDronePad, kKeysTab},
    {kKeyDroneSwitch, kKeysTab}, {kKeyDronePing, kKeysTab}, {kKeyDroneUp, kKeysTab}, {kKeyDroneDown, kKeysTab},
    {kKeyDroneFast, kKeysTab}, {kKeyDroneMode, kKeysTab}, {kKeyDroneFlip, kKeysTab}, {kKeyDroneHorn, kKeysTab},
    {kResetKeys, kKeysTab},
    {kMaster, kSoundTab},     {kMusic, kSoundTab},       {kMusicVolume, kSoundTab}, {kEffects, kSoundTab},
    {kVoices, kSoundTab},     {kAmbience, kSoundTab},    {kMenuSounds, kSoundTab}, {kMerchant, kSoundTab},
    {kAnnouncer, kSoundTab},  {kStyleVoice, kSoundTab},  {kCues, kSoundTab},       {kDroneSound, kSoundTab},
    {kResetSound, kSoundTab},
    {kName, kOnlineTab},      {kBoards, kOnlineTab},     {kLobbies, kOnlineTab},   {kSeasonTag, kOnlineTab}, {kSteamLink, kOnlineTab},
    {kMovement, kModsTab},    {kQol, kModsTab},          {kBingo, kModsTab},       {kEnemyMods, kModsTab},
    {kFanMaps, kModsTab},
    {kReport, kHelpTab},
};
inline int PlaceOf(std::string_view key) {
    const auto it = std::find_if(std::begin(kPlaces), std::end(kPlaces), [&](const Place& p) { return key == p.key; });
    return it == std::end(kPlaces) ? static_cast<int>(std::size(kPlaces)) : static_cast<int>(it - std::begin(kPlaces));
}

/// The rows in their tabs, as the list above has them; one it does not know goes last, with HELP's.
inline void Arrange(nativemenu::Screen& screen) {
    for (nativemenu::Item& item : screen.items) {
        const int at = PlaceOf(item.key);
        item.category = at < static_cast<int>(std::size(kPlaces)) ? kPlaces[at].tab : kHelpTab;
    }
    std::stable_sort(screen.items.begin(), screen.items.end(),
                     [](const nativemenu::Item& a, const nativemenu::Item& b) { return PlaceOf(a.key) < PlaceOf(b.key); });
    screen.oneTab = true;
}

/// Where the row the player sees at `index` is on the screen as it would be built now: another mod's files put in or taken out
/// since it was drawn move the rows after its line. `drawn` the rows' keys as shown, `now` as they are. -1: no such row any
/// more. A place `drawn` does not have (nothing drawn yet, BACK's -1) stays as it is.
inline int RowNow(const std::vector<std::string>& drawn, const std::vector<std::string>& now, int index) {
    if (index < 0 || index >= static_cast<int>(drawn.size())) return index;
    const auto it = std::find(now.begin(), now.end(), drawn[static_cast<std::size_t>(index)]);
    return it == now.end() ? -1 : static_cast<int>(it - now.begin());
}
inline std::vector<std::string> KeysOf(const nativemenu::Screen& screen) {
    std::vector<std::string> keys;
    keys.reserve(screen.items.size());
    for (const nativemenu::Item& item : screen.items) keys.push_back(item.key);
    return keys;
}

}  // namespace rmre5::settingstabs
