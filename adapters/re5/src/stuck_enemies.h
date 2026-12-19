// Enemies stuck or out of reach, and spawns that never show (moved from mod.cpp's RescueStuckEnemies and
// DetectEnemyDeaths 2026-12-09 so the tests run them; online's host uses the same rules, M11b A3).
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

#include "boss_armor.h"

namespace rmre5 {

// ---- One stuck far away -------------------------------------------------------------------------------------------------
// A Majini that has not seen the player stands where it is (its search circle can be 5 m), so "unmoved 12 s, 9 m away"
// moved idle enemies about all the time: "is it normal for enemies to teleport all over the map? ... pretty much any time
// the enemy wasn't right in front of me" (a player's report, 2026-11-18). Now an enemy stands unmoved kStuckSeconds, and
// only while the fight is quiet (nothing died for kQuietBeforeMoves), before it is moved; one move at a time, kMoveSpacing
// apart. A boss after kBossStuckSeconds.
inline constexpr double kStuckCheckEvery = 0.5;
inline constexpr double kStuckSeconds = 30.0;
inline constexpr double kQuietBeforeMoves = 20.0;  // no kill for this long before a stuck one is moved
inline constexpr double kMoveSpacing = 6.0;        // seconds between two moves (bosses aside)
inline constexpr double kBossStuckSeconds = 8.0;
inline constexpr double kRescueSpacing = 15.0;     // seconds between two moves of one enemy (a pull aside)
inline constexpr float kStuckMove = 150.0f;        // moved less than this ...
inline constexpr float kStuckFar = 900.0f;         // ... while farther than this from the player
// One of the last kLastEnemies, with no kill for kLastEnemiesQuiet and kLastEnemiesFar away, is pulled in.
inline constexpr int kLastEnemies = 3;
inline constexpr double kLastEnemiesQuiet = 25.0;
inline constexpr float kLastEnemiesFar = 1500.0f;
// One of the last back where it was after this many moves is finished (never a boss): a Licker in a campaign area went back
// to the same spot after every move, the last enemy 51 m away, and the arena never ended (user playtest 2026-11-05, s310).
inline constexpr int kFailedWarpsToFinish = 2;
inline constexpr double kCannotMoveSpacing = 5.0;
// The very last enemy came "too close" and moved "too much" (the user, 2026-11-18: the Mines' crawler): a pull's point is at
// least this far from the player. Its steps (wait, one pull, finished) are lone_enemy.h's.
inline constexpr float kLonePullMin = 1200.0f;

// Standing unmoved far from every player: `stillFor` seconds at its spot, the fight quiet `quietFor` (a boss: its own time,
// the fight's quiet aside). Never the very last one (`lone`: lone_enemy.h's rule). One still down in the water it started in
// (`inWater`: rm::Director::InWater) at any distance: under the huts it stands close by and out of reach.
inline bool StuckFar(bool lone, bool boss, float away, double quietFor, double stillFor, bool inWater = false) {
    if (lone || (away <= kStuckFar && !inWater)) return false;
    return boss ? stillFor > kBossStuckSeconds : quietFor > kQuietBeforeMoves && stillFor > kStuckSeconds;
}

// ---- A boss in the fight ----------------------------------------------------------------------------------------------------
// The boss Jill is a gunner: she stands 10 to 20 m off and fires (her sweep, her aim, her roll and burst), and "still" 8 s
// while she fought she was moved as a stuck one the moment the player looked away: three times in a tester's Nightmare Jill
// (Discord "Jill Boss Has No-Clip, ban her! She's Cheating!", MrPatriot, 0.3.9f, 2026-12-18 17:55:42 in her aim after a sweep,
// 17:56:07 in her roll and burst while poisoned and losing health, 17:56:27 mid-sweep): "she teleported mid-attack". A boss
// with nothing between it and the nearest player (a level cast at body height) that was hurt within kBossStuckSeconds or
// attacked within kBossAttackMemory (her sweep comes every 10 s, her bursts 1.4 s apart at most: between them she waits or
// turns) is in the fight: its stillness starts over. One behind a wall still goes, hurt or not (a poison's stacks tick until
// death; its fire hits the wall).
inline constexpr double kBossAttackMemory = 12.0;

enum class BossFight { Out, Hurt, Attacking };

inline BossFight BossInFight(double unhurtFor, double sinceAttack, bool openToPlayer) {
    if (!openToPlayer) return BossFight::Out;
    if (unhurtFor < kBossStuckSeconds) return BossFight::Hurt;
    if (sinceAttack < kBossAttackMemory) return BossFight::Attacking;
    return BossFight::Out;
}

// A boss's attack: the boss Jill's (boss_armor.h: her kicks, slide, sweep, roll and burst, dash, and her aim and shots); any
// other boss's by its action's name (cEm..ActAtck..., ...Attack...).
inline bool BossAttacking(std::string_view cls, std::string_view action) {
    if (cls == "uEm84") return bossarmor::Attack(action) || bossarmor::FocusedFire(action);
    return action.find("Atck") != std::string_view::npos || action.find("Attack") != std::string_view::npos;
}

// One of the last few, quiet and far: comes nearer (never a boss, never the very last).
inline bool Straggler(bool lone, bool boss, int remaining, double quietFor, float away) {
    return !lone && !boss && remaining <= kLastEnemies && quietFor > kLastEnemiesQuiet && away > kLastEnemiesFar;
}

// One of the last that cannot be moved (back where it was after kFailedWarpsToFinish moves): finished so the arena ends.
inline bool CannotBeMoved(int failedWarps, int remaining, bool boss, double sinceRescue) {
    return failedWarps >= kFailedWarpsToFinish && remaining <= kLastEnemies && !boss && sinceRescue >= kCannotMoveSpacing;
}

// A move now: stuck, a straggler or the last one's pull; a pull any time, the others kRescueSpacing after this enemy's last
// move, and (bosses aside) kMoveSpacing after anyone's.
inline bool MoveDue(bool stuck, bool straggler, bool pull, bool boss, double sinceRescue, double sinceAnyMove) {
    if (!stuck && !straggler && !pull) return false;
    if (!pull && sinceRescue < kRescueSpacing) return false;
    return boss || sinceAnyMove >= kMoveSpacing;
}

// ---- A dog stuck outside --------------------------------------------------------------------------------------------------
// The user (2026-12-14, the Enemy issues workshop, "do now"): "If a dog doesn't get any closer to either of you for 10 seconds
// and can't reach you, it's moved in out of view, like a stuck enemy but sooner." A ground-bound one (the dogs: they cannot
// climb what a Majini climbs) that came no nearer to any standing player by kNearerBy for kGroundStuckSeconds, with a wall at
// its height between it and every standing player for the last kWalledSeconds of them, is moved as a stuck one is (out of
// sight, MoveDue's spacing), the fight's quiet aside. Never a boss; never one being hurt (it is in the fight), nor one this
// close (kGroundStuckNear: a dog circling before it bites).
inline constexpr double kGroundStuckSeconds = 10.0;
inline constexpr double kWalledSeconds = 2.0;
inline constexpr float kNearerBy = 100.0f;
inline constexpr float kGroundStuckNear = 300.0f;
inline constexpr float kDogHeight = 50.0f;  // the wall cast's height over its feet and the players'

struct GroundClosing {
    bool started = false;
    float closest = 0.0f;       // its nearest to a player since closerAt
    double closerAt = 0.0;      // the last time it came kNearerBy nearer (or was hurt, or moved)
    double walledSince = -1.0;  // < 0: no wall between it and the players at the last ask

    // Each check: its distance to the nearest standing player, and whether it was hurt since the last check.
    void Step(float away, bool hurt, double now) {
        if (!started || hurt || away < closest - kNearerBy) {
            started = true;
            closest = away;
            closerAt = now;
            walledSince = -1.0;
        }
    }
    [[nodiscard]] double NoNearerFor(double now) const { return started ? now - closerAt : 0.0; }
    // Whether to cast for walls this check: kWalledSeconds before the rule can hold, every check from then.
    [[nodiscard]] bool AskWalls(bool groundBound, bool boss, float away, double now) const {
        return groundBound && !boss && away > kGroundStuckNear && NoNearerFor(now) >= kGroundStuckSeconds - kWalledSeconds;
    }
    void Walled(bool walled, double now) {
        if (!walled) walledSince = -1.0;
        else if (walledSince < 0.0) walledSince = now;
    }
    [[nodiscard]] double WalledFor(double now) const { return walledSince < 0.0 ? 0.0 : now - walledSince; }
    [[nodiscard]] bool Stuck(bool groundBound, bool boss, float away, double now) const {
        return groundBound && !boss && away > kGroundStuckNear && NoNearerFor(now) >= kGroundStuckSeconds && WalledFor(now) >= kWalledSeconds;
    }
    // Moved: its wait starts over from where it was put.
    void Moved() { started = false; walledSince = -1.0; }
};

// ---- One fallen out of the map --------------------------------------------------------------------------------------------
// The dogs (uEm30) drop through the floor and go on hunting the player from far under it (a tester's 0.3.7c-0.3.7f logs,
// 2026-12-11/12, Discord "enemy outside the map": dogs at heights -18691 to -93890 on maps whose points sit between -400 and
// 1800). The rescues' distances and the last enemies' markers are flat, so one right under the player read "9 m": the very
// last waited a minute to be finished, and two of them were never moved at all (the arena ended from the RUN card, rated C).
// One this far under the map's lowest point and under every standing player is moved back at once (one at a time, as every
// move); fallen again, or with no point to go to, it is finished so the arena can end (the game's own Majini die of a fall).
// Never a boss (the Uroboros goes under the floor on purpose).
inline constexpr double kFellBelow = 3000.0;  // 30 m under the floor
inline constexpr double kOnMapBand = 250.0;   // its last spot on the map: no more than 2.5 m under the floor
inline constexpr int kFallsToFinish = 2;      // the second fall finishes it

// The height the map's floor ends at: its lowest spawn point or standing player, whichever is lower (none: no floor known).
inline bool MapFloor(const std::vector<std::array<double, 3>>& points, const std::vector<std::array<double, 3>>& players, double& floor) {
    bool any = false;
    for (const auto* list : {&points, &players}) {
        for (const auto& p : *list) {
            if (!any || p[1] < floor) floor = p[1];
            any = true;
        }
    }
    return any;
}

// Under the floor by more than kFellBelow: out of the map.
inline bool FellOut(bool boss, double y, double floor) { return !boss && y < floor - kFellBelow; }

// Still on the map (its last spot there is kept for the fall's log line).
inline bool OnMap(double y, double floor) { return y >= floor - kOnMapBand; }

enum class OutOfMapStep { Wait, Move, Finish };

// A fallen enemy's step: its first fall a move back (once a move is due: kMoveSpacing after anyone's), the next one finished
// (`falls`: its falls before this one). A move with no point to go to finishes it too (mod.cpp).
inline OutOfMapStep OutOfMapNext(int falls, double sinceAnyMove) {
    if (falls + 1 >= kFallsToFinish) return OutOfMapStep::Finish;
    return sinceAnyMove >= kMoveSpacing ? OutOfMapStep::Move : OutOfMapStep::Wait;
}

// The fall's rule has an enemy for kFallTries steps (a move back, then finish tries kCannotMoveSpacing apart); one still
// standing after them (its damage refused) goes back to the stuck and last ones' rules, whose last-one finish keeps trying
// (the second read, 2026-12-13: past the steps it was dropped for good, and the arena could never end).
inline constexpr int kFallTries = kFallsToFinish + 2;
inline bool FallRuleOwns(int falls) { return falls < kFallTries; }

// ---- Spots enemies stood stuck at -----------------------------------------------------------------------------------------
// On the Port (stage 204) the same few dead ends caught one enemy after another, some right at a director point, and 94 moves
// in two arenas did not end it (user playtest 2026-11-07): no enemy is moved to, nor preferably spawned at, a point near one.
inline constexpr double kTrapRadius = 400.0;  // 4 m
inline constexpr std::size_t kMaxTrapSpots = 64;

struct TrapSpots {
    std::vector<std::array<double, 3>> spots;

    [[nodiscard]] bool Near(const std::array<double, 3>& p) const {
        for (const auto& t : spots) {
            const double dx = p[0] - t[0], dy = p[1] - t[1], dz = p[2] - t[2];
            if (dx * dx + dy * dy + dz * dz < kTrapRadius * kTrapRadius) return true;
        }
        return false;
    }
    // Notes a new spot (not one near a known spot, at most kMaxTrapSpots a match); true when noted.
    bool Note(const std::array<double, 3>& p) {
        if (Near(p) || spots.size() >= kMaxTrapSpots) return false;
        spots.push_back(p);
        return true;
    }
    void Clear() { spots.clear(); }
    [[nodiscard]] std::size_t size() const { return spots.size(); }
};

// ---- A spawn that never shows ---------------------------------------------------------------------------------------------
// A spawned director unit can be removed before it ever has valid health or appears in the engine's enemy list; then no
// track reports its disappearance and the director keeps one live ticket forever (a split-screen arena stuck at one enemy,
// 0.3.1c, 2026-11-25). Missing kMissingSpawnGrace seconds, it is counted dead.
inline constexpr double kMissingSpawnGrace = 2.0;

// `missingSince` < 0: seen (listed or tracked); else when it was first missed.
inline bool SpawnNeverShowed(bool listed, bool tracked, double missingSince, double now) {
    return !listed && !tracked && missingSince >= 0.0 && now - missingSince >= kMissingSpawnGrace;
}

}  // namespace rmre5
