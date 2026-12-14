// Where a dog can walk from (adapters/re5/src/ground_reach.h), against a made-up world: a floor at 0, a 3 m wall at x = 1000,
// a 1.5 m ledge from x = -1500 on, a ramp from z = 1000 on (the user, 2026-12-14: "Dogs can spawn outside the normal map
// where only normal majini can climb").
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <utility>

#include "../adapters/re5/src/ground_reach.h"

namespace {

using rmre5::ground::Probe;
using rmre5::ground::Reach;
using rmre5::ground::Vec;

float Floor(float x, float z) {
    if (x <= -1500.0f) return 150.0f;              // the ledge's top
    if (z >= 1000.0f) return (z - 1000.0f) * 0.5f;  // the ramp
    return 0.0f;
}

// A wall plane at x = `at` up to `height`: a segment crossing it below that height hits it.
bool Crosses(const Vec& a, const Vec& b, float at, float height) {
    if ((a[0] - at) * (b[0] - at) >= 0.0f) return false;
    const float t = (at - a[0]) / (b[0] - a[0]);
    const float y = a[1] + (b[1] - a[1]) * t;
    return y < height;
}

Probe World(int* casts = nullptr, bool answers = true) {
    Probe p;
    p.wall = [=](const Vec& a, const Vec& b) -> std::optional<bool> {
        if (casts) ++*casts;
        if (!answers) return std::nullopt;
        return Crosses(a, b, 1000.0f, 300.0f) || Crosses(a, b, -1500.0f, 150.0f);
    };
    p.floor = [=](float x, float top, float bottom, float z, bool& answered) -> std::optional<float> {
        if (casts) ++*casts;
        answered = answers;
        if (!answers) return std::nullopt;
        const float h = Floor(x, z);
        if (h > top || h < bottom) return std::nullopt;
        return h;
    };
    return p;
}

bool Has(const std::vector<std::array<double, 3>>& points, const std::array<double, 3>& p) {
    return std::find(points.begin(), points.end(), p) != points.end();
}

int WorkAll(Reach& reach, const Probe& probe) {
    int walks = 0;
    for (int round = 0; round < 50; ++round) walks += reach.Work(probe, [] { return true; });
    return walks;
}

}  // namespace

TEST_CASE("ground reach: a dog walks to the points on its side of the walls, not over a wall nor up a ledge", "[director]") {
    const std::array<double, 3> near{600, 0, 0}, far{-900, 0, -1000}, behindWall{1500, 0, 0}, onLedge{-1800, 150, 0},
        rampTop{0, 500, 2000}, beyond{0, 0, -2800};
    const std::vector<std::array<double, 3>> points = {near, far, behindWall, onLedge, rampTop, beyond};
    Reach reach;
    reach.Reset(4, points);
    CHECK(reach.Matches(4, points));
    CHECK_FALSE(reach.Matches(5, points));
    // Nothing reached before a root.
    WorkAll(reach, World());
    CHECK(reach.reached_points() == 0);
    CHECK_FALSE(rmre5::ground::Judge(reach, 0.0).use);
    // The player's spot at the arena's start.
    CHECK(reach.Stand({0, 0, 0}, true));
    CHECK(rmre5::ground::Judge(reach, 0.0).checking);
    WorkAll(reach, World());
    auto found = reach.Points();
    CHECK(Has(found, near));
    CHECK(Has(found, far));
    CHECK_FALSE(Has(found, behindWall));  // a Majini climbs in from there; a dog would stand outside
    CHECK_FALSE(Has(found, onLedge));
    CHECK_FALSE(Has(found, rampTop));     // 20 m: too far for one walk
    CHECK_FALSE(Has(found, beyond));      // 28 m
    // Where the players walk: the ramp's foot and a spot on the way to the far one.
    CHECK(reach.Stand({0, 0, 1000}, false));
    CHECK(reach.Stand({0, 0, -1400}, false));
    CHECK_FALSE(reach.Stand({100, 0, -1400}, false));  // within 3 m of the last
    WorkAll(reach, World());
    found = reach.Points();
    CHECK(Has(found, rampTop));  // up the ramp from its foot: the floor all along, no step a dog cannot take
    CHECK(Has(found, beyond));
    CHECK_FALSE(Has(found, behindWall));
    CHECK_FALSE(Has(found, onLedge));
    const auto v = rmre5::ground::Judge(reach, 0.0);
    CHECK(v.use);
    CHECK_FALSE(v.checking);
    // A player who climbs the ledge leaves a stone up there, but nothing reached links to it: the ledge's point stays out.
    CHECK(reach.Stand({-1600, 150, 0}, false));
    WorkAll(reach, World());
    CHECK_FALSE(Has(reach.Points(), onLedge));
    CHECK(reach.stones() == 4);
    CHECK(reach.reached_stones() == 3);
}

TEST_CASE("ground reach: stairs are walked, a 90 cm ledge is not, wherever its edge falls between two floor checks", "[director]") {
    // A floor at 0, then stairs of 20 cm every 30 cm from x = 0 to 600 (400 up), or a 90 cm ledge at x = 500; no walls.
    const auto probeOf = [](auto floorOf) {
        Probe p;
        p.wall = [](const Vec&, const Vec&) -> std::optional<bool> { return false; };
        p.floor = [floorOf](float x, float top, float bottom, float, bool& answered) -> std::optional<float> {
            answered = true;
            const float h = floorOf(x);
            if (h > top || h < bottom) return std::nullopt;
            return h;
        };
        return p;
    };
    const Probe stairs = probeOf([](float x) { return x <= 0.0f ? 0.0f : x >= 600.0f ? 400.0f : 20.0f * std::floor(x / 30.0f); });
    const Probe ledge = probeOf([](float x) { return x < 500.0f ? 0.0f : 90.0f; });
    long long casts = 0;
    int unanswered = 0;
    CHECK(rmre5::ground::WalkClear({0, 0, 0}, {600, 400, 0}, stairs, casts, unanswered));
    CHECK(rmre5::ground::WalkClear({600, 400, 0}, {0, 0, 0}, stairs, casts, unanswered));
    // The ledge's edge near the walk's end (the 50 cm wall ray passes over it there) and near its start.
    for (const float to : {560.0f, 660.0f, 800.0f, 1100.0f}) {
        CHECK_FALSE(rmre5::ground::WalkClear({0, 0, 0}, {to, 90, 0}, ledge, casts, unanswered));
        CHECK_FALSE(rmre5::ground::WalkClear({to, 90, 0}, {0, 0, 0}, ledge, casts, unanswered));
    }
    CHECK(rmre5::ground::WalkClear({0, 0, 0}, {450, 0, 0}, ledge, casts, unanswered));
    CHECK(unanswered == 0);
}

TEST_CASE("ground reach: settles when nothing is left to try, and gives up as before without answers or reach", "[director]") {
    const std::vector<std::array<double, 3>> points = {{600, 0, 0}, {1500, 0, 0}};
    Reach reach;
    reach.Reset(1, points);
    reach.Stand({0, 0, 0}, true);
    int casts = 0;
    CHECK(WorkAll(reach, World(&casts)) == 3);  // the near one from the root; the far one from it, then from the root
    const int after = casts;
    CHECK(reach.Work(World(&casts), [] { return true; }) == 0);
    CHECK(casts == after);  // settled: no rays until a player stands somewhere new
    // No answer from the game: no check at all (the dogs as before).
    std::vector<std::array<double, 3>> many;
    for (int i = 0; i < 25; ++i) many.push_back({100.0 * i, 0, 500});
    Reach mute;
    mute.Reset(1, many);
    mute.Stand({0, 0, 0}, true);
    WorkAll(mute, World(nullptr, false));
    CHECK(mute.broken());
    CHECK_FALSE(rmre5::ground::Judge(mute, 0.0).use);
    // Rooted, nothing reached: the dogs wait a minute, then come as before.
    Reach walled;
    walled.Reset(1, {{1500, 0, 0}});
    walled.Stand({0, 0, 0}, true);
    WorkAll(walled, World());
    CHECK(walled.reached_points() == 0);
    CHECK(rmre5::ground::Judge(walled, 10.0).checking);
    CHECK(rmre5::ground::Judge(walled, 10.0).use);
    CHECK_FALSE(rmre5::ground::Judge(walled, rmre5::ground::kGiveUpSeconds + 1.0).use);
    // A query that misses a few times, then answers: not given up (failures count in a row), and the missed walks are tried
    // again.
    int misses = 5;
    Probe flaky = World();
    const auto wall = flaky.wall;
    flaky.wall = [&misses, wall](const Vec& a, const Vec& b) -> std::optional<bool> {
        if (misses > 0) {
            --misses;
            return std::nullopt;
        }
        return wall(a, b);
    };
    Reach patient;
    patient.Reset(1, {{600, 0, 0}});
    patient.Stand({0, 0, 0}, true);
    WorkAll(patient, flaky);
    CHECK_FALSE(patient.broken());
    CHECK(patient.reached_points() == 1);
    // A frame without the collision world (every walk unanswered): one failure for that call, not one a walk (the second
    // read, 2026-12-14: twenty in one frame switched the check off for the session).
    bool dead = true;
    Probe frame = World();
    const auto frameWall = frame.wall;
    frame.wall = [&dead, frameWall](const Vec& a, const Vec& b) -> std::optional<bool> {
        if (dead) return std::nullopt;
        return frameWall(a, b);
    };
    Reach loading;
    loading.Reset(1, many);
    loading.Stand({0, 0, 0}, true);
    loading.Work(frame, [] { return true; });
    CHECK_FALSE(loading.broken());
    dead = false;
    WorkAll(loading, frame);
    CHECK_FALSE(loading.broken());
    CHECK(loading.reached_points() == many.size());
    // A round goes on across calls: a budget of one item a call still settles.
    Reach steps;
    steps.Reset(1, {{600, 0, 0}, {1500, 0, 0}, {-600, 0, 0}});
    steps.Stand({0, 0, 0}, true);
    int calls = 0;
    while (calls < 100) {
        bool first = true;
        steps.Work(World(), [&first] { return std::exchange(first, false); });
        ++calls;
    }
    CHECK(steps.reached_points() == 2);
    int rays = 0;
    CHECK(steps.Work(World(&rays), [] { return true; }) == 0);
    CHECK(rays == 0);
    // A time budget: one walk a call when it says stop at once after the first.
    Reach slow;
    slow.Reset(1, {{600, 0, 0}, {-600, 0, 0}, {0, 0, 600}});
    slow.Stand({0, 0, 0}, true);
    int asked = 0;
    CHECK(slow.Work(World(), [&] { return asked++ == 0; }) == 1);
}
