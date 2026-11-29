// The very last enemy (lone_enemy.h, 2026-11-29: "lately there's always 1 enemy left that you can't find").
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/lone_enemy.h"

using namespace rmre5;

TEST_CASE("The last enemy is pulled once when far, then finished; anywhere after a minute unhurt", "[director]") {
    // Fighting it (just hurt) or near: it waits.
    CHECK(LastEnemyStep(5.0, 2000.0f, false, 0, 1000.0) == LoneStep::Wait);
    CHECK(LastEnemyStep(30.0, 600.0f, false, 0, 1000.0) == LoneStep::Wait);
    // Far and unhurt 20 s: one pull; 20 s later, still far and unhurt: finished.
    CHECK(LastEnemyStep(21.0, 2000.0f, false, 0, 1000.0) == LoneStep::Pull);
    CHECK(LastEnemyStep(21.0, 2000.0f, false, 1, 10.0) == LoneStep::Wait);
    CHECK(LastEnemyStep(21.0, 2000.0f, false, 1, 21.0) == LoneStep::Finish);
    // Another floor counts from 8 m.
    CHECK(LastEnemyStep(21.0, 900.0f, true, 0, 1000.0) == LoneStep::Pull);
    CHECK(LastEnemyStep(21.0, 900.0f, false, 0, 1000.0) == LoneStep::Wait);
    // The Deck's Licker (27 Nov): 8 m away, never far enough to be pulled, unhurt a minute: finished (it took 92 s).
    CHECK(LastEnemyStep(59.0, 800.0f, false, 0, 1000.0) == LoneStep::Wait);
    CHECK(LastEnemyStep(60.0, 800.0f, false, 0, 1000.0) == LoneStep::Finish);
    CHECK(LastEnemyStep(60.0, 100.0f, false, 0, 0.0) == LoneStep::Finish);
}
