// A boss's kill that keeps holding its fallen victim (2026-11-29, a tester's split-screen run of 2026-11-28 on s304):
// U-8's grab (cEm43ActCatch) turns into cEm43ActCatchKill once its claw lands, and the held player's cEm43ActCatchKill_Pl
// plays the kill (0x008D1770: U-8's own motion list, then health 0). CatchKill itself has no end (its update 0x008CE950
// only plays its sound): the game ends the match there. In a co-op run the fall is held back while the other player
// stands, so U-8 stood in it holding the fallen player for 95 s and was shot from 15737 to 0 without a move. Once the
// victim is down and the kill has played, the boss starts `after` and fights on.
#pragma once

#include <optional>
#include <string_view>

namespace rmre5 {

struct HeldKill {
    const char* cls;
    const char* action;  // the kill
    const char* after;   // started once it lets go
    double played;       // seconds the kill takes to play (the victim read 0 health at most 5.1 s in)
};

inline constexpr HeldKill kHeldKills[] = {
    {"uEm43", "cEm43ActCatchKill", "cEm43ActWait", 6.0},
};

// A kill still running this long lets go whatever its victim reads.
inline constexpr double kHeldKillLongest = 12.0;

inline const HeldKill* FindHeldKill(std::string_view cls, std::string_view action) {
    for (const HeldKill& k : kHeldKills) {
        if (cls == k.cls && action == k.action) return &k;
    }
    return nullptr;
}

// Whether a boss `heldFor` seconds into `kill` lets go: its victim is down (health 0 or less) and the kill has played,
// or it has held kHeldKillLongest. `victimHp` is empty when the victim cannot be read.
inline bool HeldKillEnds(const HeldKill& kill, double heldFor, std::optional<int> victimHp) {
    if (heldFor >= kHeldKillLongest) return true;
    return heldFor >= kill.played && victimHp.has_value() && *victimHp <= 0;
}

}  // namespace rmre5
