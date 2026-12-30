#pragma once

// Nemesis as a boss (desk nemesis-as-a-boss; the user's answers on the workshop, 2026-12-25,
// https://claude.ai/artifact/XozXw3sDXawYUGbiRVD2rR): "Three acts, as RE3". Act 1 his gatling, armored; a knee and a supply case;
// act 2 rockets between his bursts, his laser on one of you first ("A red line from him settles on one of you for 2 s, then the
// blast lands where it points. Duck behind cover and it hits the cover"); a knee and a case again; act 3 the hunt, enraged and
// faster: "if you lose him he comes back right behind you". His Nightmare: rockets and the hunt from the first second. A rocket of
// a player's takes him to his next knee.
//
// The pure part: his tuning (EconomyConfig::Nemesis' boss block, a Nightmare's over it), the act from the knees he has had, the
// rocket's steps (aim, lock, fire) and the hunt's (lost, when he may come back, where). The game side is nemesis_fight.inc, the
// partner's PC's online_nemesis.h. No engine, no transport.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "rm/director.h"

namespace rmre5::nemesis {

/// His numbers (economy.json nemesis.boss.tuning, content_loader.cpp kBossTuningKeys), with the workshop's when one is left out.
struct Tuning {
    int rocketsFrom = 1;           // the act his rockets start in (0 the first)
    double rocketEvery = 10.0;     // seconds between rockets in that act ...
    double rocketEveryLast = 7.0;  // ... and in his last
    double aimSeconds = 2.0;       // his laser on a player before the blast ...
    double lockSeconds = 0.6;      // ... the last of it locked where it points
    double radius = 350.0;         // the blast's reach (engine units, cm)
    double damage = 0.3;           // the share of a player's health it takes
    int huntFrom = 2;
    double huntLostSeconds = 6.0;  // out of everyone's sight this long ...
    double huntFar = 2000.0;       // ... or this far from the nearest player
    double behindNear = 800.0, behindFar = 1200.0;  // where he comes back: this far behind a player
    double huntEvery = 15.0;       // at most once in this many seconds
    int armoredUntil = 1;          // armored in the acts before this one ...
    double armorShare = 0.6;       // ... a hit taking this share of its damage
    int enrageFrom = 2;
    double enrageSpeed = 1.3;
    bool rocketKnee = true;        // a player's rocket takes him to his next knee
    bool supplyCase = true;        // a supply case at each knee
};

inline double Number(const rm::MapBoss& boss, const char* key, std::size_t i, double fallback) {
    const auto it = boss.tuning.find(key);
    return it != boss.tuning.end() && it->second.size() > i ? it->second[i] : fallback;
}

inline Tuning TuningOf(const rm::MapBoss& boss) {
    Tuning t;
    const auto act = [&](const char* key, int fallback) { return static_cast<int>(std::lround(Number(boss, key, 0, fallback))); };
    t.rocketsFrom = act("rockets_from", t.rocketsFrom);
    t.rocketEvery = Number(boss, "rocket_every", 0, t.rocketEvery);
    t.rocketEveryLast = Number(boss, "rocket_every", 1, t.rocketEveryLast);
    t.aimSeconds = Number(boss, "rocket_aim", 0, t.aimSeconds);
    t.lockSeconds = std::min(t.aimSeconds, Number(boss, "rocket_aim", 1, t.lockSeconds));
    t.radius = Number(boss, "rocket_radius", 0, t.radius);
    t.damage = Number(boss, "rocket_damage", 0, t.damage);
    t.huntFrom = act("hunt_from", t.huntFrom);
    t.huntLostSeconds = Number(boss, "hunt_lost_seconds", 0, t.huntLostSeconds);
    t.huntFar = Number(boss, "hunt_far", 0, t.huntFar);
    t.behindNear = Number(boss, "hunt_behind", 0, t.behindNear);
    t.behindFar = std::max(t.behindNear, Number(boss, "hunt_behind", 1, t.behindFar));
    t.huntEvery = Number(boss, "hunt_every", 0, t.huntEvery);
    t.armoredUntil = act("armored_until", t.armoredUntil);
    t.armorShare = Number(boss, "armor_share", 0, t.armorShare);
    t.enrageFrom = act("enrage_from", t.enrageFrom);
    t.enrageSpeed = Number(boss, "enrage_speed", 0, t.enrageSpeed);
    t.rocketKnee = Number(boss, "rocket_knee", 0, 1.0) >= 0.5;
    t.supplyCase = Number(boss, "supply_case", 0, 1.0) >= 0.5;
    return t;
}

/// His act from the knees he has had (`index`: the phase he went down in, `down`: still on it): the act before the knee
/// while he is down, the next once he is up.
inline int ActOf(int index, bool down) { return std::max(0, down ? index : index + 1); }
/// ... from his phases (`phases`: MapBoss phases) and those the run has left (RunController::BossPhasesLeft: the knees to come;
/// the one he is on counts as used).
inline int ActFromLeft(int phases, int left, bool down) {
    const int used = std::clamp(phases - left, 0, std::max(0, phases));
    return std::max(0, down ? used - 1 : used);
}
/// The acts are his knees plus one (MapBoss phases); the last is `acts - 1`.
inline int LastAct(const rm::MapBoss& boss) { return static_cast<int>(boss.phases.size()); }

inline bool Rockets(const Tuning& t, int act) { return act >= t.rocketsFrom; }
inline bool Hunts(const Tuning& t, int act) { return act >= t.huntFrom; }
inline bool Armored(const Tuning& t, int act) { return act < t.armoredUntil; }
inline bool Enraged(const Tuning& t, int act) { return act >= t.enrageFrom; }
inline double RocketEvery(const Tuning& t, int act, int lastAct) { return act >= lastAct ? t.rocketEveryLast : t.rocketEvery; }

/// The banner an act starts with (the workshop's p-line: "a banner names each act as it starts: ROCKETS, THE HUNT"); "" none.
inline std::string ActBanner(const Tuning& t, int act) {
    const bool rockets = Rockets(t, act) && !Rockets(t, act - 1);
    const bool hunt = Hunts(t, act) && !Hunts(t, act - 1);
    if (rockets && hunt) return "ROCKETS AND THE HUNT";
    if (rockets) return "ROCKETS";
    if (hunt) return "THE HUNT";
    return {};
}

// ---- the rocket ---------------------------------------------------------------------------------------------------------
enum class Aim : std::uint8_t { None, Aiming, Locked };

struct Rocket {
    Aim aim = Aim::None;
    double nextAt = -1.0;  // when the next aim starts (-1: not planned yet)
    double since = 0.0;    // the aim began
    int seat = 0;          // whose player it is on
};

enum class RocketStep { None, Aim, Lock, Fire, Drop };

/// One tick of his rockets: `armed` while his act fires them and he is up and fighting (not down, not held); `now` the arena's
/// clock. Aim: pick a player and start the line; Lock: the line stops following; Fire: the blast lands where it points; Drop: an
/// aim given up (he went down, the act ended). The first rocket of an act comes half a wait after it starts.
inline RocketStep Advance(Rocket& r, const Tuning& t, int act, int lastAct, bool armed, double now) {
    const double every = RocketEvery(t, act, lastAct);
    if (!armed || !Rockets(t, act)) {
        const bool had = r.aim != Aim::None;
        r.aim = Aim::None;
        r.nextAt = -1.0;
        return had ? RocketStep::Drop : RocketStep::None;
    }
    if (r.nextAt < 0.0) r.nextAt = now + every * 0.5;
    switch (r.aim) {
        case Aim::None:
            if (now < r.nextAt) return RocketStep::None;
            r.aim = Aim::Aiming;
            r.since = now;
            return RocketStep::Aim;
        case Aim::Aiming:
            if (now - r.since < t.aimSeconds - t.lockSeconds) return RocketStep::None;
            r.aim = Aim::Locked;
            return RocketStep::Lock;
        case Aim::Locked:
            if (now - r.since < t.aimSeconds) return RocketStep::None;
            r.aim = Aim::None;
            r.nextAt = now + std::max(0.5, every - t.aimSeconds);
            return RocketStep::Fire;
    }
    return RocketStep::None;
}

inline constexpr float kGunHeight = 130.0f;   // his gatling's muzzle above his feet ...
inline constexpr float kGunForward = 70.0f;   // ... and ahead of him, toward whom he aims
inline constexpr float kChestHeight = 100.0f; // a player's chest above their feet: where the line points
inline constexpr float kBeforeCover = 30.0f;  // a blast stopped by cover lands this far before it, on his side
inline constexpr float kCaseOut = 90.0f;      // his supply case: this far from his feet, toward the nearest player

/// His gun, toward the one he aims at (`boss`, `target`: their feet).
inline std::array<float, 3> GunPoint(const std::array<float, 3>& boss, const std::array<float, 3>& target) {
    const float dx = target[0] - boss[0], dz = target[2] - boss[2];
    const float d = std::hypot(dx, dz);
    const float ux = d > 1.0f ? dx / d : 0.0f, uz = d > 1.0f ? dz / d : 0.0f;
    return {boss[0] + ux * kGunForward, boss[1] + kGunHeight, boss[2] + uz * kGunForward};
}
/// The point his line settles on: a player's chest.
inline std::array<float, 3> ChestOf(const std::array<float, 3>& feet) { return {feet[0], feet[1] + kChestHeight, feet[2]}; }

/// Where his rocket lands: where the line points (`to`), or, when something stands in its way (`hit`: where the line meets it),
/// a little before that on his side ("Duck behind cover and it hits the cover").
inline std::array<float, 3> Landing(const std::array<float, 3>& from, const std::array<float, 3>& to, const std::array<float, 3>* hit) {
    if (hit == nullptr) return to;
    const float dx = (*hit)[0] - from[0], dy = (*hit)[1] - from[1], dz = (*hit)[2] - from[2];
    const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (d <= kBeforeCover) return from;
    const float k = (d - kBeforeCover) / d;
    return {from[0] + dx * k, from[1] + dy * k, from[2] + dz * k};
}

/// His supply case's spot: beside his feet, toward the nearest player (`player`: their feet; none: in front of him on +z).
inline std::array<float, 3> CaseSpot(const std::array<float, 3>& boss, const std::array<float, 3>* player) {
    float ux = 0.0f, uz = 1.0f;
    if (player != nullptr) {
        const float dx = (*player)[0] - boss[0], dz = (*player)[2] - boss[2];
        const float d = std::hypot(dx, dz);
        if (d > 1.0f) {
            ux = dx / d;
            uz = dz / d;
        }
    }
    return {boss[0] + ux * kCaseOut, boss[1], boss[2] + uz * kCaseOut};
}

/// The share of a player's health a blast at `blast` takes from one standing at `player` (feet): `damage` within `radius` across
/// the floor and less than 2.5 m above or below, nothing farther.
inline double BlastShare(const Tuning& t, const std::array<float, 3>& blast, const std::array<float, 3>& player) {
    const double dx = player[0] - blast[0], dz = player[2] - blast[2], dy = player[1] - blast[1];
    if (dx * dx + dz * dz > t.radius * t.radius || std::fabs(dy) >= 250.0) return 0.0;
    return t.damage;
}

// ---- the hunt -----------------------------------------------------------------------------------------------------------
// A normal camera covers this PC. Every standing remote player's facing covers their own view.
template <class Visible>
inline bool SeenByGuest(const std::vector<std::uintptr_t>& units, std::uintptr_t local, Visible visible) {
    for (std::size_t i = 0; i < units.size(); ++i)
        if (units[i] && units[i] != local && visible(i)) return true;
    return false;
}

struct Hunt {
    double lostSince = -1.0;  // out of everyone's sight since (-1: seen)
    double lastAt = -1.0e9;   // he came back last
};

/// One tick of the hunt: `seen` whether any player may see him now, `nearest` his distance to the nearest player. True when he
/// should come back behind one now (the caller moves him, then calls Came). `armed` false (down, held): the hunt starts over.
/// `busy` (his rocket's laser on a player): he does not come back now, but the time he has been lost runs on (in his last act a
/// rocket comes every 7 s with 2 s of aim, so a lost clock started over by each aim would never reach 6 s).
inline bool HuntDue(Hunt& h, const Tuning& t, int act, bool armed, bool busy, bool seen, double nearest, double now) {
    if (!armed || !Hunts(t, act)) {
        h.lostSince = -1.0;
        return false;
    }
    if (seen) h.lostSince = -1.0;
    else if (h.lostSince < 0.0) h.lostSince = now;
    if (busy || now - h.lastAt < t.huntEvery) return false;
    const bool lost = h.lostSince >= 0.0 && now - h.lostSince >= t.huntLostSeconds;
    return lost || nearest > t.huntFar;
}
inline void Came(Hunt& h, double now) {
    h.lastAt = now;
    h.lostSince = -1.0;
}

/// A spot for his return: one of the map's points (walkable ground), `behindNear`..`behindFar` from the player, out of every
/// player's view (`hidden`), the one most behind the player (the player's facing `fx`, `fz`). -1: none fits.
inline int BehindPoint(const Tuning& t, const std::vector<std::array<double, 3>>& points, const std::array<float, 3>& player, float fx,
                       float fz, const std::vector<bool>& hidden) {
    int best = -1;
    double bestScore = 0.0;
    const double len = std::hypot(fx, fz);
    const double ux = len > 0.0 ? fx / len : 0.0, uz = len > 0.0 ? fz / len : 1.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (i < hidden.size() && !hidden[i]) continue;
        const double dx = points[i][0] - player[0], dz = points[i][2] - player[2];
        const double d = std::hypot(dx, dz);
        if (d < t.behindNear || d > t.behindFar || std::fabs(points[i][1] - player[1]) > 300.0) continue;
        const double behind = -(dx * ux + dz * uz) / d;  // 1 straight behind, -1 straight ahead
        if (behind < 0.0) continue;
        if (best < 0 || behind > bestScore) {
            best = static_cast<int>(i);
            bestScore = behind;
        }
    }
    return best;
}

}  // namespace rmre5::nemesis
