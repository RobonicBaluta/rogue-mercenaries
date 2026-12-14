// The looks achievements give (desk card achievements-that-unlock-cosmetics-like; the user's answers on the Achievement
// Looks workshop, 2026-12-12, https://claude.ai/artifact/JumMLZ5qo7yXW1kxC4SKeJ: every proposal yes). Each PC-counted
// achievement's `gives` (configs/achievements.json) becomes WARDROBE items of the season's kinds, so the menus, the lobby,
// Browse Hosts, the partner's HUD, the run's end and the loading card draw them as they draw the Season Shop's:
//   a title in its achievement's metal; a background, a plate in colours or a banner (a picture of the player's own game,
//   rm::achievements::Picture); an icon, a badge (its glyph cast in its metal; CAREER's from tier I, silver at III, gold at
//   IV, platinum at V) or an emblem (a picture in a metal frame: a bust, a medal, the M29); a name colour.
// CHARACTERS' five give one piece each (3 runs their bust, 500 kills their colours, an S+ arena their name colour, a boss
// their own title, a Marathon their banner) and all five the master title. The PC counts them, so they show where the
// player plays (the lobby, Browse Hosts, the partner's HUD, the run's end) and, since the desk card wardrobe (2026-12-14, the
// user: "the wardrobe should be applied to the leaderboards too"), on the boards: the game sends what it wears (wear_pc)
// and the server shows each one the wallet's claims have (Needs); LADDER's are the server's items (configs/season.json). One WARDROBE for everything (question 6), only what the player
// has (question 7; developer mode: every look, DEV), NEW until looked at.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rm/achievements.h"
#include "rm/season.h"

namespace rm {
struct Profile;
struct AchievementsRecord;
}

namespace rm::looks {

/// An item id these looks use: "ach-<achievement>-<kind>" ("ach-feat-perfect-banner"); CAREER's badge one a metal,
/// "ach-<achievement>-badge-<tier>" (the tier its metal starts at); a character's "ach-mas-<character>-<kind>" and their
/// master title "ach-mas-<character>-master".
inline constexpr const char* kPrefix = "ach-";
/// A look of these (not one of the server's: those are configs/season.json's).
bool IsLook(const achievements::Catalogue& cat, std::string_view item);

/// Every look the PC-counted achievements give, as hidden WARDROBE items (season 0; kinds plate, title, badge, colour;
/// `achievement` the one that gives it, `metal` its metal 1..4).
std::vector<season::Item> Items(const achievements::Catalogue& cat);
/// `season` with them added (an id it has already stays its own), so a look worn here or on the partner's PC resolves.
void AddTo(season::Catalogue& season, const achievements::Catalogue& cat);

/// One look the profile has.
struct Owned {
    std::string item;                // "ach-car-kills-title"
    season::Kind slot = season::Kind::Title;
    std::string from;                // what gave it: "Majini Hunter III", "Chris Master"
    std::string achievement;         // the achievement's id (a master title: "mas-<character>")
};
/// Every look the profile's achievements gave, in the catalogue's order (a CAREER badge once, in the highest metal).
std::vector<Owned> OwnedBy(const achievements::Catalogue& cat, const Profile& profile);
bool Owns(const achievements::Catalogue& cat, const Profile& profile, std::string_view item);

/// The look a worn id stands for now ("" none): the id while the profile has it (any look with `everything`, developer
/// mode); a CAREER badge as the highest metal earned; an id from before the looks ("title:feat-flawless",
/// "title:mas-chris", "badge:car-kills:4") as its look today.
std::string Current(const achievements::Catalogue& cat, const Profile& profile, std::string_view worn, bool everything);
/// The claims a look stands on, as the boards' server checks them before showing it (scripts/achievements_sync.py writes
/// the server's copy, PC_LOOKS): achievement id -> the tier it comes at (a CAREER badge: its metal's first tier; a
/// character's master title: each of their five at 1). Empty: no look of these.
std::vector<std::pair<std::string, int>> Needs(const achievements::Catalogue& cat, std::string_view item);

/// What the PC wears, slot by slot (profile.achievements' plate, title, badge, colour; each only while it is had).
season::Look Worn(const achievements::Catalogue& cat, const Profile& profile, bool everything);
/// The look the player shows where they play: `server` (the season's, in a season) with the PC's slots over it.
season::Look Combined(season::Look server, const season::Look& pc);

/// The profile's worn id for `slot` (plate, title, badge, colour).
std::string& Slot(AchievementsRecord& record, season::Kind slot);
/// Wears `item` (a look the profile has, any with `everything`) in its slot, or takes it off when it is worn there. The
/// slot; nullopt when it is no look of theirs.
std::optional<season::Kind> Toggle(const achievements::Catalogue& cat, Profile& profile, std::string_view item, bool everything);

/// What a tile of ACHIEVEMENTS gives that the profile has, one a slot (a banner over a plate, the master title over their
/// own): `tile` an achievement's id, or "mas-<character>" for a character's.
std::vector<std::string> TileLooks(const achievements::Catalogue& cat, const Profile& profile, std::string_view tile, bool everything);
/// Y on such a tile: every one of them on, or every one off when they are all worn. True: on now.
bool ToggleTile(const achievements::Catalogue& cat, Profile& profile, std::string_view tile, bool everything);
/// Whether all of a tile's looks are worn (Y takes them off).
bool TileWorn(const achievements::Catalogue& cat, const Profile& profile, std::string_view tile, bool everything);

/// What an achievement gives, for its help: "Gives its badge from tier I (silver at III, gold at IV, platinum at V), the
/// title EXTERMINATOR at III and the banner THE HORDE at V." ("" none). A character's: `def` any of their five.
std::string GivesText(const achievements::Catalogue& cat, const achievements::Def& def);
/// What a character's five give, for their tile.
std::string CharacterGivesText(const achievements::Catalogue& cat, std::string_view character);

/// One look an achievement gives, a line of ACHIEVEMENTS' card (the user's answers on the Achievements that fit workshop,
/// 2026-12-13, https://claude.ai/artifact/4U4p4AMHJPQt65AgzTQmqG: "a card with the tiers"): the tier it comes at (CAREER's; 1
/// for the others), its kind's word ("TITLE", "BANNER", "BADGE", "BUST ICON") and its name ("EXTERMINATOR", "THE HORDE"; a
/// badge its glyph's words, "SKULL"; "" when the kind says it all). `climbs`: CAREER's badge, in each tier's metal from its
/// tier on.
struct GiveLine {
    int tier = 1;
    std::string kind;
    std::string name;
    bool climbs = false;
};
/// The PC's looks an achievement gives, in its order (a character's mastery: the one its kind gives, in their words).
std::vector<GiveLine> GiveLines(const achievements::Catalogue& cat, const achievements::Def& def);
/// What earning `earned` just gave (its tier's looks; a character's fifth also their master title): "NEW TITLE: GHOST",
/// "NEW BANNER: THE HORDE" ... in order (none: empty).
std::vector<std::string> NewLooks(const achievements::Catalogue& cat, const Profile& profile, const achievements::Earned& earned);
/// NewLooks of each of a batch earned together (one TakeAchievements): a character's master title only on the card of
/// their last mastery in it (two masteries on one boss arena: one "NEW TITLE: CHRIS MASTER").
std::vector<std::vector<std::string>> NewLooks(const achievements::Catalogue& cat, const Profile& profile,
                                               const std::vector<achievements::Earned>& batch);

/// How many times the profile earned the server achievement that gives `item`, when it repeats (DAILY CHAMPION x3); 0
/// for any other.
int Repeats(const achievements::Catalogue& cat, const Profile& profile, std::string_view item);

/// The WARDROBE's NEW: the looks had (these and `server_owned`) not looked at yet.
std::vector<std::string> Unseen(const achievements::Catalogue& cat, const Profile& profile, const std::vector<std::string>& server_owned);
/// Looked at; false when nothing changed.
bool MarkSeen(Profile& profile, const std::vector<std::string>& items);

/// A metal's rank 1..4 (season::Item::metal; the title's ink, name_look.h's TitleInk).
int MetalRank(achievements::Metal m);

}  // namespace rm::looks
