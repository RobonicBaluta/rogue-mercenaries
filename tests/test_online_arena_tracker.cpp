#include "../adapters/re5/src/online_arena_tracker.h"

#include <catch_amalgamated.hpp>

using namespace rmre5::online_arena;

TEST_CASE("Online arena tracks a bounded concurrent wave", "[online_arena_tracker]") {
    Tracker arena;
    REQUIRE_FALSE(arena.Begin(0, 3));
    REQUIRE_FALSE(arena.Begin(4, 0));
    REQUIRE(arena.Begin(4, 2));
    REQUIRE_FALSE(arena.Begin(4, 2));
    REQUIRE(arena.remaining() == 4);
    REQUIRE(arena.Spawned({100, 10, 1}));
    REQUIRE(arena.Spawned({200, 20, 2}));
    REQUIRE(arena.alive() == 2);
    REQUIRE_FALSE(arena.Spawned({300, 30, 3})); // concurrency cap
    REQUIRE_FALSE(arena.Died({100, 20, 1}));
    REQUIRE_FALSE(arena.Died({100, 10, 2}));
    REQUIRE(arena.remaining() == 4);
    REQUIRE(arena.Died({200, 20, 2})); // kills may arrive out of spawn order
    REQUIRE_FALSE(arena.Died({200, 20, 2}));
    REQUIRE(arena.remaining() == 3);
    REQUIRE(arena.Spawned({300, 30, 3}));
    REQUIRE(arena.Died({100, 10, 1}));
    REQUIRE(arena.Died({300, 30, 3}));
    REQUIRE(arena.Spawned({400, 40, 4}));
    REQUIRE_FALSE(arena.Spawned({500, 50, 5})); // budget is exhausted
    REQUIRE(arena.remaining() == 1);
    REQUIRE(arena.Died({400, 40, 4}));
    REQUIRE(arena.phase() == Phase::Cleared);
    REQUIRE(arena.remaining() == 0);
    REQUIRE(arena.kills() == 4);
    REQUIRE(arena.alive() == 0);
    REQUIRE_FALSE(arena.Died({400, 40, 4}));
    REQUIRE_FALSE(arena.Spawned({500, 50, 5}));
}

TEST_CASE("Online arena rejects ambiguous spawn identities", "[online_arena_tracker]") {
    Tracker arena;
    REQUIRE(arena.Begin(4, 3));
    REQUIRE_FALSE(arena.Spawned({0, 1, 1}));
    REQUIRE_FALSE(arena.Spawned({100, 0, 1}));
    REQUIRE_FALSE(arena.Spawned({100, 1, 0}));
    REQUIRE(arena.Spawned({100, 10, 1}));
    REQUIRE_FALSE(arena.Spawned({100, 20, 2}));
    REQUIRE_FALSE(arena.Spawned({200, 10, 2}));
    REQUIRE_FALSE(arena.Spawned({200, 20, 1}));
    REQUIRE(arena.Died({100, 10, 1}));
    // Reusing the game's pointer and network ID is possible after a death, but
    // the director ticket must remain unique and prevents stale confirmations.
    REQUIRE_FALSE(arena.Spawned({100, 10, 1}));
    REQUIRE(arena.Spawned({100, 10, 2}));
    REQUIRE_FALSE(arena.Died({100, 10, 1}));
    const auto tracked = arena.Find(100);
    REQUIRE(tracked.has_value());
    REQUIRE(tracked->ticket == 2);
    REQUIRE_FALSE(arena.Find(200));
    REQUIRE(arena.Died({100, 10, 2}));
}

TEST_CASE("Online arena abort and reset stop accounting", "[online_arena_tracker]") {
    Tracker arena;
    REQUIRE(arena.Begin(2, 2));
    REQUIRE(arena.Spawned({100, 10, 1}));
    REQUIRE(arena.Abort());
    REQUIRE_FALSE(arena.Abort());
    REQUIRE_FALSE(arena.Died({100, 10, 1}));
    REQUIRE_FALSE(arena.Spawned({200, 20, 2}));
    REQUIRE(arena.alive() == 1); // caller owns the survivor, not Tracker
    arena.Reset();
    REQUIRE(arena.phase() == Phase::Inactive);
    REQUIRE(arena.alive() == 0);
    REQUIRE(arena.remaining() == 0);
    REQUIRE(arena.Begin(1, 1));
    REQUIRE(arena.Spawned({200, 20, 1}));
    REQUIRE(arena.Died({200, 20, 1}));
    REQUIRE(arena.phase() == Phase::Cleared);
}
