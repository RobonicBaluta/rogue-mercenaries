// A cluster grenade's bomblets (bomblets.h): grenades thrown out of the first one, landing a moment later around it one
// after another (the user, 2026-11-30: "there has to be a delay and then the next explosions near the first one", "nades
// coming out of nades 'racimo'", "yes make the grenades fly out").
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "../adapters/re5/src/bomblets.h"

using rmre5::bomblets::ArcAt;
using rmre5::bomblets::Plan;
using rmre5::bomblets::PlanBomblets;

namespace {
const std::array<float, 3> kCentre{1000.0f, 50.0f, -2000.0f};
float Out(const Plan& p) { return std::hypot(p.land[0] - kCentre[0], p.land[2] - kCentre[2]); }
}  // namespace

TEST_CASE("Bomblets land one after another, the first a moment after the grenade", "[fx]") {
    const auto plans = PlanBomblets(kCentre, 4, 7);
    REQUIRE(plans.size() == 4);
    CHECK(plans.front().flight >= 0.4);  // never with the grenade's own blast
    for (std::size_t k = 1; k < plans.size(); ++k) CHECK(plans[k].flight - plans[k - 1].flight >= 0.1);
    CHECK(PlanBomblets(kCentre, 0, 7).empty());
}

TEST_CASE("Bomblets land around the first blast, near it, spread all around", "[fx]") {
    const auto plans = PlanBomblets(kCentre, 4, 7);
    std::set<int> quarters;
    for (const Plan& p : plans) {
        CHECK(Out(p) >= rmre5::bomblets::kRingNear - 1.0f);
        CHECK(Out(p) <= rmre5::bomblets::kRingFar + 1.0f);
        CHECK(p.land[1] == kCentre[1]);
        const double a = std::atan2(p.land[2] - kCentre[2], p.land[0] - kCentre[0]);
        quarters.insert(static_cast<int>(std::floor((a + 3.14159265358979) / (3.14159265358979 / 2.0))) % 4);
    }
    CHECK(quarters.size() >= 3);  // around it, not in a heap
}

TEST_CASE("A bomblet flies out on an arc: from the blast, up, and down onto its spot", "[fx]") {
    const std::array<float, 3> from{kCentre[0], kCentre[1] + rmre5::bomblets::kLaunchHeight, kCentre[2]};
    const std::array<float, 3> to{kCentre[0] + 300.0f, kCentre[1], kCentre[2]};
    const double seconds = 0.7;
    const auto start = ArcAt(from, to, seconds, 0.0), end = ArcAt(from, to, seconds, seconds);
    for (int k = 0; k < 3; ++k) {
        CHECK(start[k] == Catch::Approx(from[k]).margin(0.01));
        CHECK(end[k] == Catch::Approx(to[k]).margin(0.01));
    }
    float top = -1.0e9f;
    for (int i = 0; i <= 70; ++i) top = std::max(top, ArcAt(from, to, seconds, seconds * i / 70.0)[1]);
    CHECK(top > from[1] + 50.0f);   // it rises over the blast ...
    CHECK(top < from[1] + 200.0f);  // ... a hand grenade's lob, not a mortar's
    const auto half = ArcAt(from, to, seconds, seconds / 2.0);
    CHECK(half[0] == Catch::Approx(from[0] + 150.0f).margin(0.5));  // straight across at an even pace
}
