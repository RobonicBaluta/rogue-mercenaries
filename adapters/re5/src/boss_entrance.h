// The boss Jill's entrance (Discord #bug-reports "jill static in boss fight", raidmoderev2, 0.3.9b, 2026-12-17 23:16): her
// entrance, cEm84ActAppear, is the story's leap off the Monarch Room's balcony. Its motion (em84act 0x28, 223 frames: the "come
// here" wave, then a back flip) carries her root 5.5 m straight back and 6.5 m down; on a floor the floor stops the drop and
// she lands about 3.7 m behind where she stood (the tester's other entrances: 3.7 m in 4.2 s each). Its update (0x00947240)
// waits for that landing (the unit's +0x115C & 3) before its landing motion and her Wait. Spawned facing the player on the
// corridor point (1195, 1, -190), she flipped back past the floor's edge, dropped the whole 6.5 m (to -649), and waited for a
// landing that never came: the stuck rescue moved her back onto the floor 12 s in and she stood there in her entrance for
// three minutes, never attacking, never hurt, until the RUN card ended the arena.
//
// So a boss with such an entrance faces, as it spawns, a way with floor along that path behind it (the player's way first,
// then turned further and further from it); and the boss Jill still in her entrance well past its length is put back where
// she was placed if she fell under it, and handed to her brain (her Wait), as her entrance ends itself.
// Nightmare Jill's clone (uEm83) has an entrance too (cEm83ActAppear, em83act 0x32: 5.65 m straight back, no drop); it ends
// with its motion, not on a landing, so it never stands stuck, but it can slide off an edge: it faces the same way.
//
// Walls and stairs too (Discord #bug-reports "Jill Boss Has No-Clip, ban her! She's Cheating!", MrPatriot, 2026-12-19: "the
// flips she does when she spawns in, almost always gets her through a floor or wall"). Her flip goes through what stands behind
// her: their 0.3.9f Nightmare Jill (2026-12-18 17:55:17) was spawned on the Monarch Room's left staircase (-492, 147, -881)
// facing the player below, flipped back into the steps rising behind her (the point 2 m back, -604 251 -1055, is 1 m above her
// feet) and came out 4.4 s later at -719 1 -1246, on the hall's floor under the stairs. The floor rule alone (a floor within
// 1.5 m of her feet) let that way pass: the steps 1 m up and the hall's floor 1.5 m down both counted as floor. Now a way also
// needs nothing at her knees or chest along the whole path (two level casts), and the floor under it no more than a step above
// her feet and a metre below. A point with no such way (the stairs) is not where she spawns: the nearest of the map's points
// around it with a clear way is (EntrancePoints), and her entrance plays whole there. It is not cut short: its start takes her
// world collision away (0x0094DEF0 calls 0x0084D2A0(0): bit 0x400 of her +0x1944 off; the clone's start puts its gun away with
// 0x0092FCF0(0)) and only its update gives it back, never its end handler, so ending it at once could leave her walking
// through walls for the fight.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

#include <cmath>
#include <optional>
#include <string_view>

namespace rmre5::bossentrance {

/// A boss class's entrance: how far behind it the floor has to reach, and the checks along it.
struct Entrance {
    std::string_view cls;
    float reach;  // engine units behind it the floor is needed to
    float step;   // a floor check this far apart along it
};

/// The boss Jill lands about 3.7 m back (her root comes back down to the floor's height there): the floor to 4 m. The clone
/// slides the whole 5.65 m. Sixteen checks each (a quarter metre apart for her: a stair's edge rising between checks half a
/// metre apart slipped through in the staircase's test), so a gap narrower than a step can slip between them only.
inline constexpr Entrance kEntrances[] = {{"uEm84", 400.0f, 25.0f}, {"uEm83", 560.0f, 35.0f}};

inline const Entrance* EntranceOf(std::string_view cls) {
    for (const Entrance& e : kEntrances) {
        if (e.cls == cls) return &e;
    }
    return nullptr;
}

/// The floor under her path: no more than a step (kRise) above her feet, where she would flip into it, nor more than kDrop below
/// them (a drop she lands from). The steps of a staircase rising behind her are no floor to land on; down its steps or off its
/// side (the Monarch Room's hall is 1.5 m under her spawn on the stairs) she would tumble through its railing: a metre at most.
inline constexpr float kRise = 40.0f;
inline constexpr float kDrop = 100.0f;
inline bool FloorFits(float floorY, float feetY) { return floorY <= feetY + kRise && floorY >= feetY - kDrop; }

/// Nothing may stand in her path at these heights over her feet (her knees, her chest: a wall, a railing, stairs rising),
/// to her landing and her body's half width past it.
inline constexpr float kWallHeights[] = {60.0f, 150.0f};
inline constexpr float kBodyHalf = 50.0f;
inline float WallReach(const Entrance& e) { return e.reach + kBodyHalf; }

/// The level cast at height `h` over the feet at `pos`, along (bx, bz) (her path: a unit vector): from her body to past her
/// landing.
inline void WallSegment(const Entrance& e, const float pos[3], float bx, float bz, float h, float from[3], float to[3]) {
    const float reach = WallReach(e);
    from[0] = pos[0];
    from[1] = pos[1] + h;
    from[2] = pos[2];
    to[0] = pos[0] + bx * reach;
    to[1] = pos[1] + h;
    to[2] = pos[2] + bz * reach;
}

// ---- Another point when hers has no room -------------------------------------------------------------------------------------
/// The map's points tried in its place keep the director's rules for a boss's point (director.cpp PickPoint, PickPointFor):
/// PointRules::playerGap from every standing player (the map's min_player_distance, kPlayerGap at the least), on a boss map
/// within kSameLevel of its nearest player's height, and the caller's own `accept` (mod.cpp: a clear line to that player, no
/// trap spot, no small-only point); within kPointSearch of it, the nearest first, kPointTries at most (each is up to twelve
/// ways of casts, at a boss's spawn). (The second read, 2026-12-19: a balcony point 2.7 m over the hall, or one 7 m from the
/// player on a map whose points keep 10 m, passed the first rules.)
inline constexpr float kPointSearch = 1200.0f;
inline constexpr double kPlayerGap = 600.0;
inline constexpr double kSameLevel = 150.0;  // the director's (director.cpp)
inline constexpr std::size_t kPointTries = 8;

/// Two bosses that come together (Nightmare Jill and her clone, a boss and its hunter: one director tick picks both points
/// before either is put anywhere) are never put within kApart of each other: a spot a boss was put at moments ago (`taken`)
/// is no boss's point, its own included.
inline constexpr double kApart = 300.0;

struct PointRules {
    double playerGap = kPlayerGap;
    bool sameLevel = false;
    std::vector<std::array<double, 3>> taken;
};

inline double Distance(const std::array<double, 3>& p, double x, double y, double z) {
    return std::sqrt((p[0] - x) * (p[0] - x) + (p[1] - y) * (p[1] - y) + (p[2] - z) * (p[2] - z));
}

inline bool Taken(const PointRules& rules, double x, double y, double z) {
    return std::any_of(rules.taken.begin(), rules.taken.end(), [&](const std::array<double, 3>& s) { return Distance(s, x, y, z) < kApart; });
}

/// The standing player nearest to p across the floor; nullptr with none.
inline const std::array<double, 3>* NearestPlayer(const std::vector<std::array<double, 3>>& players, const std::array<double, 3>& p) {
    const std::array<double, 3>* best = nullptr;
    double bestD = 0.0;
    for (const auto& s : players) {
        const double d = std::hypot(s[0] - p[0], s[2] - p[2]);
        if (best == nullptr || d < bestD) {
            best = &s;
            bestD = d;
        }
    }
    return best;
}

/// `accept(point)` last, for the nearest first only (mod.cpp's casts a line to the player).
template <class Accept>
std::vector<std::size_t> EntrancePoints(const std::vector<std::array<double, 3>>& points, const float at[3],
                                        const std::vector<std::array<double, 3>>& players, const PointRules& rules, Accept accept) {
    std::vector<std::pair<double, std::size_t>> nearby;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& p = points[i];
        const double d = Distance(p, at[0], at[1], at[2]);
        if (d < 50.0 || d > kPointSearch) continue;  // its own point, or too far
        bool clear = true;
        for (const auto& pl : players) clear = clear && Distance(p, pl[0], pl[1], pl[2]) >= rules.playerGap;
        if (!clear || Taken(rules, p[0], p[1], p[2])) continue;
        const auto* nearest = NearestPlayer(players, p);
        if (rules.sameLevel && nearest != nullptr && std::fabs(p[1] - (*nearest)[1]) > kSameLevel) continue;
        nearby.emplace_back(d, i);
    }
    std::sort(nearby.begin(), nearby.end());
    std::vector<std::size_t> out;
    for (std::size_t k = 0; k < nearby.size() && out.size() < kPointTries; ++k) {
        if (accept(points[nearby[k].second])) out.push_back(nearby[k].second);
    }
    return out;
}

/// One point's check (mod.cpp CheckEntrance: the casts): `asked` false when there was no collision query.
struct Tried {
    bool asked = true;
    std::optional<float> facing;
};

/// The point it spawns at instead, and the way it faces there (`towards`: the way to its nearest player).
struct Placed {
    std::size_t index = 0;
    float facing = 0.0f;
    float towards = 0.0f;
};

/// The first of EntrancePoints with a way clear (`check(at, towards)`), each tried facing its nearest standing player
/// (`fallback` with none); nullopt: none has one, or no collision query (or its casts' budget spent: `check` says not asked).
/// `checked`: the points tried. A boss without an entrance put off a taken spot: a check that takes the player's way.
template <class Accept, class Check>
std::optional<Placed> PlaceElsewhere(const std::vector<std::array<double, 3>>& points, const float at[3], float fallback,
                                     const std::vector<std::array<double, 3>>& players, const PointRules& rules, Accept accept,
                                     Check check, int* checked = nullptr) {
    if (checked) *checked = 0;
    for (const std::size_t i : EntrancePoints(points, at, players, rules, accept)) {
        const auto& p = points[i];
        const float there[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
        const auto* nearest = NearestPlayer(players, p);
        const float towards = nearest != nullptr ? static_cast<float>(std::atan2((*nearest)[0] - p[0], (*nearest)[2] - p[2])) : fallback;
        if (checked) ++*checked;
        const Tried t = check(there, towards);
        if (!t.asked) return std::nullopt;
        if (t.facing) return Placed{i, *t.facing, towards};
    }
    return std::nullopt;
}

inline constexpr float kPi = 3.14159265358979f;
inline constexpr int kTurns = 12;  // 30 degrees apart: the player's way, then +-30, +-60 ... 180

/// The nth way to try (n from 0 to kTurns - 1): `towards` first, then 30 degrees either side, further each time, 180 last.
inline float Turned(float towards, int n) {
    const int k = (n + 1) / 2;
    const float side = (n % 2 == 1) ? 1.0f : -1.0f;
    float f = towards + side * static_cast<float>(k) * (kPi / 6.0f);
    while (f > kPi) f -= 2.0f * kPi;
    while (f <= -kPi) f += 2.0f * kPi;
    return f;
}

/// The way it faces: the first of the turns clear all along its entrance behind it. `blocked(bx, bz)` says whether something
/// stands in the path along (bx, bz) (a unit vector) at its knees or chest (WallReach long), checked first; `floorBehind(x, z)`
/// whether there is a floor at (x, z) that fits (FloorFits). Facing f looks along (sin f, cos f) (director.h
/// SpawnSpec::facing), so its entrance goes along (-sin f, -cos f). nullopt: no way is clear.
template <class FloorBehind, class Blocked>
std::optional<float> PickFacing(const Entrance& e, float x, float z, float towards, FloorBehind floorBehind, Blocked blocked,
                                int* turnsTried = nullptr) {
    for (int n = 0; n < kTurns; ++n) {
        if (turnsTried) *turnsTried = n + 1;
        const float f = Turned(towards, n);
        const float bx = -std::sin(f), bz = -std::cos(f);
        if (blocked(bx, bz)) continue;
        bool floor = true;
        for (float d = e.step; floor && d <= e.reach + 0.5f; d += e.step) floor = floorBehind(x + bx * d, z + bz * d);
        if (floor) return f;
    }
    return std::nullopt;
}

/// The floor alone (nothing in the way anywhere).
template <class FloorBehind>
std::optional<float> PickFacing(const Entrance& e, float x, float z, float towards, FloorBehind floorBehind, int* turnsTried = nullptr) {
    return PickFacing(e, x, z, towards, floorBehind, [](float, float) { return false; }, turnsTried);
}

/// Degrees between two facings (0..180), for the log.
inline float DegreesApart(float a, float b) {
    float d = std::fabs(a - b);
    while (d > 2.0f * kPi) d -= 2.0f * kPi;
    if (d > kPi) d = 2.0f * kPi - d;
    return d * 180.0f / kPi;
}

// ---- Her entrance overdue -------------------------------------------------------------------------------------------------
/// Her entrance takes about 4.3 s (the tester's: 4.23, 4.25, 4.26 s from cEm84ActAppear to her next action); past this, with
/// the world running and her motion playing, it waits for a landing that is not coming. Her motion held (the mod's HoldStill:
/// a Wesker's transformation scene holds every enemy 4 s, a big Uroboros hit 0.7 s; the game's own freezes) is not counted.
inline constexpr double kOverdue = 7.0;

/// The seconds a tick adds to her entrance: none while the world is paused or her body's motion is held (layer 0 at speed 0),
/// and at most half a second for one tick (a hitch is no time she played).
inline double LiveSeconds(double dt, bool paused, float motionSpeed) {
    if (paused || !(motionSpeed > 0.0f) || !(dt > 0.0)) return 0.0;
    return dt < 0.5 ? dt : 0.5;
}
/// Fallen under the point she was placed at by more than this: put back there first (her drop is 6.5 m).
inline constexpr float kUnder = 250.0f;
/// Her Wait refused: asked again this often, this many times.
inline constexpr double kRetry = 1.0;
inline constexpr int kTries = 5;

/// The boss Jill's entrance: "cEm84ActAppear".
inline bool InEntrance(std::string_view action) { return action == "cEm84ActAppear"; }

/// What to do with her entrance: nothing yet, or end it (handing her to her Wait), after putting her back on her floor first
/// when she fell under it.
enum class Step { Wait, End, PutBackAndEnd };

/// `live`: the seconds of her entrance with the world running; `y`, `placedY`: her height and the point she was placed at
/// (spawned, or moved by a rescue) when known; `tries`: her Wait asked for so far, `sinceTry`: seconds since the last ask.
inline Step Next(double live, bool placedKnown, float y, float placedY, int tries, double sinceTry) {
    if (live < kOverdue || tries >= kTries || (tries > 0 && sinceTry < kRetry)) return Step::Wait;
    return placedKnown && y < placedY - kUnder ? Step::PutBackAndEnd : Step::End;
}

}  // namespace rmre5::bossentrance
