#pragma once

// Project Bingo's enemies in the game (bingo_plugin.h starts the mod; desk project-bingo-re4-enemies): which class to make for
// each of them, whether their files fit in memory, and El Gigante's fight. Read statically from re4_enemies.dll V2
// "Build 177" and V3 (bingo_versions.h) and the game; research/re5-engine-map.md "Project Bingo". Game thread only, but for what says otherwise.
//
// The mod makes its enemies by the game's own class lookup: the call at 0x007AF666 (in the set spawn) is redirected to its
// own, which answers the names "uEm10a" (a Zealot), "uEm22a"/"uEm22b" (the Bella Sisters) and "uEm45a" (El Gigante) with a
// copy of the stock class wearing its models, and reads that enemy's archives the first time. This mod asks that same call.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "bingo_memory.h"
#include "bingo_prompt.h"

namespace rmre5::bingounits {

/// The mod runs and its lookup is in place (its own thread puts it there once the game's code is unpacked).
bool Supported();
/// ... and it is a version whose Giant this mod knows (bingo_versions.h: his climb, his parasite): another one's Giant is left out.
bool GiantSupported();
/// Its Giant's draw goes one part at a time once its table is filled (Discord "Random Crash", 2026-12-25): a giant of its own
/// spawning (outside the mod's runs) too. Cheap; the tick asks it once a second.
void GuardDraw();

/// A part (rm::bingo's kCult, kSisters, kGiant) may come in this game at all: its files are there and, for the Zealots, the
/// game may use more than 2 GB. The run is planned by it.
bool Possible(std::string_view part);

enum class Ready {
    Yes,         // in memory: spawn
    NoRoom,      // not enough memory left now; asked again at the next arena
    NeedsPatch,  // the 4GB Patch
    Failed,      // the mod could not read its files, or its files are not there: not asked again this session
    NotThere,    // the mod does not run, or is a version this mod does not know
};
/// Brings a part into memory: the mod reads its archives now, on this thread (a few seconds, once a session).
Ready Prepare(std::string_view part);
/// Read already: it comes whenever it is asked for.
bool InMemory(std::string_view part);
/// What went wrong last, for MOD SETTINGS: a part that had no room this session.
bool WentWithout();
/// The game may use more than 2 GB (the 4GB Patch).
bool LargeAddress();
/// The version running as bingo_versions.h names it ("V3"; "" when the mod does not run, "?" one this mod does not know).
std::string VersionName();
/// Where the mod's code is in memory ([begin, end); 0, 0 when it does not run): a unit's initializer of its own lies there.
std::pair<std::uintptr_t, std::uintptr_t> CodeRange();

/// The class to spawn for a form (rm::bingo's kZealot, kLeader, kSisterA, kSisterB, kElGigante); 0: not there. Its archives
/// must be in memory (Prepare). The stock class the descriptor is chosen by stays the caller's ("uEm10", "uEm22", "uEm45").
std::uintptr_t ClassOf(std::string_view form);

/// What a live unit of the mod's is: its own profile numbers (0: none of its).
int Profile(std::uintptr_t unit);
inline constexpr int kProfileSisterA = 2;
inline constexpr int kProfileSisterB = 3;
inline constexpr int kProfileGiant = 0x10;

/// El Gigante's fight (bingo_cuts.h; the user's "split", 2026-12-16): shots anywhere take his health down to the next mark and
/// bring him to his knees, his parasites die to a flash, any explosion or a few shots, and a climb takes the rest of the way to
/// the next half; the second one ends him with the mod's own death.
struct GiantRules {
    int maxHp = 0;
    double shot = 0.15;
    double cut = 0.35;
    double kneel = 0.8;
    double retry = 0.5;
    int parasite = 1000;
};
/// Two may be in their fights at once (his Nightmare's pair, the Nightmare El Gigante workshop, 2026-12-23), each by his unit:
/// a new one takes a free place and leaves the other's fight alone; while a player is on one's back, the other stands where
/// he is (Project Bingo finds no player for him). GiantEnd ends both.
void GiantBegin(std::uintptr_t unit, const GiantRules& rules);
void GiantEnd();
/// On both PCs, including the guest whose copy must never run GiantBegin's damage rules.
void WatchOnlineGiant(std::uintptr_t unit, bool second);
bingoprompt::Cue OnlineGiantPrompt(std::uintptr_t local, int seat);
struct GiantNow {
    bool climbing = false;
    bool cutDone = false;  // this tick ended a climb that cut, or a Cut from the ground
    int cuts = 0;          // so far
    std::uint8_t riders = 0;  // the players who climbed him so far, a bit by their player index (V3's climb record's rider)
};
/// Every tick while he lives.
GiantNow GiantTick(std::uintptr_t unit);

/// This unit is one of the run's El Gigantes (hooks_combat.cpp, mod.cpp; any thread).
bool IsGiant(std::uintptr_t unit);
/// He takes no shooting now: he is at a mark of his and waits for a climb.
bool GiantWaits(std::uintptr_t unit);
/// A hit on him or his parasites begins (the game's uEnemy::OnHit, before it) and ends: with what it was made.
void GiantHitBegins(std::uintptr_t self, std::uintptr_t hit);
void GiantHitEnds();
/// Damage he would take (the game's SubHp): what of his health it is, and what the player sees of it.
struct GiantTaken {
    int health = 0;
    int counted = 0;
};
GiantTaken GiantTakes(std::uintptr_t unit, int damage);
/// Where his bar stops for a climb, as shares of his health (-1: none); all -1 for a unit that is none of them.
std::array<float, 4> GiantMarks(std::uintptr_t unit);
/// The mod's own damage (a flame, a burn, poison, a shock; mod.cpp ElementDamage) on one of his parasites: they live by a
/// counter, not their health (the user, 2026-12-17: "the flamethrower doesn't deal damage to his plagas"). One on his front
/// that is out loses `amount` of it and dies with it spent; his back's (the climb's) and hidden ones take nothing. What it
/// took (0: nothing); -1: not one of his.
int GiantPartTakes(std::uintptr_t part, int amount);

}  // namespace rmre5::bingounits
