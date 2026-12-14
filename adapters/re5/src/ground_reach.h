// Which of a map's spawn points a dog can walk to the players from (the user, 2026-12-14: "Dogs can spawn outside the normal
// map where only normal majini can climb"). The Mercenaries maps' points are where the game spawned its own enemies, some of
// them outside the walls where a Majini climbs in; a dog cannot climb. Their arcs carry no walk data (no waypoints), but the
// game's collision answers rays (engine::CastSegment), so the adapter learns it on the spot: where the players stood are
// stepping stones, the players' spots in an arena's first seconds the roots, and a point (or a stepping stone) is reached
// when a straight walk from one already reached passes: no wall at a dog's height and a floor all along. The director then
// sends the dogs only to reached points (rm::Director::SetGroundPoints). No game calls here: the walk's checks are a Probe.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_set>
#include <vector>

namespace rmre5::ground {

inline constexpr float kStoneSpacing = 300.0f;   // a new stepping stone once a player stands 3 m from every other
inline constexpr std::size_t kMaxStones = 400;
inline constexpr float kMaxWalk = 1500.0f;       // a straight walk at most 15 m across (22 rays at most)
inline constexpr float kStep = 60.0f;            // its rise at most a step ...
inline constexpr float kRisePerUnit = 0.75f;     // ... plus this per unit across (stairs)
inline constexpr float kWallLow = 50.0f;         // the wall checks' heights over the walk (a dog is about 70 cm tall)
inline constexpr float kWallHigh = 110.0f;
inline constexpr float kFloorEvery = 75.0f;      // a floor check this often along it, and at its end
inline constexpr float kFloorAbove = 70.0f;      // the floor within this above ...
inline constexpr float kFloorBelow = 250.0f;     // ... or this below the walk's line (a ramp's chord runs above it)
// Two floors in a row no further apart in height than this plus the stairs' rise: a ledge a dog cannot climb breaks it.
inline constexpr float kLedge = 40.0f;
// Two floor checks further apart in height than kLedge (stairs, or a ledge): looked at this often between them, where a
// ledge is one jump (a 90 cm one passed as stairs at 75 cm apart: the second read, 2026-12-14).
inline constexpr float kFineEvery = 15.0f;
inline constexpr double kRootSeconds = 3.0;      // the players' spots this soon after a match's first arena began are roots
inline constexpr double kGiveUpSeconds = 60.0;   // checked this long with no point reached: the director goes on as before
inline constexpr int kMaxUnanswered = 20;        // the collision query failed in this many calls in a row: no check (as before)

using Vec = std::array<float, 3>;

// The walk's checks against the game. wall: true when a wall stands across a..b (nullopt: the query did not answer).
// floor: the floor's height under (x, z) found by a ray from `top` down to `bottom` (nullopt: no floor there or no answer).
struct Probe {
    std::function<std::optional<bool>(const Vec& a, const Vec& b)> wall;
    std::function<std::optional<float>(float x, float top, float bottom, float z, bool& answered)> floor;
};

// One straight walk from `a` (reached) to `b`: within reach across and up, no wall at a dog's height, a floor all along.
// `unanswered` counts the queries that did not answer (the walk then fails).
inline bool WalkClear(const Vec& a, const Vec& b, const Probe& probe, long long& casts, int& unanswered) {
    const float dx = b[0] - a[0], dz = b[2] - a[2], dy = b[1] - a[1];
    const float across = std::sqrt(dx * dx + dz * dz);
    if (across > kMaxWalk || std::fabs(dy) > kStep + kRisePerUnit * across) return false;
    for (const float h : {kWallLow, kWallHigh}) {
        const Vec from{a[0], a[1] + h, a[2]}, to{b[0], b[1] + h, b[2]};
        ++casts;
        const auto wall = probe.wall(from, to);
        if (!wall) {
            ++unanswered;
            return false;
        }
        if (*wall) return false;
    }
    const int steps = std::max(1, static_cast<int>(std::ceil(across / kFloorEvery)));
    // The floor under the walk at `t` (0..1 along it); false: a gap, or no answer.
    const auto floorAt = [&](float t, float& h) {
        const float x = a[0] + dx * t, y = a[1] + dy * t, z = a[2] + dz * t;
        bool answered = true;
        ++casts;
        const auto floor = probe.floor(x, y + kFloorAbove, y - kFloorBelow, z, answered);
        if (!answered) ++unanswered;
        if (!floor) return false;
        h = *floor;
        return true;
    };
    float last = a[1];
    float lastT = 0.0f;
    for (int k = 1; k <= steps; ++k) {
        const float t = static_cast<float>(k) / static_cast<float>(steps);
        float h = 0.0f;
        if (!floorAt(t, h)) return false;
        if (std::fabs(h - last) > kLedge) {
            // Stairs or a ledge: every kFineEvery between the two, no jump above a step's.
            const float span = across * (t - lastT);
            const int fine = std::max(2, static_cast<int>(std::ceil(span / kFineEvery)));
            const float jump = kLedge + kRisePerUnit * span / static_cast<float>(fine);
            float before = last;
            for (int j = 1; j <= fine; ++j) {
                float f = h;
                if (j < fine && !floorAt(lastT + (t - lastT) * static_cast<float>(j) / static_cast<float>(fine), f)) return false;
                if (std::fabs(f - before) > jump) return false;  // a ledge
                before = f;
            }
        }
        last = h;
        lastT = t;
    }
    return true;
}

// One map's reach, kept while the same map (and points) is played.
class Reach {
public:
    // A new map (or its points changed): everything learnt is forgotten.
    void Reset(int mapKey, const std::vector<std::array<double, 3>>& points) {
        *this = Reach{};
        map_key_ = mapKey;
        for (const auto& p : points) items_.push_back(Item{{static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])}, true});
        spawn_points_ = points.size();
        source_ = points;
    }
    [[nodiscard]] bool Matches(int mapKey, const std::vector<std::array<double, 3>>& points) const {
        return map_key_ == mapKey && source_ == points;
    }
    [[nodiscard]] int map_key() const { return map_key_; }

    // A player standing at `pos`; `root` in an arena's first seconds (reached at once). A stepping stone when 3 m from every
    // other; a root that close to an unreached stone makes that one reached. True when something changed.
    bool Stand(const Vec& pos, bool root) {
        for (std::size_t i = spawn_points_; i < items_.size(); ++i) {
            Item& it = items_[i];
            const float dx = it.at[0] - pos[0], dz = it.at[2] - pos[2];
            if (dx * dx + dz * dz < kStoneSpacing * kStoneSpacing && std::fabs(it.at[1] - pos[1]) < kStep + kWallLow) {
                if (root && !it.reached) {
                    it.reached = true;
                    ++reached_stones_;
                    Changed();
                    return true;
                }
                return false;
            }
        }
        if (items_.size() - spawn_points_ >= kMaxStones) return false;
        items_.push_back(Item{pos, false, root});
        if (root) ++reached_stones_;
        Changed();
        return true;
    }

    // Checks walks while `more()` says so (the caller's time budget, asked before each item): for each unreached item, round
    // by round, the nearest reached one not tried with it yet. A round goes on in the next call where this one stopped.
    // Returns the walks checked (0: nothing left to try until a player stands somewhere new).
    int Work(const Probe& probe, const std::function<bool()>& more) {
        if (settled_ || broken()) return 0;
        int walks = 0;
        while (!items_.empty() && more()) {
            if (idle_ >= items_.size()) {
                settled_ = true;  // a whole round with nothing to try: idle until a player stands somewhere new
                break;
            }
            const std::size_t i = cursor_++ % items_.size();
            if (items_[i].reached) {
                ++idle_;
                continue;
            }
            const std::optional<std::size_t> from = NearestUntried(i);
            if (!from) {
                ++idle_;
                continue;
            }
            idle_ = 0;
            tried_.insert(Key(i, *from));
            ++walks;
            ++walks_;
            const int before = unanswered_;
            if (WalkClear(items_[*from].at, items_[i].at, probe, casts_, unanswered_)) {
                items_[i].reached = true;
                if (i < spawn_points_) {
                    ++reached_points_;
                } else {
                    ++reached_stones_;
                }
            }
            if (unanswered_ == before) {
                unanswered_ = 0;  // answered: the count is of failures in a row
            } else {
                // Not checked: tried again, and no more this call, so the failures in a row are calls (frames) in a row: one
                // frame without the collision world is no reason to stop checking (the second read, 2026-12-14).
                tried_.erase(Key(i, *from));
                break;
            }
        }
        return walks;
    }

    // The map's points a dog can walk from, in the map's own numbers.
    [[nodiscard]] std::vector<std::array<double, 3>> Points() const {
        std::vector<std::array<double, 3>> out;
        for (std::size_t i = 0; i < spawn_points_; ++i) {
            if (items_[i].reached) out.push_back(source_[i]);
        }
        return out;
    }
    [[nodiscard]] std::size_t reached_points() const { return reached_points_; }
    [[nodiscard]] std::size_t spawn_points() const { return spawn_points_; }
    [[nodiscard]] std::size_t stones() const { return items_.size() - spawn_points_; }
    [[nodiscard]] std::size_t reached_stones() const { return reached_stones_; }
    [[nodiscard]] long long walks() const { return walks_; }
    [[nodiscard]] long long casts() const { return casts_; }
    [[nodiscard]] bool broken() const { return unanswered_ >= kMaxUnanswered; }
    [[nodiscard]] bool rooted() const { return reached_stones_ > 0; }

private:
    struct Item {
        Vec at{};
        bool point = false;    // one of the map's spawn points (else a stepping stone)
        bool reached = false;
    };
    static std::uint64_t Key(std::size_t to, std::size_t from) { return (static_cast<std::uint64_t>(to) << 32) | from; }
    void Changed() {
        settled_ = false;
        idle_ = 0;
    }
    [[nodiscard]] std::optional<std::size_t> NearestUntried(std::size_t i) const {
        std::optional<std::size_t> best;
        float bestSq = kMaxWalk * kMaxWalk;
        const Vec& b = items_[i].at;
        for (std::size_t j = 0; j < items_.size(); ++j) {
            if (j == i || !items_[j].reached) continue;
            const Vec& a = items_[j].at;
            const float dx = b[0] - a[0], dz = b[2] - a[2];
            const float sq = dx * dx + dz * dz;
            if (sq > bestSq) continue;
            if (std::fabs(b[1] - a[1]) > kStep + kRisePerUnit * std::sqrt(sq)) continue;
            if (tried_.count(Key(i, j)) != 0) continue;
            best = j;
            bestSq = sq;
        }
        return best;
    }

    int map_key_ = -1;
    std::vector<Item> items_;  // the map's points first, then the stepping stones
    std::vector<std::array<double, 3>> source_;
    std::size_t spawn_points_ = 0;
    std::size_t reached_points_ = 0;
    std::size_t reached_stones_ = 0;
    std::size_t cursor_ = 0;
    std::unordered_set<std::uint64_t> tried_;
    long long walks_ = 0;
    long long casts_ = 0;
    int unanswered_ = 0;           // walks in a row the query did not answer
    std::size_t idle_ = 0;         // items in a row with nothing to try (a round, across calls)
    bool settled_ = false;
};

// What the director is told: the points reached, and whether it should still keep the dogs back while none are.
struct Verdict {
    bool checking = false;  // no point reached yet, still checking (the dogs wait; another enemy comes)
    bool use = false;       // hand the points over (else nothing: as before)
};
// `checkingFor`: seconds the map has been checked with a root and no point reached.
inline Verdict Judge(const Reach& reach, double checkingFor) {
    Verdict v;
    if (reach.broken() || reach.spawn_points() == 0 || !reach.rooted()) return v;  // no root yet: nothing can be reached
    if (reach.reached_points() > 0) {
        v.use = true;
        return v;
    }
    v.checking = checkingFor < kGiveUpSeconds;
    v.use = v.checking;
    return v;
}

}  // namespace rmre5::ground
