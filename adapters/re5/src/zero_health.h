// Enemies at zero health still standing (2026-11-22, moved from mod.cpp's DriveZeroHealth 2026-12-09 so the tests run it).
// The flamethrower's flame (and the game's damage with reactions off) takes health outside a hit, and only the hit that
// kills starts a death: a Majini at zero drops when its current action ends (a walk never does), the other classes walk on
// (Popokarimu did after SubHp, 2026-11-08). One at zero for kZeroHealthGrace doing anything but dying gets its death: a
// Majini its blow-away reaction, any other class the death in its own action table (DieNormal, else Die, else Dead);
// kZeroHealthTakeOut on and still not dying, it is taken out (it was counted dead at zero already). A player's hold (the
// neck snap, Excella's finisher, up to 440 frames) ends in the enemy's death by itself: it is left kHoldGrace (the user's
// style run, 2026-12-03: HUNK's three neck snaps were blown away 1 s in).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace rmre5 {

inline constexpr double kZeroHealthGrace = 1.0;
inline constexpr double kHoldGrace = 8.0;          // in a player's hold (kill_credit.h)
inline constexpr double kZeroHealthTakeOut = 5.0;  // after its death was asked, still not dying: taken out

// An action that is a death already (or no action any more). The Reaper's blown-apart death, cEm34ActDisrupted (start
// 0x008A6300: its health 0 through vtable +0x10C, +0x1910 set, its pieces uEm3402/3403), is one: a tester's rocket kill
// (2026-12-12 17:22:35) had cEm34ActDie started over it a second later ("still in cEm34ActDisrupted 1 s at zero").
inline bool DyingAction(std::string_view action) {
    if (action.empty()) return true;
    for (const char* d : {"Die", "Dead", "Death", "Erase", "Flyoff", "HeadExplosion", "Disrupted"}) {
        if (action.find(d) != std::string_view::npos) return true;
    }
    return false;
}

// A unit the mod counted dead at zero health seen again at `hp` of `max` (`deadMax` its maximum when it was counted,
// `sameClass` its class then): health 1 is the game's floor, uEnemy::OnHit's damage (ApplyDamage 0x009DEA50, and 0x009DEE50)
// setting an enemy at zero back to 1 when it may not die then, so it is the same unit come back (the Very Invisible Reaper,
// 2026-12-12: a Reaper the Overcharge bolt took to zero was at 1 of 1500 after a blast, uncounted, and its grab killed).
// Full health is another unit at that address, or the game's own next form (a Majini's plaga at 3000 of 3000).
inline bool BackFromZero(int hp, int max, int deadMax, bool sameClass) {
    return sameClass && hp == 1 && max > 1 && max == deadMax;
}

// A death action's rank in a unit's action table: 0 DieNormal, 1 Die, 2 Dead (not a head's), 99 none.
inline int DeathActionRank(std::string_view name) {
    if (name.find("DieNormal") != std::string_view::npos) return 0;
    if (name.find("Die") != std::string_view::npos) return 1;
    if (name.find("Dead") != std::string_view::npos && name.find("Head") == std::string_view::npos) return 2;
    return 99;
}

// The best death in an action table: its index, -1 without one.
inline int BestDeathAction(const std::vector<std::string>& names) {
    int best = -1, bestRank = 99;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const int rank = DeathActionRank(names[i]);
        if (rank < bestRank) {
            best = static_cast<int>(i);
            bestRank = rank;
        }
    }
    return best;
}

enum class ZeroHealthStep { Wait, StartDeath, TakeOut };

// One enemy `atZeroFor` seconds at zero health, in `action` (`held`: a player's hold), `canReact` (not holding the player,
// climbing or jumping), its death asked already (`tried`).
inline ZeroHealthStep ZeroHealthStepFor(double atZeroFor, bool held, std::string_view action, bool canReact, bool tried) {
    const double grace = held ? kHoldGrace : kZeroHealthGrace;
    if (DyingAction(action) || !canReact || atZeroFor < grace) return ZeroHealthStep::Wait;
    if (!tried) return ZeroHealthStep::StartDeath;
    return atZeroFor >= grace + kZeroHealthTakeOut ? ZeroHealthStep::TakeOut : ZeroHealthStep::Wait;
}

}  // namespace rmre5
