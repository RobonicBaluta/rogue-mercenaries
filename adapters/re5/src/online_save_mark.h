// Which point of an online run a save is at, as one number (the Online: what broke workshop, 2026-12-20: "the run is saved
// the moment an arena is cleared, and a rejoin comes back to that same reward"). A save is made before an arena (since
// 2026-11-30) or as one is won; both PCs go on only from the same one. The number travels where the arena's alone did: the
// run card's "kept", the host's lobby value and its partner's comparison. An arena's own number is its mark, as before; the
// save of its win is that plus 500.
#pragma once

#include <string>

namespace rmre5::savemark {

inline constexpr int kWon = 500;

inline int Of(int arena, bool won) { return arena <= 0 || arena >= kWon ? 0 : arena + (won ? kWon : 0); }
inline bool Won(int mark) { return mark > kWon; }
inline int Arena(int mark) { return Won(mark) ? mark - kWon : mark > 0 && mark < kWon ? mark : 0; }
// The later point of the run of the two (arena 3 < arena 3 won < arena 4).
inline bool Before(int a, int b) { return Arena(a) != Arena(b) ? Arena(a) < Arena(b) : !Won(a) && Won(b); }

// "ARENA 3", "ARENA 3'S REWARD": the menus' and the lobby's.
inline std::string Label(int mark) { return "ARENA " + std::to_string(Arena(mark)) + (Won(mark) ? "'S REWARD" : ""); }
// A guest one save ahead of its host goes on from either: "ARENA 3 OR 4", "ARENA 3'S REWARD OR ARENA 4".
inline std::string Either(int a, int b) {
    if (Before(b, a)) return Either(b, a);
    return Label(a) + " OR " + (Won(a) || Won(b) ? Label(b) : std::to_string(Arena(b)));
}
// "arena 3", "arena 3's reward": the log's and the lines'.
inline std::string Name(int mark) { return "arena " + std::to_string(Arena(mark)) + (Won(mark) ? "'s reward" : ""); }
// What CONTINUE ONLINE RUN does from it: "starts arena 3 again", "goes back to arena 3's reward".
inline std::string GoesOn(int mark) { return Won(mark) ? "goes back to " + Name(mark) : "starts " + Name(mark) + " again"; }

}  // namespace rmre5::savemark
