// Enemies and a fallen co-op player (2026-11-29, the user: "check why some enemies get stuck on the dead coop player").
// A co-op fall keeps the fallen player in the world until the next arena (the game over held back), and an enemy whose
// target (uEnemy +0x1BA4) is that player stays on the body: a tester's 28 Nov split-screen run, the Majini that downed
// player 2 stood 2 m from the body for 111 s, moved away it walked back and stood there again. Its target goes to the
// player still standing; a new enemy sent for a fallen player goes for the standing one too.
#pragma once

#include <cstdint>

namespace rmre5 {

// The player an enemy targeting `target` should go for instead, given the two human players and whether each is down;
// 0 to leave it as it is (its target stands, or nobody stands to go for).
inline std::uintptr_t StandingInstead(std::uintptr_t target, std::uintptr_t one, bool oneDown, std::uintptr_t two, bool twoDown) {
    if (!target || !one || !two) return 0;
    if (target == one && oneDown && !twoDown) return two;
    if (target == two && twoDown && !oneDown) return one;
    return 0;
}

}  // namespace rmre5
