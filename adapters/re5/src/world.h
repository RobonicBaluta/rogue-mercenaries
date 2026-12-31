#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "floor_pickups.h"
#include "glass_stand.h"

// World objects (ROADMAP.md, milestone M4): the stage's map objects (uOm..., children of
// uObjModel) are created by the object manager sObjModel ([0x011B2720], vtable 0x00F65240)
// from the stage's set records: its set spawn (slot 13, 0x007E2480) looks the record up,
// creates the class through Create (slot 11, 0x007E2410: dti, group, mode, flag), applies the
// record's descriptor and links the unit, like the enemy manager does for enemies. Items
// (dropped ammo, herbs, weapons) come from sItem ([0x011B2200]) the same way. The Mercenaries
// time bonus is the breakable statue uOm0100 (a uOmHourGlass action; seconds at +0x1364).
namespace rmre5::world {

/// Queues the hooks on the object set spawn and create. Requires their signatures.
bool Install();
bool Available();

/// Places a time-bonus statue (uOm0100: a chest in a run) at `pos` the way the stage's set
/// spawn places its own: a cSetInfoInsModel descriptor with the game's values (`seconds`, its
/// bonus), sObjModel::Create (group 12, mode 1), the descriptor applied, the unit linked.
/// Returns the object or 0.
std::uintptr_t PlaceChest(const float pos[3], int seconds);
/// Retire this placed statue only while its native class and original position still match.
bool RetireChest(std::uintptr_t unit, const float pos[3]);

/// While blocked, the stage's own time-bonus statues (uOm0100 set records) are not created:
/// a run places its chests itself.
void BlockNativeChests(bool blocked);

/// What the player gets for the items they pick up from the ground (M8 builds, style perks):
/// `swaps` first (Rebecca's Chemist: a green herb is a mixed herb), then `all` (Safari Chris:
/// ammo, recovery items and grenades are one mine each), else with `heldAmmo` set ammo and
/// recovery items become `heldAmmo()`'s item (Sheva's Scavenger: ammo for the gun in hand; 0
/// leaves the item as it is). Last, with `ownAmmo` set, ammo becomes `ownAmmo(id)`'s item when that
/// is not 0 (Josh's backup: ammo for the partner's guns becomes the player's). A changed item comes
/// in the new item's own pickup amount.
/// `dropAmmo`: ammo the game drops (an enemy's drop, the kills' and crates' drop roll, Uroboros Aheri's slime; re5_layout.h
/// kEnemyDropReturn) is made as `dropAmmo(id)`'s item when that is not 0, in that item's own amount (online: ammo for a gun
/// one of the two players holds; the host alone makes these, and the guest's copy is made from the host's item). The stage's
/// floor and a crate's own item, a player's discard and the guest's copies are never asked.
/// `clearPartnerTakes` (online): an item the partner's copy here was to pick up but took none of (no room in the copy's bag)
/// is taken away: the partner has it. A part taken stays as the game leaves it (the partner's PC left the same part).
struct DropRules {
    int all = -1;
    std::uint32_t (*heldAmmo)() = nullptr;
    std::vector<std::pair<std::uint16_t, std::uint16_t>> swaps;
    std::uint32_t (*ownAmmo)(std::uint32_t id) = nullptr;
    std::uint32_t (*dropAmmo)(std::uint32_t id) = nullptr;
    bool clearPartnerTakes = false;
};
void SetDropRules(const DropRules& rules);
/// The Quartermaster's Bet (round_bet.h): while on, the game makes no ground item of ammo (`ammo`) or of healing items
/// (`healing`: herbs, sprays): not an enemy's drop, not a crate's, not the stage's own. A player's own discard still lands.
/// Logs each change, and each drop left out.
void SetDropBlock(bool ammo, bool healing);
/// The drops left out since the block went on (0 while it is off).
int BlockedDrops();
/// What the stages loaded from now on may leave of their maker's own pickups, on the floor and in the crates
/// (floor_pickups.h): a run's maps hold no guns, a fan-made one so many grenades and herbs. The game's own drops, a player's
/// discard and the mod's own items are not asked.
void SetFloorRule(const floorpickups::Rule& rule);
/// Mercenaries' Bonus Time (rm/missions.h BonusTimeConfig): ground pickups of item `id` (-1: none watched) are kept, each
/// the player unit that took it, for TakeBonusPickups (the pickup hook above).
void WatchBonusItem(int id);
struct BonusPickup {
    std::uintptr_t player = 0;
    std::array<float, 3> at{};  // where it stood (ground_item::PickedFrom: its own place, else the player's)
};
std::vector<BonusPickup> TakeBonusPickups();
/// The archive a Bonus Time hourglass needs (the Mercenaries stages load it; any other map has to be given it).
constexpr const char* kHourglassArchive = "uIt0608";
/// Where a hourglass at a map's spot stands: over the higher of the stage's two floors there, so its prompt can be had
/// (glass_stand.h). Not `fits`: something solid stands over the spot or it has no floor to walk on, another one is to be drawn.
GlassStand HourglassStand(const float spot[3]);
/// Puts a Bonus Time hourglass (the game's own item 0x0608) at `spot` as `stand` says (HourglassStand), as the Mercenaries
/// maps' own ones stand: their size, and no time after which it goes. The item or 0 (its archive is not loaded, the game
/// refused). `online`: each PC of a match makes its own and tells its taking itself, so this one leaves the game's network
/// table (re5_layout.h kFnItemNetFree: its id there could be another item's on the other PC, whose copy of the player would
/// take that one).
std::uintptr_t PlaceHourglass(const float spot[3], const GlassStand& stand, bool online = false);
/// Takes the hourglasses standing at `at` away (within a metre, a metre and a half in height), as the engine lets a unit go:
/// the other player had it. How many.
int RetireHourglasses(const std::array<float, 3>& at);
/// World positions for signs and cues, only while the game enables pickup. Log inactive items once per match.
std::vector<std::array<float, 3>> Hourglasses(int matchGeneration);

/// Developer: logs every set record of the stage (enemies, objects, items: class, descriptor
/// class and position), whether or not it was ever spawned. Returns the records logged.
int DumpSetRecords();

/// One object set record of the stage (sObjModel: instance models, doors, levers, ladders).
struct NearObject {
    std::string name;       // its record name (`OM0955_IDo00_U005`)
    std::string infoClass;  // its descriptor's class (cSetInfoInsModel)
    float pos[3]{};
    float distance = 0.0f;
};
/// The stage's named object records within `radius` of `pos`, nearest first (at most `max`),
/// built or not (the map editor's list; MapDef::hide_models takes them out by name).
std::vector<NearObject> ObjectsNear(const float pos[3], float radius, std::size_t max);

/// Developer survey: logs every object the stage creates (class, set record, position, the
/// fields the spawn sets, the descriptor's class and contents).
void SetSurvey(bool on);

/// A campaign area's own object layouts (maps.json "layouts", e.g. `s500_IDf01_Ins`) that the
/// following loads file too: a Mercenaries match skips them, and with them the area's ladders.
/// Only their ladders (uOmf200, uOmf201) are built. Empty: none.
void SetStageLayouts(const std::vector<std::string>& names);

/// Developer: classes those layouts build besides their ladders (empty: ladders only).
void SetLayoutClasses(const std::vector<std::string>& classes);

/// Developer: set records whose name (cSetInfo mName, as `om020eL_IDo00_U006`) starts with one of
/// these prefixes (any case) are not built on the following loads. Empty: none. A model's
/// collision can stay in the stage without it (the Spencer Mansion's doors).
void SetHiddenModels(const std::vector<std::string>& prefixes);

/// Developer: units of class `cls` sItem creates from now on are collected (empty: none);
/// TakeCreated returns them and starts over (the twin guns spike's shots).
void WatchCreated(const std::string& cls);
std::vector<std::uintptr_t> TakeCreated();

}  // namespace rmre5::world
