#pragma once
// How far a move that carries a player along a line (Claire's Biker Charge, Wesker's dash, lunge, dodge and kick, Uroboros's
// surge and leap, Krauser's ride, the Cobra Chain's glide; mod.cpp ClearDistance) may take them: as far as they could walk it
// (Discord #bug-reports "out of bounds with claire dodge" 1587297118916448372, Mew, 0.4.0d, 2026-12-29).
//
// The mod puts the player along the line itself (engine::WarpUnit), past the game's own collision, so the line is checked first.
// Until 0.4.0d that check was one cast at the chest (1.1 m over the feet) that only a "wall" bit stopped, and a floor at the
// line's end (within 1.5 m of the feet, else shortened in fifths): a railing under the chest, anything the cast hit without that
// bit (the Ship Deck's charges logged `clear (flags 1)`), the top of a railing taken for the floor (it is within 1.5 m) or a gap
// along the line let her through (Mew's run on the Ship Deck: `charge 2.8 of 7.0 m (clear (flags 0), floor at 40 percent)`).
//
// Now the line is walked in steps of kStep at most (ground_reach.h walks a dog's way the same way):
// - the floor at each step's end (water is no floor: the cast goes on under it), within a stair's climb of the last one;
// - two floors in a row further apart than kLedge (stairs, or a ledge): the floor looked at every kFineEvery between them,
//   where a jump over kJump is a ledge, up or down (the top of a railing, a crate, a table or a ledge is no floor);
// - across each step, along its floor: casts at the shins, the knees and the chest, where anything but water stands in the way.
// The walk stops kWallMargin before a cast's hit and kEdgeMargin back from a floor it may not go to; its end is cast on the
// floor. A gap narrower than a step is stepped over.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace rmre5::movepath {

inline constexpr float kStep = 60.0f;        // the line is walked in steps of this at most
inline constexpr int kMostSteps = 24;        // so no line is walked further than 14.4 m (Krauser's ride at Lv 2: 12 m)
inline constexpr float kShins = 30.0f;       // the casts across a step, this far over its floor
inline constexpr float kKnees = 60.0f;
inline constexpr float kChest = 110.0f;
inline constexpr float kClimb = 0.8f;        // stairs: this much up or down per unit across at most ...
inline constexpr float kJump = 30.0f;        // ... and one riser: two floors kFineEvery apart no further apart in height
inline constexpr float kLedge = 20.0f;       // two steps' floors further apart than this: looked at every kFineEvery between
inline constexpr float kFineEvery = 15.0f;
inline constexpr float kWallMargin = 60.0f;  // stopped this far before what a cast hit
inline constexpr float kEdgeMargin = 30.0f;  // and this far back from a floor it may not go to
inline constexpr std::uint32_t kWaterSurface = 0xC0000;  // re5::off::kSurfaceWater: the segment query's surface bits for water

/// One cast's answer: whether it hit something, where, its raw bits (for the log) and whether that is a water surface.
struct Hit {
    bool hit = false;
    float at[3] = {};
    unsigned flags = 0;
    bool water = false;
};
/// A cast against the level from `from` to `to` (the game's segment query); nullopt when it cannot be asked.
using Cast = std::function<std::optional<Hit>(const float from[3], const float to[3])>;

/// The game's segment query's answer as a Hit: any bits are a hit (the "wall" bit 4 alone was the bug), water by its surface.
inline Hit FromSegment(unsigned flags, const float at[3], std::uint32_t surface) {
    Hit h;
    h.hit = flags != 0;
    for (int k = 0; k < 3; ++k) h.at[k] = at[k];
    h.flags = flags;
    h.water = (surface & kWaterSurface) != 0;
    return h;
}

struct Walk {
    bool asked = true;  // false: no collision query (no move)
    float reach = 0.0f;
    float end[3] = {};
    std::string why;  // for the log: "clear", or what stopped it and where
    int casts = 0;
};

namespace detail {
struct Walked {
    float d = 0.0f;  // along the line
    float y = 0.0f;  // the floor there
};

inline std::string Metres(float units) {
    char text[16];
    std::snprintf(text, sizeof(text), "%.1f", units / 100.0f);
    return text;
}

// The first floor that is not water under (x, z), from `top` down to `bottom` (nullopt: none there, or no query: `asked`).
inline std::optional<float> FloorBelow(const Cast& cast, float x, float z, float top, float bottom, int& casts, bool& asked) {
    for (int k = 0; k < 4 && top - bottom > 1.0f; ++k) {
        const float a[3] = {x, top, z};
        const float b[3] = {x, bottom, z};
        const auto r = cast(a, b);
        ++casts;
        if (!r) {
            asked = false;
            return std::nullopt;
        }
        if (!r->hit) return std::nullopt;
        if (!r->water) return r->at[1];
        top = r->at[1] - 1.0f;
    }
    return std::nullopt;
}

// The walk's end at `s` along the line, on the floor between the two walked points around it (cast there; else the nearer
// one before it).
inline void Finish(Walk& w, const float from[3], float dx, float dz, const std::vector<Walked>& walked, float s, const Cast& cast) {
    s = std::clamp(s, 0.0f, walked.back().d);
    float y = from[1];
    if (s > 0.0f) {
        std::size_t k = 1;
        while (k + 1 < walked.size() && walked[k].d < s) ++k;
        const Walked& lo = walked[k - 1];
        const Walked& hi = walked[k];
        if (s >= hi.d) {
            y = hi.y;
        } else {
            bool asked = true;
            const auto f = FloorBelow(cast, from[0] + dx * s, from[2] + dz * s, std::max(lo.y, hi.y) + kJump, std::min(lo.y, hi.y) - kJump,
                                      w.casts, asked);
            if (f) {
                y = *f;
            } else {
                s = lo.d;
                y = lo.y;
            }
        }
    }
    w.reach = s;
    w.end[0] = from[0] + dx * s;
    w.end[1] = y;
    w.end[2] = from[2] + dz * s;
}
}  // namespace detail

/// How far from `from` (the feet) along the unit direction (dx, dz), up to `want`, the line can be walked; its end on the floor.
inline Walk WalkLine(const float from[3], float dx, float dz, float want, const Cast& cast) {
    Walk w;
    for (int k = 0; k < 3; ++k) w.end[k] = from[k];
    if (!(want >= 1.0f)) {
        w.why = "nowhere to go";
        return w;
    }
    want = std::min(want, kStep * static_cast<float>(kMostSteps));
    const int steps = std::clamp(static_cast<int>(std::ceil(want / kStep)), 1, kMostSteps);
    const float step = want / static_cast<float>(steps);
    const float climb = kClimb * step + kJump;  // a step's floor this much over or under the last at most
    std::vector<detail::Walked> walked;
    walked.reserve(static_cast<std::size_t>(steps) * 5 + 1);
    walked.push_back({0.0f, from[1]});
    bool asked = true;
    const auto noQuery = [&]() {
        w.asked = false;
        w.reach = 0.0f;
        for (int k = 0; k < 3; ++k) w.end[k] = from[k];
        w.why = "no collision query";
        return w;
    };
    const auto stop = [&](float s) {
        detail::Finish(w, from, dx, dz, walked, s, cast);
        return w;
    };
    const auto floorAt = [&](float d, float top, float bottom) {
        return detail::FloorBelow(cast, from[0] + dx * d, from[2] + dz * d, top, bottom, w.casts, asked);
    };
    for (int i = 1; i <= steps; ++i) {
        const detail::Walked a = walked.back();
        const float d = step * static_cast<float>(i);
        const auto floor = floorAt(d, a.y + kChest, a.y - climb);
        if (!asked) return noQuery();
        if (!floor) {
            w.why = "no floor at " + detail::Metres(d) + " m (an edge)";
            return stop(a.d - kEdgeMargin);
        }
        const float y = *floor;
        if (y > a.y + climb) {
            w.why = "a step up of " + detail::Metres(y - a.y) + " m at " + detail::Metres(d) + " m (a railing, a ledge)";
            return stop(a.d - kEdgeMargin);
        }
        // Stairs or a ledge: every kFineEvery between the two floors, no jump over a riser's.
        if (std::fabs(y - a.y) > kLedge) {
            const int fine = std::max(2, static_cast<int>(std::ceil(step / kFineEvery)));
            float before = a.y;
            for (int j = 1; j <= fine; ++j) {
                const float dj = a.d + step * static_cast<float>(j) / static_cast<float>(fine);
                float f = y;
                if (j < fine) {
                    const auto fj = floorAt(dj, std::max(a.y, y) + kChest, std::min(a.y, y) - kJump);
                    if (!asked) return noQuery();
                    if (!fj) {
                        w.why = "no floor at " + detail::Metres(dj) + " m (a gap)";
                        return stop(walked.back().d - kEdgeMargin);
                    }
                    f = *fj;
                }
                if (std::fabs(f - before) > kJump) {
                    w.why = std::string(f > before ? "a step up of " : "a drop of ") + detail::Metres(std::fabs(f - before)) + " m at " +
                            detail::Metres(dj) + " m (a ledge)";
                    return stop(walked.back().d - kEdgeMargin);
                }
                if (j < fine) walked.push_back({dj, f});
                before = f;
            }
        }
        // Across the step along its floor, at the shins, the knees and the chest: a wall, a railing, a parapet, an invisible wall.
        const float ax = from[0] + dx * a.d, az = from[2] + dz * a.d;
        for (const float h : {kShins, kKnees, kChest}) {
            const float p[3] = {ax, a.y + h, az};
            const float q[3] = {from[0] + dx * d, y + h, from[2] + dz * d};
            const auto r = cast(p, q);
            ++w.casts;
            if (!r) return noQuery();
            if (!r->hit || r->water) continue;
            const float at = a.d + std::hypot(r->at[0] - ax, r->at[2] - az);
            char text[96];
            std::snprintf(text, sizeof(text), "wall at %s m at the %s (flags %X)", detail::Metres(at).c_str(),
                          h == kShins ? "shins" : h == kKnees ? "knees" : "chest", r->flags);
            w.why = text;
            return stop(at - kWallMargin);
        }
        walked.push_back({d, y});
    }
    w.why = "clear";
    return stop(want);
}

}  // namespace rmre5::movepath
