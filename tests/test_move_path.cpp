// The line a player's move carries them along (adapters/re5/src/move_path.h; Discord #bug-reports "out of bounds with claire
// dodge" 1587297118916448372, Mew, 0.4.0d, 2026-12-29): on the campaign Ship Deck Claire's Biker Charge logged
// `charge 2.8 of 7.0 m (clear (flags 0), floor at 40 percent)` and `charge 7.0 of 7.0 m (clear (flags 1))`, and she ended
// outside the map. The old check was one cast at 1.1 m that only a "wall" bit stopped and a floor at the line's end within
// 1.5 m: a railing under it, any other hit and a railing's top taken for the floor let her through.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

#include "../adapters/re5/src/move_path.h"

using namespace rmre5::movepath;

namespace {

// A level of solid boxes; the line goes along +z from the origin, the floor's top at y = 0. A water surface is a thin box.
struct Box {
    float lo[3];
    float hi[3];
    unsigned flags = 1;
    bool water = false;
};

struct Level {
    std::vector<Box> boxes;
    int asked = 0;
    bool broken = false;

    // The first box the segment enters (one it starts in: hit where it starts).
    std::optional<Hit> Cast(const float a[3], const float b[3]) {
        ++asked;
        if (broken) return std::nullopt;
        Hit best;
        float bestT = std::numeric_limits<float>::max();
        for (const Box& box : boxes) {
            float t0 = 0.0f, t1 = 1.0f;
            bool miss = false;
            for (int k = 0; k < 3 && !miss; ++k) {
                const float d = b[k] - a[k];
                if (std::fabs(d) < 1e-6f) {
                    if (a[k] < box.lo[k] || a[k] > box.hi[k]) miss = true;
                    continue;
                }
                float ta = (box.lo[k] - a[k]) / d, tb = (box.hi[k] - a[k]) / d;
                if (ta > tb) std::swap(ta, tb);
                t0 = std::max(t0, ta);
                t1 = std::min(t1, tb);
                if (t0 > t1) miss = true;
            }
            if (miss || t0 >= bestT) continue;
            bestT = t0;
            best.hit = true;
            for (int k = 0; k < 3; ++k) best.at[k] = a[k] + (b[k] - a[k]) * t0;
            best.flags = box.flags;
            best.water = box.water;
        }
        return best;
    }

    Walk Walk7m(float want = 700.0f) {
        const float from[3] = {0.0f, 0.0f, 0.0f};
        return WalkLine(from, 0.0f, 1.0f, want, [this](const float a[3], const float b[3]) { return Cast(a, b); });
    }
};

// The floor from z0 to z1 (its top at y).
Box Floor(float z0, float z1, float y = 0.0f) { return Box{{-2000.0f, y - 100.0f, z0}, {2000.0f, y, z1}}; }
// Across the line at z, from y0 to y1 over the floor, 5 cm thick.
Box Across(float z, float y0, float y1, unsigned flags = 1) { return Box{{-2000.0f, y0, z}, {2000.0f, y1, z + 5.0f}, flags}; }
// A water surface from z0 to z1 at y.
Box Water(float z0, float z1, float y) { return Box{{-2000.0f, y - 0.5f, z0}, {2000.0f, y, z1}, 1, true}; }
// Far below: the sea, nothing to stand on.
Box Sea() { return Floor(-5000.0f, 5000.0f, -1000.0f); }

bool Says(const Walk& w, const char* what) { return w.why.find(what) != std::string::npos; }

}  // namespace

TEST_CASE("move path: open floor is walked to its end, on the floor", "[skills]") {
    Level level;
    level.boxes = {Floor(-500.0f, 3000.0f)};
    const Walk w = level.Walk7m();
    CHECK(w.asked);
    CHECK(w.why == "clear");
    CHECK(w.reach == Catch::Approx(700.0f));
    CHECK(w.end[2] == Catch::Approx(700.0f));
    CHECK(w.end[1] == Catch::Approx(0.0f).margin(0.01));
    // Twelve steps of 58 cm, four casts each.
    CHECK(w.casts == 48);
}

TEST_CASE("move path: a railing under the chest stops the charge before it (the Ship Deck)", "[skills]") {
    // A 1 m railing 2.5 m ahead, a ledge outside it to 3 m, then the sea: the old cast at 1.1 m saw nothing and took the
    // floor outside the railing.
    Level level;
    level.boxes = {Floor(-500.0f, 300.0f), Across(250.0f, 0.0f, 100.0f), Sea()};
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(w.asked);
    CHECK(Says(w, "wall at 2.5 m"));
    CHECK(w.reach == Catch::Approx(250.0f - kWallMargin));
    CHECK(w.end[2] < 250.0f);
    CHECK(w.end[1] == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("move path: a low parapet thinner than a step stops it (under the knees)", "[skills]") {
    // 45 cm high and 5 cm thick at 3 m, a lip outside it to 3.8 m, then the sea: both floors around it are floor.
    Level level;
    level.boxes = {Floor(-500.0f, 380.0f), Across(300.0f, 0.0f, 45.0f), Sea()};
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(Says(w, "at the shins"));
    CHECK(w.reach <= 300.0f - kWallMargin + 0.01f);
}

TEST_CASE("move path: anything a cast hits stops it (the charges' flags 1)", "[skills]") {
    Level level;
    level.boxes = {Floor(-500.0f, 3000.0f), Across(400.0f, 70.0f, 300.0f, 1)};  // only the chest's cast reaches it
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(Says(w, "at the chest (flags 1)"));
    CHECK(w.reach == Catch::Approx(400.0f - kWallMargin));
}

TEST_CASE("move path: the game's answer: any bits are a hit, water by its surface", "[skills]") {
    const float at[3] = {1.0f, 2.0f, 3.0f};
    CHECK(FromSegment(1, at, 0).hit);  // what the old check let through: only bit 4 stopped it
    CHECK(FromSegment(4, at, 0).hit);
    CHECK(FromSegment(5, at, 0).hit);
    CHECK_FALSE(FromSegment(0, at, 0).hit);
    CHECK(FromSegment(1, at, 0).flags == 1u);
    CHECK(FromSegment(1, at, 0).at[2] == 3.0f);
    CHECK(FromSegment(1, at, 0x40000).water);
    CHECK(FromSegment(1, at, 0x80000).water);
    CHECK_FALSE(FromSegment(1, at, 0x30000).water);
}

TEST_CASE("move path: a railing's top, a table or a ledge above a stair is no floor to land on", "[skills]") {
    // A slab from 70 to 80 cm over the floor from 3 to 4 m ahead: over the knees' cast, under the chest's.
    Level level;
    level.boxes = {Floor(-500.0f, 3000.0f), Box{{-2000.0f, 70.0f, 300.0f}, {2000.0f, 80.0f, 400.0f}}};
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(w.reach < 300.0f);
    CHECK(w.end[1] == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("move path: a ledge between two steps is a ledge, not a stair, up or down", "[skills]") {
    for (const float sign : {1.0f, -1.0f}) {
        // 46 cm up (or down) at 3.2 m: the steps' floors either side are within a stair's climb of each other.
        Level level;
        level.boxes = {Floor(-500.0f, 320.0f), Floor(320.0f, 3000.0f, sign * 46.0f)};
        const Walk w = level.Walk7m();
        INFO(w.why);
        CHECK(Says(w, sign > 0 ? "a step up of 0.5 m" : "a drop of 0.5 m"));
        CHECK(Says(w, "(a ledge)"));
        CHECK(w.reach < 320.0f - kEdgeMargin + 0.01f);
        CHECK(w.end[1] == Catch::Approx(0.0f).margin(0.01));
    }
}

TEST_CASE("move path: the floor's edge stops it short, never over the drop", "[skills]") {
    Level level;
    level.boxes = {Floor(-500.0f, 400.0f), Sea()};
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(Says(w, "(an edge)"));
    CHECK(w.reach <= 400.0f - kEdgeMargin);
    CHECK(w.reach >= 400.0f - kStep - kEdgeMargin);
    CHECK(w.end[1] == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("move path: a gap a step wide stops it, though there is floor past it", "[skills]") {
    // The old check took the floor at the line's end and never looked between.
    Level level;
    level.boxes = {Floor(-500.0f, 300.0f), Floor(365.0f, 3000.0f), Sea()};
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(w.reach < 300.0f);
}

TEST_CASE("move path: stairs are walked up and down to the line's end", "[skills]") {
    // Ten stairs of 18 cm over 28 cm from 1 m ahead, then a landing.
    for (const float sign : {1.0f, -1.0f}) {
        Level level;
        level.boxes = {Floor(-500.0f, 100.0f)};
        for (int s = 0; s < 10; ++s) {
            const float z0 = 100.0f + 28.0f * static_cast<float>(s);
            level.boxes.push_back(Floor(z0, z0 + 28.0f, sign * 18.0f * static_cast<float>(s + 1)));
        }
        level.boxes.push_back(Floor(380.0f, 3000.0f, sign * 180.0f));
        const Walk w = level.Walk7m();
        INFO("stairs " << (sign > 0 ? "up" : "down") << ": " << w.why);
        CHECK(w.why == "clear");
        CHECK(w.reach == Catch::Approx(700.0f));
        CHECK(w.end[1] == Catch::Approx(sign * 180.0f));
    }
}

TEST_CASE("move path: its end stands on the floor there, not between two steps' heights", "[skills]") {
    // A 15 cm step down at 3.3 m, a wall at 4 m: the end at 3.4 m is on the lower floor.
    Level level;
    level.boxes = {Floor(-500.0f, 330.0f), Floor(330.0f, 3000.0f, -15.0f), Across(400.0f, -15.0f, 300.0f)};
    const Walk w = level.Walk7m();
    INFO(w.why);
    CHECK(w.reach == Catch::Approx(340.0f));
    CHECK(w.end[1] == Catch::Approx(-15.0f));
}

TEST_CASE("move path: water is no floor (shallow: its bed; deep: an edge) and no wall", "[skills]") {
    Level shallow;
    // A pool's surface 20 cm over its bed from 2 m ahead, and a water curtain across every cast at 3 m.
    shallow.boxes = {Floor(-500.0f, 3000.0f), Water(200.0f, 3000.0f, 20.0f), Box{{-2000.0f, 20.0f, 300.0f}, {2000.0f, 150.0f, 310.0f}, 1, true}};
    const Walk s = shallow.Walk7m();
    INFO(s.why);
    CHECK(s.why == "clear");
    CHECK(s.reach == Catch::Approx(700.0f));
    CHECK(s.end[1] == Catch::Approx(0.0f).margin(0.01));

    Level deep;
    // A pier to 2 m over water 20 cm under it: the sea's surface is no floor.
    deep.boxes = {Floor(-500.0f, 200.0f), Water(200.0f, 3000.0f, -20.0f), Sea()};
    const Walk d = deep.Walk7m();
    INFO(d.why);
    CHECK(Says(d, "(an edge)"));
    CHECK(d.reach < 200.0f);
}

TEST_CASE("move path: a wall at the start, no query, nowhere to go: no move", "[skills]") {
    Level wall;
    wall.boxes = {Floor(-500.0f, 3000.0f), Across(30.0f, 0.0f, 300.0f, 4)};
    const Walk w = wall.Walk7m();
    CHECK(w.reach == Catch::Approx(0.0f).margin(0.01));
    CHECK(w.end[2] == Catch::Approx(0.0f).margin(0.01));
    CHECK(w.end[1] == Catch::Approx(0.0f).margin(0.01));

    Level broken;
    broken.broken = true;
    const Walk b = broken.Walk7m();
    CHECK_FALSE(b.asked);
    CHECK(b.reach == 0.0f);
    CHECK(b.why == "no collision query");

    Level open;
    open.boxes = {Floor(-500.0f, 3000.0f)};
    CHECK(open.Walk7m(0.0f).reach == 0.0f);
    CHECK(open.Walk7m(-5.0f).reach == 0.0f);
    CHECK(open.Walk7m(std::numeric_limits<float>::quiet_NaN()).reach == 0.0f);
    CHECK(open.asked == 0);
}

TEST_CASE("move path: a long ride keeps its steps short, and no line goes past 14.4 m", "[skills]") {
    Level level;
    level.boxes = {Floor(-500.0f, 5000.0f)};
    const Walk ride = level.Walk7m(1200.0f);  // Krauser's ride at Lv 2
    CHECK(ride.reach == Catch::Approx(1200.0f));
    CHECK(ride.casts == 80);  // twenty steps of 60 cm
    const Walk far = level.Walk7m(2000.0f);
    CHECK(far.reach == Catch::Approx(kStep * static_cast<float>(kMostSteps)));
    CHECK(far.casts == 4 * kMostSteps);
}
