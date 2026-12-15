#pragma once

// El Gigante's Cuts as numbers (bingo_units.cpp). The mod's own: the parasite on his back has 2,000 health, each press of the
// Cut takes 100 of it, a climb 20 presses at most, and at 0 he dies, so the first full climb would end a boss. The user's pick
// ("quarter"): each climb takes a quarter of his health, three at most. So the parasite is kept full, at far more than the mod
// gives it (a rocket at his open back would end him too), and the presses are counted from what it loses; only a climb that has
// the rest of him left to take may empty it. No Windows, no game: the tests run it.

#include <algorithm>
#include <cmath>

namespace rmre5::bingocuts {

inline constexpr int kPressTakes = 100;   // of the parasite's health
inline constexpr int kPresses = 20;       // in one climb
inline constexpr int kParasite = 30000;  // kept at (an int16; the mod itself takes 2,000 in a climb at most)

struct Rules {
    int maxHp = 0;
    double share = 0.25;
    int cuts = 3;
};

/// A climb's state. Feed it the parasite's health once a tick and write back what it says.
struct Climbs {
    Rules rules;
    bool climbing = false;
    bool last = false;   // this climb may end him
    int presses = 0;     // in this climb
    int taken = 0;       // of his health, in this climb
    int done = 0;        // climbs that cut

    int PerPress() const { return std::max(1, static_cast<int>(std::ceil(rules.maxHp * rules.share / kPresses))); }
    int PerClimb() const { return std::max(1, static_cast<int>(std::lround(rules.maxHp * rules.share))); }
    bool MayClimb() const { return done < rules.cuts; }
};

struct Step {
    int damage = 0;      // take this from him now (never his last point: the mod's death or a shot does that)
    int parasite = -1;   // write this to the parasite's health and counter (-1: leave it)
    bool cutDone = false;
    bool finish = false;  // a shot at his open back took the last of him: the parasite dies, and he with it (the mod's death)
};

/// One tick. `onBack`: a player is on his back now; `hp`: his health; `parasite`: its health as read; `was`: as last written or
/// read. Shots at the parasite while nobody climbs come out as damage too, his last point included (`shot`).
inline Step Tick(Climbs& c, bool onBack, int hp, int parasite, int was) {
    Step s;
    const int lost = std::max(0, was - parasite);
    if (onBack && !c.climbing) {
        c.climbing = true;
        c.presses = c.taken = 0;
        c.last = hp <= c.PerClimb();
        if (c.last) {
            const int need = std::clamp(static_cast<int>(std::ceil(static_cast<double>(hp) / c.PerPress())), 1, kPresses);
            s.parasite = need * kPressTakes;
        } else {
            s.parasite = kParasite;
        }
        return s;
    }
    if (c.climbing) {
        if (lost > 0) {
            const int n = (lost + kPressTakes - 1) / kPressTakes;
            c.presses += n;
            s.damage = std::clamp(n * c.PerPress(), 0, std::max(0, hp - 1));
            if (!c.last) {
                s.damage = std::min(s.damage, std::max(0, c.PerClimb() - c.taken));
                s.parasite = kParasite;
            }
            c.taken += s.damage;
        }
        if (!onBack) {
            c.climbing = false;
            if (c.presses > 0 && parasite > 0) {
                // Thrown off or done: a Cut is a whole one (the last one only what it took).
                if (!c.last) {
                    const int rest = std::clamp(c.PerClimb() - c.taken, 0, std::max(0, hp - s.damage - 1));
                    s.damage += rest;
                    c.taken += rest;
                }
                ++c.done;
                s.cutDone = true;
            }
            if (parasite > 0) s.parasite = kParasite;
        }
        return s;
    }
    if (lost > 0 && hp > 0) {
        s.finish = parasite <= 0 || lost >= hp;
        if (!s.finish) {
            s.damage = lost;
            s.parasite = kParasite;
        }
    } else if (parasite != kParasite && parasite > 0) {
        s.parasite = kParasite;
    }
    return s;
}

}  // namespace rmre5::bingocuts
