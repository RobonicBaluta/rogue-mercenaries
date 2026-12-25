// Supply crates (the Ammo on Bosses workshop, 2026-12-10; the user's ask: "A way to get ammo, like reloading a weapon when you
// have no ammo on bosses or something"). Their answers: C, supply crates in the arena ("When a player runs dry, an ammo crate
// drops at one of the map's chest spots, marked on screen with its distance"); taking it is B, "press, stand still" (break the
// crate, then stand still for take_seconds; a hit cancels it and you get nothing that time, the crate stands again); the
// rounds are for a gun you carry drawn at random (B, as Aheri's drops) by Scavenger's amounts per gun class (A); whenever
// you're dry (A); boss fights for everyone plus a run-only perk for every arena (B, Supply Line); Sheva's Scavenger takes a
// crate twice as fast (A); the screen stays quiet (C): no OUT OF AMMO message, only the crate's marker and the take's bar.
//
// What a crate is in the game: the Mercenaries time statue (uOm0100) a run already places as its chests (world::PlaceChest),
// at a map chest spot the arena's chests leave free. Breaking it (the knife does) starts the take. This header holds the rules
// with no game pointers, so the tests can reach them (tests/test_supply_crates.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace rmre5::supply {

// One grid cell: its item and count (a gun's count is the rounds in its magazine).
struct Cell {
    std::uint32_t id = 0;
    int count = 0;
};

inline bool IsGun(std::uint32_t id) { return (id >> 8) == 1; }

// Dry: at least one gun takes rounds (`ammoOf(gun)` not 0: the rocket launcher, the knife and the longbow take none), every
// such gun's magazine is empty, and none of the rounds they take are in the case. A player without such a gun is never dry.
template <class AmmoOf>
bool IsDry(const std::vector<Cell>& grid, AmmoOf ammoOf) {
    std::vector<std::uint32_t> rounds;
    for (const Cell& c : grid) {
        if (!IsGun(c.id)) continue;
        const std::uint32_t ammo = ammoOf(c.id);
        if (ammo == 0) continue;
        if (c.count > 0) return false;
        rounds.push_back(ammo);
    }
    if (rounds.empty()) return false;
    for (const Cell& c : grid) {
        if (c.count > 0 && !IsGun(c.id) && std::find(rounds.begin(), rounds.end(), c.id) != rounds.end()) return false;
    }
    return true;
}

// A gun the player carries that takes rounds: the rounds item and its class (rm::WeaponCategoryName).
struct Gun {
    std::uint32_t ammo = 0;
    std::string category;
};

// The rounds a crate gives.
struct Gift {
    std::uint32_t ammo = 0;
    int count = 0;
    std::string category;
};

// The crate's rounds: one of `guns` drawn by `roll` (0 <= roll < 1), every gun as likely, and its class's count from
// `rounds` (class -> rounds). A gun whose class has no count (or a count of 0) is never drawn. None: no gun to draw.
template <class Rounds>
std::optional<Gift> PickGift(const std::vector<Gun>& guns, const Rounds& rounds, double roll) {
    std::vector<Gift> can;
    for (const Gun& gun : guns) {
        if (gun.ammo == 0) continue;
        const auto it = rounds.find(gun.category);
        if (it == rounds.end() || it->second <= 0) continue;
        can.push_back({gun.ammo, it->second, gun.category});
    }
    if (can.empty()) return std::nullopt;
    const double r = std::clamp(roll, 0.0, 1.0);
    const std::size_t i = std::min(can.size() - 1, static_cast<std::size_t>(r * static_cast<double>(can.size())));
    return can[i];
}

using Point = std::array<double, 3>;

inline double Distance(const Point& a, const Point& b) {
    const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Where a crate drops: one of the map's chest `spots` that is not `taken` (the arena's chests, the other crates), drawn by
// `roll` among those between `min_distance` and `max_distance` (engine units, 100 a metre) of the player, so it is a walk but
// not across the whole map. None of those: the nearest free spot past min_distance; none of those either: the farthest free
// spot. None: every spot taken.
inline std::optional<std::size_t> PickSpot(const std::vector<Point>& spots, const std::vector<bool>& taken, const Point& player,
                                           double min_distance, double max_distance, double roll) {
    std::vector<std::size_t> band, past, free;
    for (std::size_t i = 0; i < spots.size(); ++i) {
        if (i < taken.size() && taken[i]) continue;
        free.push_back(i);
        const double d = Distance(spots[i], player);
        if (d < min_distance) continue;
        past.push_back(i);
        if (d <= max_distance) band.push_back(i);
    }
    if (!band.empty()) {
        const double r = std::clamp(roll, 0.0, 1.0);
        return band[std::min(band.size() - 1, static_cast<std::size_t>(r * static_cast<double>(band.size())))];
    }
    const auto by = [&](bool nearest, const std::vector<std::size_t>& from) {
        return *std::min_element(from.begin(), from.end(), [&](std::size_t a, std::size_t b) {
            const double da = Distance(spots[a], player), db = Distance(spots[b], player);
            return nearest ? da < db : da > db;
        });
    };
    if (!past.empty()) return by(true, past);
    if (!free.empty()) return by(false, free);
    return std::nullopt;
}

// The take (the user's "press, stand still"): it started at `started` with the player at `at` and `hp` health, and lasts
// `seconds`. Each frame it is Running, Done, or cancelled: Moved (the player left `still_radius` of where they stood),
// Hit (their health went down) or Down (dead).
enum class Step { Running, Done, Moved, Hit, Down };

struct Take {
    double started = 0.0;
    double seconds = 3.0;
    Point at{};
    int hp = 0;
};

inline Step StepTake(const Take& t, double now, const Point& pos, int hp, double still_radius) {
    if (hp <= 0) return Step::Down;
    if (hp < t.hp) return Step::Hit;
    const double dx = pos[0] - t.at[0], dz = pos[2] - t.at[2];
    if (std::sqrt(dx * dx + dz * dz) > still_radius) return Step::Moved;
    return now - t.started >= t.seconds ? Step::Done : Step::Running;
}

// How far the take is (0..1), for its bar.
inline double TakeShare(const Take& t, double now) {
    if (t.seconds <= 0.0) return 1.0;
    return std::clamp((now - t.started) / t.seconds, 0.0, 1.0);
}

inline const char* StepName(Step s) {
    switch (s) {
        case Step::Running: return "running";
        case Step::Done: return "done";
        case Step::Moved: return "moved";
        case Step::Hit: return "hit";
        case Step::Down: return "down";
    }
    return "?";
}

// Where crates drop: a boss arena for everyone, any arena with the Supply Line perk. Online's: online_supply.h's CratesOnline
// (each PC its own player's, online_supply_drive.inc); `online` here is always false.
inline bool CratesHere(bool enabled, bool boss_arena, bool everywhere_perk, bool online) {
    return enabled && !online && (boss_arena || everywhere_perk);
}

// The take's length for a build (SkinBuild::supply_take_mult: Sheva's Scavenger 0.5), never under a quarter second.
inline double TakeSeconds(double take_seconds, double build_mult) { return std::max(0.25, take_seconds * build_mult); }

// ---- Boss arenas (the Better Resupply on Bosses workshop, 2026-12-25) ----------------------------------------------------
// MrPatriot's ask (Discord #suggestions): "we really need to get at least one full stack of ammo ... I get 10 handgun ammo ->
// I shoot it -> Boss suffers 1%-3% damage -> Repeat at least 35 times ... even unfair when you have to risk being still in
// the middle of the action". His log that day: 16 crates in 9 minutes took 43% of Nightmare Jill. The user's answers: a
// crate holds a handgun stack's worth for any gun (B: 50 handgun rounds, the same worth at the shop's prices for the others,
// economy.json supply_crates.boss.rounds); it comes once you're running low (B: what your guns and case hold is worth less
// than a quarter of a crate); it lands away from the boss (C: among the free spots 6 to 20 m from you, the one farthest from
// the boss); the take stays 3 s standing still and the gun stays one you carry at random; Sheva's Scavenger crates hold half
// again as much (SkinBuild::supply_rounds_mult). Normal arenas with Supply Line keep their crates as they were.

// What a player's rounds are worth in crates: for each kind of rounds their guns take, the rounds in those guns' magazines
// and in the case, over a crate's count of that kind (`crateOf(gun)`: its class's count; the larger when two classes share
// rounds, SMG and machine gun). A kind no crate gives (0) is left out. None: no gun that takes rounds a crate gives (such a
// player is never low, as a player with no such gun is never dry).
template <class AmmoOf, class CrateOf>
std::optional<double> CratesLeft(const std::vector<Cell>& grid, AmmoOf ammoOf, CrateOf crateOf) {
    struct Kind {
        std::uint32_t ammo = 0;
        int crate = 0;
        long long rounds = 0;
    };
    std::vector<Kind> kinds;
    for (const Cell& c : grid) {
        if (!IsGun(c.id)) continue;
        const std::uint32_t ammo = ammoOf(c.id);
        const int crate = ammo != 0 ? crateOf(c.id) : 0;
        if (crate <= 0) continue;
        auto it = std::find_if(kinds.begin(), kinds.end(), [&](const Kind& k) { return k.ammo == ammo; });
        if (it == kinds.end()) it = kinds.insert(kinds.end(), Kind{ammo, crate, 0});
        it->crate = std::max(it->crate, crate);
        it->rounds += std::max(0, c.count);
    }
    if (kinds.empty()) return std::nullopt;
    for (const Cell& c : grid) {
        if (IsGun(c.id) || c.count <= 0) continue;
        for (Kind& k : kinds) {
            if (k.ammo == c.id) k.rounds += c.count;
        }
    }
    double left = 0.0;
    for (const Kind& k : kinds) left += static_cast<double>(k.rounds) / static_cast<double>(k.crate);
    return left;
}

// Running low: what is left is worth less than `share` of a crate. A share of 0 or less never is (the dry rule stands then).
inline bool IsLow(const std::optional<double>& left, double share) { return share > 0.0 && left.has_value() && *left < share; }

// Where a boss arena's crate drops: among the free spots between `min_distance` and `max_distance` of the player, the one
// farthest from the nearest of `bosses` (the arena's boss, a Nightmare's second, a boss's add that is a boss itself). No boss
// standing, or no free spot in that band: PickSpot's rule out to `fallback_max` (the other crates' 30 m), drawn by `roll`.
inline std::optional<std::size_t> PickSpotAway(const std::vector<Point>& spots, const std::vector<bool>& taken, const Point& player,
                                               const std::vector<Point>& bosses, double min_distance, double max_distance,
                                               double fallback_max, double roll) {
    std::optional<std::size_t> best;
    double bestGap = -1.0;
    if (!bosses.empty()) {
        for (std::size_t i = 0; i < spots.size(); ++i) {
            if (i < taken.size() && taken[i]) continue;
            const double d = Distance(spots[i], player);
            if (d < min_distance || d > max_distance) continue;
            double gap = std::numeric_limits<double>::max();
            for (const Point& b : bosses) gap = std::min(gap, Distance(spots[i], b));
            if (gap > bestGap) {
                bestGap = gap;
                best = i;
            }
        }
    }
    if (best) return best;
    return PickSpot(spots, taken, player, min_distance, std::max(fallback_max, min_distance), roll);
}

// A crate's count for a build (SkinBuild::supply_rounds_mult: Sheva's Scavenger 1.5), rounded up, never under 1.
inline int GiftCount(int count, double build_mult) {
    if (count <= 0) return 0;
    const double m = std::isfinite(build_mult) && build_mult > 0.0 ? build_mult : 1.0;
    return std::max(1, static_cast<int>(std::ceil(static_cast<double>(count) * m - 1e-9)));
}

}  // namespace rmre5::supply
