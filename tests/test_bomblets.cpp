// A cluster grenade's bomblets (bomblets.h): after a moment they go off one after another around the first blast, on what
// it hit, the farthest first (the user, 2026-11-30: "there has to be a delay and then the next explosions near the first
// one", "nades coming out of nades 'racimo'").
#include <catch_amalgamated.hpp>

#include <cmath>
#include <set>
#include <vector>

#include "../adapters/re5/src/bomblets.h"

using rmre5::bomblets::Candidate;
using rmre5::bomblets::Plan;
using rmre5::bomblets::PlanBomblets;

namespace {
const std::array<float, 3> kCentre{1000.0f, 50.0f, -2000.0f};
float Out(const Plan& p) { return std::hypot(p.pos[0] - kCentre[0], p.pos[2] - kCentre[2]); }
}  // namespace

TEST_CASE("Bomblets go off one after another, the first a moment after the grenade", "[fx]") {
    const auto plans = PlanBomblets(kCentre, 4, {{0xA0, {1100.0f, 50.0f, -2000.0f}}}, 7);
    REQUIRE(plans.size() == 4);
    CHECK(plans.front().delay >= 0.4);  // never with the grenade's own blast
    for (std::size_t k = 1; k < plans.size(); ++k) CHECK(plans[k].delay - plans[k - 1].delay >= 0.2);
    CHECK(PlanBomblets(kCentre, 0, {}, 7).empty());
}

TEST_CASE("Bomblets go off around the first blast on what it hit, the farthest first, round again when fewer", "[fx]") {
    const Candidate near{0xA0, {1080.0f, 50.0f, -2000.0f}};  // 0.8 m from the centre
    const Candidate far{0xB0, {1000.0f, 50.0f, -1700.0f}};   // 3 m
    const auto plans = PlanBomblets(kCentre, 4, {near, far}, 7);
    REQUIRE(plans.size() == 4);
    CHECK(plans[0].target == 0xB0);
    CHECK(plans[1].target == 0xA0);
    CHECK(plans[2].target == 0xB0);
    CHECK(plans[3].target == 0xA0);
    CHECK(plans[0].pos == far.pos);  // where it falls if its unit is gone: where the unit was
    for (const Plan& p : plans) CHECK(Out(p) <= 300.0f + 1.0f);  // never beyond what the grenade reached
    std::vector<Candidate> six;
    for (std::uintptr_t e = 1; e <= 6; ++e) six.push_back({e, {kCentre[0] + 50.0f * e, kCentre[1], kCentre[2]}});
    std::set<std::uintptr_t> on;
    for (const Plan& p : PlanBomblets(kCentre, 4, six, 7)) on.insert(p.target);
    CHECK(on == std::set<std::uintptr_t>{3, 4, 5, 6});  // four different ones, the outer four
}

TEST_CASE("Without anything hit, bomblets fall on a ring close around the blast, spread around it", "[fx]") {
    const auto plans = PlanBomblets(kCentre, 4, {}, 7);
    REQUIRE(plans.size() == 4);
    std::set<int> quarters;
    for (const Plan& p : plans) {
        CHECK(p.target == 0);
        CHECK(Out(p) >= rmre5::bomblets::kRingNear - 1.0f);
        CHECK(Out(p) <= rmre5::bomblets::kRingFar + 1.0f);
        const double a = std::atan2(p.pos[2] - kCentre[2], p.pos[0] - kCentre[0]);
        quarters.insert(static_cast<int>(std::floor((a + 3.14159265358979) / (3.14159265358979 / 2.0))) % 4);
    }
    CHECK(quarters.size() >= 3);  // around it, not in a heap
}
