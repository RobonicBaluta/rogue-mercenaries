#pragma once

// Twin Fury's bullets on a boss (the user, 2026-12-14: "abilities don't deal damage to bosses"; the rebuilt moves' hit test
// took its targets from EnemiesNear, which leaves the boss out). A bullet that reaches the boss deals its damage until the
// move has taken its share of the boss's health (one use); after that it still stops on the boss and deals nothing. A spin
// at 450 a bullet for 7 s would otherwise end a fight on its own.
#include <algorithm>
#include <cmath>
#include <string_view>

namespace rmre5::twinboss {

// The share of a boss's health one use of a move may take: the spin (the ultimate, 20 kills) a fifth, the sweep and the
// stream a twelfth, the slide (two charges) a sixteenth.
inline double ShareOf(std::string_view kind) {
    if (kind == "smg_spin") return 0.20;
    if (kind == "smg_slide") return 0.0625;
    return 1.0 / 12.0;  // dual_smg (the sweep), smg_stream, anything else
}

// What one bullet deals the boss: its `damage`, at most what is left of the use's share once `dealt` went in.
inline int BulletDamage(int damage, int dealt, int bossMax, double share) {
    if (damage <= 0 || bossMax <= 0 || share <= 0.0) return 0;
    const int cap = std::max(1, static_cast<int>(std::lround(static_cast<double>(bossMax) * share)));
    return std::clamp(cap - std::max(0, dealt), 0, damage);
}

}  // namespace rmre5::twinboss
