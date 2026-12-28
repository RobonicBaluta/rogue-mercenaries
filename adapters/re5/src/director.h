#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_targets.h"

// The enemy director (ROADMAP.md, milestone M1): the mod decides which enemies exist.
//
// Engine pieces (research/re5-engine-map.md, "Enemy spawning"):
// - sEnemy::Create(dti, group, mode, flag) 0x007AF550 (vtable slot 11) creates any uEnemy
//   subclass and registers it in a unit group (enemies use group 9, mode 1, flag 1);
// - the stage's scripted and Mercenaries spawns all go through the set spawn 0x007AF5F0,
//   which builds the unit from a set record and applies its cSetInfoEmXX descriptor.
// Spawn() reproduces that recipe with a descriptor of our own; the gate blocks 0x007AF5F0.
namespace rmre5::director {

/// Queues the hooks (set-spawn gate, creation probe). Requires the spawn signatures.
bool Install();
bool Available();

/// Enemy brains and a fallen co-op player (coop_targets.h): with Caps().enemyBrains, Install hooks every enemy brain's
/// update (re5::addr::kFnEnemyBrainUpdate) and sPlayer::GetPlayer (re5::addr::kFnSPlayerGetPlayer). While `view` is active,
/// a brain's target (its +0x2C, its unit's +0x1BA4) is moved off a fallen player before and after its update, and inside
/// the update the fallen player's place in the player list answers the one standing; an enemy holding a fallen player in
/// its own side of his hold (HoldsFallen) is left to finish, and turned once it lets go. An empty view: the brains' own way.
/// Set once a tick (mod.cpp).
void SetFallenView(const FallenView& view);
bool FallenViewHooked();
/// Counts since the last call: brains turned off a fallen player before their update (a target set elsewhere: the
/// network's, a hit's, from before the fall) and after it (a pick the hooked getter did not cover), the player list's
/// answers changed inside brains, and brain updates left alone for a hold.
struct FallenViewStats {
    int turnedBefore = 0;
    int turnedAfter = 0;
    int letGo = 0;  // a holder of a fallen player turned once its hold ended
    int answered = 0;
    int held = 0;
};
FallenViewStats TakeFallenViewStats();

/// E2: while blocked, the game's own set spawns (Mercenaries waves, scripts) create nothing.
void BlockNativeSpawns(bool blocked);
bool NativeSpawnsBlocked();
/// Native spawn attempts refused since the last call.
int TakeBlockedAttempts();

/// Developer survey: log every native spawn (class, weapon id, set record, position).
void SetSurvey(bool on);

/// Read the local native network record for an enemy ID. nullopt means the
/// manager/table was unavailable, invalid or changed during the read; a value
/// of 0 means a consistent table has no unit at that ID. This is a snapshot,
/// not a spawn-lifetime token or a guarantee that the record will stay valid.
std::optional<std::uintptr_t> RegisteredDynamicEnemy(std::uint16_t id);

/// What to spawn. The descriptor starts from the values the game's own Mercenaries
/// descriptors hold (the enemy already knows where the player is, mIsFindPL), then takes
/// `fields` (a surveyed profile: "armed", "arm_num", "arm", "plaga", "mask", ...; see
/// kSpawnFields in director.cpp) and `weapon`.
enum class DynamicAnnouncementResult { NotAttempted, Sent, Refused, Fault };
struct SpawnSpec {
    std::string unitClass;                // "uEm10"
    // The class to make instead, its descriptor still unitClass's own: a mod's copy of it (bingo_units.h ClassOf). 0: unitClass.
    std::uintptr_t unitDti = 0;
    float pos[3]{};
    std::optional<float> facing;          // radians about Y (forward = sin, cos)
    int weapon = -1;                      // descriptor weapon id (-1 = profile or default)
    std::vector<std::pair<std::string, double>> fields;
    // Diagnostic only: request the game's dynamic network encoding (set group -1).
    // Caller must constrain this to an explicitly requested online experiment; network
    // registration and replication of this kind of spawn have not been verified.
    bool dynamicNetworkPlacement = false;
    // Optional result storage used only by the experimental online test. Sent means the
    // native dispatch returned; it does not confirm delivery or remote enemy creation.
    DynamicAnnouncementResult* dynamicAnnouncementResult = nullptr;
    // The class id RE5's enemy message (event 6) carries for it in place of its class's own (online_bingo.h NetClass: a mod's
    // class, which the partner's PC makes through SetAnnouncedClasses); 0: its own. Only with dynamicNetworkPlacement.
    std::uint32_t networkClass = 0;
    // A Kijuju look (majini_look.h "A look online"): the partner's PC said it dresses the host's copies in it (its pulse's
    // Extras::looks, online_new_enemies::Allow::look); without that word it comes as its plain fighter on both PCs. Only with
    // dynamicNetworkPlacement.
    bool lookCrosses = false;
    // The code of the mod whose class it is (unitDti's): its look initializer (the table's slot 0x1BC) may be the mod's own,
    // called before the announcement as the game's is. {0, 0}: the game's only.
    std::uintptr_t modCodeBegin = 0, modCodeEnd = 0;
};
std::uintptr_t Spawn(const SpawnSpec& spec);

/// The partner's side of SpawnSpec::networkClass (desk project-bingo-online): `resolve` answers an announced class id with the
/// class to make (0: the game's own lookup goes on); `made` hears each enemy made from one of its answers once RE5's receiver
/// has set it up (its unit, the id, the message), before the unit's first move. Called on the receiver's thread (the game's).
struct AnnouncedClasses {
    std::uintptr_t (*resolve)(std::uint32_t id) = nullptr;
    void (*made)(std::uintptr_t unit, std::uint32_t id, const std::uint8_t* packet) = nullptr;
};
void SetAnnouncedClasses(const AnnouncedClasses& hooks);
/// The game's class of a unit by its name ("uEm10"; 0: none), as a spawn looks it up.
std::uintptr_t StockClass(const char* unitClass);
/// The two calls are ours (Install): the host's mark on the message it sends and the partner's lookup of the class it names.
bool AnnouncedClassesReady();
/// The Kijuju look a unit wears ("uEm1d", "uEm1e"; majini_look.h): one the director fielded, or online the partner's copy of the
/// host's, made in its own body. nullptr for any other unit (its class reads as its fighter's, engine::ClassName).
const char* LookOf(std::uintptr_t unit);
/// A Kijuju look's table is made from this game's code and sEnemy::Create's detour is there to put it on a copy (majini_look.h
/// LookHeld::tableReady, for the readiness pulse's DressedLooks).
bool LookTableReady(const char* look);

/// E1: an enemy of `unitClass` ("uEm10") at `pos` (x, y, z) with descriptor weapon id
/// `weapon` (-1 = the descriptor's default). Returns the unit or 0.
std::uintptr_t Spawn(const char* unitClass, const float pos[3], int weapon);

/// Kills a live enemy through the game's own damage call (its HP in one hit), so the
/// death runs as in play. False when the unit is not a live character.
bool Kill(std::uintptr_t unit);
/// Takes `amount` health from a live enemy through the game's own call (as Kill does); a
/// build's special. False when the unit is dead or the call faults.
bool Damage(std::uintptr_t unit, int amount);

}  // namespace rmre5::director
