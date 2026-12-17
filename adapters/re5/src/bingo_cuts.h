#pragma once

// El Gigante's fight as numbers (bingo_units.cpp; the user's answers on "Things I've Noticed", 2026-12-16). His health goes in
// four parts: shots anywhere take `shot` of it (15%) and he kneels; his parasites come out, die, and a climb cuts `cut` of it
// (35%); the same again, and the second climb ends him. Until a climb his bar stands at the mark however big the gun ("split").
// How much shooting it is has nothing to do with how much health that takes: `kneel` times his full health in damage, half that
// when the climb was missed (`retry`), which takes no health a second time. A rocket is all of it at once ("pq-rocket").
//
// The mod's own climb: the parasite on his back has 2,000 health, each press takes 100 of it, a climb 20 presses at most, and
// at 0 he dies. So the parasite is kept full, at far more than that, and the presses are counted from what it loses; only a
// climb that has the rest of him left to take may empty it. No Windows, no game: the tests run it.
//
// His open back from the ground (the user, 2026-12-17: "it should also count as the cut, till' the marked hp"): shots and the
// flame at the parasite on his back while nobody climbs cut him too, as far as this round's Cut goes and no further; a Cut
// from the ground costs as much damage as the shooting that brought him down (`kneel`; a rocket is all of it, as a rocket is
// all the shooting), what it took stays for the next time his back opens, and a climb then takes only the rest (nothing once
// the ground's is whole, till he is up: NextRound). The last round's takes him to his last point, and the parasite's
// emptying ends him (Project Bingo's own death, as under the knife).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rmre5::bingocuts {

inline constexpr int kPressTakes = 100;  // of the parasite's health
inline constexpr int kPresses = 20;      // in one climb
inline constexpr int kParasite = 30000;  // the one on his back is kept at (an int16; the mod itself takes 2,000 in a climb at most)

struct Rules {
    int maxHp = 0;
    double shot = 0.15;
    double cut = 0.35;
    double kneel = 0.8;
    double retry = 0.5;
    int parasite = 1000;  // the health of each parasite on his front (the mod's 8,000)

    /// His health per point of damage at his open back from the ground: a whole Cut for a kneel's shooting.
    double BackRate() const { return kneel > 0.0 ? cut / kneel : 1.0; }
};

/// Where his bar stops for a climb, as shares of his health, the last one first met last; -1: none.
inline std::array<float, 4> Marks(const Rules& r) {
    std::array<float, 4> out{-1.0f, -1.0f, -1.0f, -1.0f};
    double at = 1.0;
    for (float& mark : out) {
        at -= r.shot;
        if (at <= 0.005) break;
        mark = static_cast<float>(at);
        at -= r.cut;
        if (at <= 0.005) break;
    }
    return out;
}

/// The shooting. Feed it every damage he would take; it says how much of his health that is.
struct Shooting {
    Rules rules;
    int round = 0;        // climbs that cut
    bool costs = true;    // this round's shooting takes health (not again after a missed climb)
    double need = 0.0;    // the damage until he kneels, when this round began
    double left = 0.0;    // ... and now

    void Begin(const Rules& r) {
        rules = r;
        round = 0;
        costs = true;
        need = left = std::max(1.0, r.maxHp * r.kneel);
    }
    /// The shares of his health this round's shooting starts at and stops at.
    double Top() const { return std::max(0.0, 1.0 - round * (rules.shot + rules.cut)); }
    double Mark() const { return std::max(0.0, Top() - rules.shot); }
    int MarkHp() const { return std::max(1, static_cast<int>(std::lround(rules.maxHp * Mark()))); }
    bool Kneels() const { return left <= 0.0; }

    struct Taken {
        int health = 0;      // of his health
        int counted = 0;     // of the damage, for the numbers the player sees
        bool kneels = false; // this one brings him down
    };
    Taken Take(double damage, int hp, bool rocket) {
        Taken t;
        if (damage <= 0.0 || left <= 0.0) return t;
        const double take = rocket ? left : std::min(damage, left);
        left -= take;
        if (left < 0.5) left = 0.0;  // no shot for what rounding leaves
        t.counted = static_cast<int>(std::lround(std::min(damage, 32000.0)));
        t.kneels = left <= 0.0;
        if (costs) {
            const int top = static_cast<int>(std::lround(rules.maxHp * Top()));
            const int to = t.kneels ? MarkHp() : MarkHp() + static_cast<int>(std::ceil((top - MarkHp()) * left / need));
            t.health = std::max(0, hp - std::max(1, to));
        }
        return t;
    }
    /// He is up again. `cut`: a climb cut him; else it was missed.
    void Rise(bool cut) {
        if (cut) ++round;
        costs = cut;
        need = left = std::max(1.0, rules.maxHp * rules.kneel * (cut ? 1.0 : rules.retry));
    }
};

/// A climb's state. Feed it the parasite's health once a tick and write back what it says.
struct Climbs {
    Rules rules;
    bool climbing = false;
    bool last = false;   // this climb may end him
    int presses = 0;     // in this climb
    int taken = 0;       // of his health, in this climb
    int done = 0;        // Cuts, a climb's or the ground's
    int ground = 0;      // of his health, taken from the ground toward this round's Cut (Ground); whole till NextRound
    double owed = 0.0;   // ... and what smaller hits left over, under a point

    int PerPress() const { return std::max(1, static_cast<int>(std::ceil(rules.maxHp * rules.cut / kPresses))); }
    int PerClimb() const { return std::max(1, static_cast<int>(std::lround(rules.maxHp * rules.cut))); }
    /// The climb that has the rest of him left to take (a hand's breadth over counts: what rounding leaves).
    bool Last(int hp) const { return hp <= PerClimb() + std::max(1, rules.maxHp / 100); }
    /// What is left of this round's Cut for a climb, after the ground's share.
    int ClimbRoom() const { return std::max(0, PerClimb() - ground - taken); }
    /// He is up again after a Cut: the next round's ground begins at nothing.
    void NextRound() {
        ground = 0;
        owed = 0.0;
    }
};

struct Step {
    int damage = 0;      // take this from him now (never his last point: the mod's death does that)
    int parasite = -1;   // write this to the parasite's health and counter (-1: leave it)
    bool cutDone = false;
};

/// One tick. `onBack`: a player is on his back now; `hp`: his health; `parasite`: its health as read; `was`: as last written or
/// read. The parasite is full again whenever nobody climbs: what shots at it took then is the ground's (Ground).
inline Step Tick(Climbs& c, bool onBack, int hp, int parasite, int was) {
    Step s;
    const int lost = std::max(0, was - parasite);
    if (onBack && !c.climbing) {
        c.climbing = true;
        c.presses = c.taken = 0;
        c.last = c.Last(hp);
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
                s.damage = std::min(s.damage, c.ClimbRoom());
                s.parasite = kParasite;
            }
            c.taken += s.damage;
        }
        if (!onBack) {
            c.climbing = false;
            if (c.presses > 0 && parasite > 0 && !c.last && (c.taken > 0 || c.ClimbRoom() > 0)) {
                // Thrown off or done: a Cut is a whole one. The last one takes only what it took, and he goes on: not a Cut yet.
                // None when the ground's Cut was whole before it (a climb begun as it ended): this round has nothing left.
                const int rest = std::clamp(c.ClimbRoom(), 0, std::max(0, hp - s.damage - 1));
                s.damage += rest;
                c.taken += rest;
                ++c.done;
                c.ground = 0;
                c.owed = 0.0;
                s.cutDone = true;
            }
            if (parasite > 0) s.parasite = kParasite;
        }
        return s;
    }
    if (parasite != kParasite && parasite > 0) s.parasite = kParasite;
    return s;
}

struct GroundStep {
    int damage = 0;        // take this from him now (never his last point)
    bool cutDone = false;  // this round's Cut is whole
    bool kills = false;    // the last round's is: empty the parasite on his back, its death ends him
};

/// `damage` at his open back from the ground while nobody climbs and before this round's Cut is whole (the caller's to know:
/// his back open, no Cut yet while he is down); `rocket`: one reached it, the whole Cut at once. See the head of this file.
inline GroundStep Ground(Climbs& c, int hp, double damage, bool rocket = false) {
    GroundStep g;
    if (c.climbing || hp <= 0 || (!(damage > 0.0) && !rocket)) return g;
    c.owed += rocket ? 1e9 : damage * c.rules.BackRate();
    const int want = static_cast<int>(std::min(c.owed, 1e9));
    if (c.Last(hp)) {
        g.damage = std::clamp(want, 0, std::max(0, hp - 1));
        c.owed -= g.damage;
        g.kills = hp - g.damage <= 1;
        if (g.kills) c.owed = 0.0;
        return g;
    }
    g.damage = std::clamp(want, 0, std::min(std::max(0, c.PerClimb() - c.ground), std::max(0, hp - 1)));
    c.owed -= g.damage;
    c.ground += g.damage;
    if (c.ground >= c.PerClimb()) {
        c.ground = c.PerClimb();  // whole till he is up (NextRound): a climb now takes nothing
        c.owed = 0.0;
        ++c.done;
        g.cutDone = true;
    }
    return g;
}

/// The weapon of a hit, from its attack class (the hit's +0xA4: 0x07 in front, the game item behind it); 0: not a weapon's.
inline std::uint32_t WeaponOf(std::uint32_t attack) { return (attack >> 24) == 7u ? (attack >> 8) & 0xFFFFu : 0u; }
inline bool IsRocket(std::uint32_t item) { return item == 0x010Du || item == 0x0138u; }
/// What kills both parasites on his front at once: a flash grenade or any explosion (grenades, mines, rockets, the grenade
/// launcher's rounds).
inline bool KillsParasites(std::uint32_t item) {
    return item == 0x0106u || item == 0x0107u || item == 0x0108u || item == 0x010Au || item == 0x010Cu || IsRocket(item) ||
           (item >= 0x0125u && item <= 0x0127u) || (item >= 0x0139u && item <= 0x013Bu);
}
/// He is on his knees before the parasites come out: one thrown then counts as they come, but not the blast that brought him
/// down, whose pieces still arrive.
inline constexpr double kOwnBlast = 0.5;
inline bool CountsForLater(double sinceKneel) { return sinceKneel >= kOwnBlast; }

}  // namespace rmre5::bingocuts
