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
inline constexpr const char* kSoundTab = "SOUND";
inline constexpr const char* kOnlineTab = "ONLINE";
inline constexpr const char* kModsTab = "MODS";      // the lines of the other mods that are there: they only tell
inline constexpr const char* kHelpTab = "HELP";      // a bug report, the logs; a test build's own rows

// The rows' keys.
inline constexpr const char* kHud = "set/hud";
inline constexpr const char* kHudSize = "set/hud-size";
inline constexpr const char* kMenuText = "set/menu-text";
inline constexpr const char* kTopRight = "set/top-right";
inline constexpr const char* kSniper = "set/sniper";
inline constexpr const char* kHitShake = "set/hit-shake";
inline constexpr const char* kHourglass = "set/hourglass";
inline constexpr const char* kGunCells = "set/gun-cells";
inline constexpr const char* kMusic = "set/music";
inline constexpr const char* kMerchant = "set/merchant";
inline constexpr const char* kAnnouncer = "set/announcer";
inline constexpr const char* kBoards = "set/boards";
inline constexpr const char* kName = "set/name";
inline constexpr const char* kLobbies = "set/lobbies";
inline constexpr const char* kSeasonTag = "season/tag";     // season_menus.h TagRow
inline constexpr const char* kSteamLink = "season/link";    // season_menus.h SteamLinkRow
inline constexpr const char* kMovement = "set/movement";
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
    {kGunCells, kGameTab},    {kSniper, kGameTab},       {kHitShake, kGameTab},    {kHourglass, kGameTab},
    {kMusic, kSoundTab},      {kMerchant, kSoundTab},    {kAnnouncer, kSoundTab},
    {kName, kOnlineTab},      {kBoards, kOnlineTab},     {kLobbies, kOnlineTab},   {kSeasonTag, kOnlineTab}, {kSteamLink, kOnlineTab},
    {kMovement, kModsTab},    {kBingo, kModsTab},        {kEnemyMods, kModsTab},   {kFanMaps, kModsTab},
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
