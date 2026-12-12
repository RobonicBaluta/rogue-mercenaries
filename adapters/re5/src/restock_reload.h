// A restocking gun that came back empty (mod.cpp RestockWeapons): the rocket launcher's one rocket fired as the arena ended.
//
// The game throws an empty launcher away once its fire animation ends. A rocket that kills the arena's last enemy is
// followed at once by the stage's end, which pauses the world first: the launcher stays in the grid with 0, the run's
// between-arenas snapshot keeps it so, and the next arena's carried grid made it again with 0. The restock looked only for
// the launcher in the grid, found it, and gave nothing (a tester, Discord 1581428613440475198, "Used rocket at end of last
// match, next match 0 rockets", with HUNK and with every other character; their log 2026-12-12 15:41:00: a rocket on the
// last uEm24, "arena 3 cleared" 18 ms later, the snapshot "010D x0", arena 4 with the launcher at 0 and no restock line).
//
// Now an empty one is loaded again where it is (its record, its cell and its run gun, a refined launcher, stay); only a
// grid without the gun at all gets a new one.
#pragma once

#include <cstddef>
#include <vector>

namespace rmre5 {

// `counts`: the rounds of each grid record of the restocking gun, in slot order. The record to load again, or -1: none
// held (the restock gives one) or one already loaded (the arena's one is there; an empty one beside it stays empty, or the
// arena would hand out two).
inline int RestockEmptyRecord(const std::vector<int>& counts) {
    int empty = -1;
    for (int i = 0; i < static_cast<int>(counts.size()); ++i) {
        if (counts[static_cast<std::size_t>(i)] > 0) return -1;
        if (empty < 0) empty = i;
    }
    return empty;
}

}  // namespace rmre5
