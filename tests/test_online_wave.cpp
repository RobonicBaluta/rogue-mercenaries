#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_wave.h"
#include "rm/director.h"

#include <limits>

using namespace rmre5::online_wave;

TEST_CASE("online wave counts three distinct accepted spawns and deaths", "[online][wave]") {
    Controller wave;
    CHECK(wave.phase() == Phase::Inactive);
    REQUIRE(wave.Begin(10.0));
    CHECK(wave.phase() == Phase::Spawning);
    for (std::uint16_t i = 1; i <= 3; ++i) {
        const Enemy enemy{static_cast<std::uintptr_t>(0x1000 + i), i};
        const auto ticket = wave.Spawned(enemy, 10.0 + i);
        REQUIRE(ticket);
        REQUIRE(wave.live());
        CHECK(wave.live()->ticket == *ticket);
        CHECK(wave.phase() == Phase::Active);
        CHECK_FALSE(wave.Spawned(Enemy{0x3000, 7}, 10.0 + i)); // maximum one live unit
        REQUIRE(wave.Died(enemy, *ticket, 10.5 + i));
        CHECK_FALSE(wave.Died(enemy, *ticket, 10.5 + i)); // duplicate notification
        CHECK(wave.kills() == i);
        CHECK(wave.remaining() == 3 - i);
        CHECK(wave.phase() == (i == 3 ? Phase::Clear : Phase::Spawning));
    }
    CHECK(wave.spawned() == 3);
    CHECK_FALSE(wave.Running());
    CHECK_FALSE(wave.Spawned(Enemy{0x5000, 9}, 20.0));
    CHECK_FALSE(wave.Begin(21.0)); // terminal waves need a reset
}

TEST_CASE("online wave rejects wrong or stale spawn identities", "[online][wave]") {
    Controller wave;
    REQUIRE(wave.Begin(0.0));
    CHECK_FALSE(wave.Spawned(Enemy{0, 1}, 1.0));
    CHECK_FALSE(wave.Spawned(Enemy{0x1234, 0}, 1.0));
    const Enemy original{0x1234, 12};
    const auto first = wave.Spawned(original, 1.0);
    REQUIRE(first);
    CHECK_FALSE(wave.Died(Enemy{0x5678, 12}, *first, 2.0));
    CHECK_FALSE(wave.Died(Enemy{0x1234, 13}, *first, 2.0));
    CHECK_FALSE(wave.Died(original, *first + 1, 2.0));
    CHECK(wave.kills() == 0);
    REQUIRE(wave.Died(original, *first, 2.0));

    // RE5 can reuse both the pointer and network ID; a different ticket keeps a
    // delayed notification for the previous spawn from killing the new one.
    const auto second = wave.Spawned(original, 3.0);
    REQUIRE(second);
    CHECK(*second != *first);
    CHECK_FALSE(wave.Died(original, *first, 3.5));
    CHECK(wave.kills() == 1);
    REQUIRE(wave.Died(original, *second, 4.0));

    wave.Reset();
    REQUIRE(wave.Begin(5.0));
    const auto afterReset = wave.Spawned(original, 6.0);
    REQUIRE(afterReset);
    CHECK(*afterReset != *first);
    CHECK(*afterReset != *second);
    CHECK_FALSE(wave.Died(original, *second, 7.0));
    CHECK(wave.kills() == 0);
}

TEST_CASE("online wave aborts instead of counting missing or late enemies", "[online][wave]") {
    Controller wave;
    REQUIRE(wave.Begin(10.0, 5.0));
    SECTION("waiting for spawn") {
        wave.Tick(14.99);
        CHECK(wave.phase() == Phase::Spawning);
        wave.Tick(15.0);
        CHECK(wave.phase() == Phase::Aborted);
        CHECK_FALSE(wave.Spawned(Enemy{0x1000, 1}, 15.0));
        CHECK(wave.kills() == 0);
    }
    SECTION("waiting for death") {
        const Enemy enemy{0x1000, 1};
        const auto ticket = wave.Spawned(enemy, 11.0);
        REQUIRE(ticket);
        CHECK_FALSE(wave.Died(enemy, *ticket, 15.0));
        CHECK(wave.phase() == Phase::Aborted);
        REQUIRE(wave.live()); // caller still owns safe cleanup of the real unit
        CHECK(wave.kills() == 0);
    }
    SECTION("explicit abort") {
        REQUIRE(wave.Abort());
        CHECK_FALSE(wave.Abort());
        CHECK_FALSE(wave.Begin(12.0));
        wave.Reset();
        CHECK(wave.phase() == Phase::Inactive);
        CHECK(wave.kills() == 0);
        CHECK(wave.spawned() == 0);
        CHECK_FALSE(wave.live());
        CHECK(wave.Begin(12.0));
    }
}

TEST_CASE("online wave handles invalid and backwards clocks safely", "[online][wave]") {
    Controller wave;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK_FALSE(wave.Begin(-1.0));
    CHECK_FALSE(wave.Begin(nan));
    CHECK_FALSE(wave.Begin(inf));
    CHECK_FALSE(wave.Begin(0.0, 0.0));
    CHECK_FALSE(wave.Begin(0.0, inf));
    REQUIRE(wave.Begin(5.0));
    SECTION("backwards") { wave.Tick(4.0); }
    SECTION("not a number") { wave.Tick(nan); }
    SECTION("infinity") { wave.Tick(inf); }
    CHECK(wave.phase() == Phase::Aborted);
    CHECK(wave.kills() == 0);
}

TEST_CASE("online wave tracks the real director's one-at-a-time budget", "[online][wave]") {
    rm::MapDef map;
    map.id = "online_trial";
    map.max_alive = 1;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    rm::MapEnemy enemy;
    enemy.unit_class = "uEm10";
    enemy.arms = {0x70100};
    map.roster.push_back(enemy);
    rm::Director director(map, Controller::kTotal, 1, 42);
    Controller wave;
    REQUIRE(wave.Begin(0.0));
    for (std::uint16_t i = 1; i <= 3; ++i) {
        const double now = static_cast<double>(i) * 10.0;
        const auto requests = director.Tick(now, std::nullopt);
        REQUIRE(requests.size() == 1);
        CHECK(requests[0].unit_class == "uEm10");
        const auto name = std::string("online_") + std::to_string(requests[0].ticket);
        const Enemy unit{static_cast<std::uintptr_t>(0x1000 + i), i};
        const auto ticket = wave.Spawned(unit, now);
        REQUIRE(ticket);
        director.Spawned(requests[0].ticket, name);
        CHECK(director.Tick(now + 0.1, std::nullopt).empty());
        REQUIRE(director.Died(name));
        REQUIRE(wave.Died(unit, *ticket, now + 0.2));
        CHECK(director.remaining() == wave.remaining());
    }
    CHECK(director.complete());
    CHECK(wave.phase() == Phase::Clear);
}
