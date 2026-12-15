#pragma once

// Project Bingo's enemies in the game (bingo_plugin.h starts the mod; desk project-bingo-re4-enemies): which class to make for
// each of them, whether their files fit in memory, and El Gigante's three Cuts. Read statically from re4_enemies.dll V2
// "Build 177" and the game; research/re5-engine-map.md "Project Bingo". Game thread only.
//
// The mod makes its enemies by the game's own class lookup: the call at 0x007AF666 (in the set spawn) is redirected to its
// own, which answers the names "uEm10a" (a Zealot), "uEm22a"/"uEm22b" (the Bella Sisters) and "uEm45a" (El Gigante) with a
// copy of the stock class wearing its models, and reads that enemy's archives the first time. This mod asks that same call.

#include <cstdint>
#include <string>
#include <string_view>

#include "bingo_memory.h"

namespace rmre5::bingounits {

/// The mod runs and its lookup is in place (its own thread puts it there once the game's code is unpacked).
bool Supported();
/// ... and it is the version whose Giant this mod knows (his climb, his parasite): another one's Giant is left out.
bool GiantSupported();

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

/// The class to spawn for a form (rm::bingo's kZealot, kLeader, kSisterA, kSisterB, kElGigante); 0: not there. Its archives
/// must be in memory (Prepare). The stock class the descriptor is chosen by stays the caller's ("uEm10", "uEm22", "uEm45").
std::uintptr_t ClassOf(std::string_view form);

/// What a live unit of the mod's is: its own profile numbers (0: none of its).
int Profile(std::uintptr_t unit);
inline constexpr int kProfileSisterA = 2;
inline constexpr int kProfileSisterB = 3;
inline constexpr int kProfileGiant = 0x10;

/// El Gigante's Cuts (the user's "quarter"): a climb takes `share` of his health over its twenty presses, `cuts` climbs at
/// most; the Cut that has the rest of his health left to take ends him with the mod's own death. Shots at his open back count
/// as his own health.
struct GiantRules {
    int maxHp = 0;
    double share = 0.25;
    int cuts = 3;
};
void GiantBegin(std::uintptr_t unit, const GiantRules& rules);
void GiantEnd();
struct GiantNow {
    bool climbing = false;
    bool cutDone = false;  // this tick ended a climb that cut
    int cuts = 0;          // so far
};
/// Every tick while he lives.
GiantNow GiantTick(std::uintptr_t unit);

}  // namespace rmre5::bingounits
