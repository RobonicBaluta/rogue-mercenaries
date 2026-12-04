// Whose a kill is when no hit of the player's own made it (adapters/re5/src/kill_credit.h; the user's style run on the
// Deck, 2026-12-03): a thrown grenade's, and an enemy held in the neck snap from behind.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/kill_credit.h"

using namespace rmre5::killcredit;

TEST_CASE("a hand, incendiary or flash grenade's or a proximity bomb's kill is a player's; dynamite and barrels are not", "[missions]") {
    for (const char* cls : {"uWp06", "uWp07", "uWp08", "uWp0a"}) {
        INFO(cls);
        CHECK(ThrownExplosive(cls));
    }
    for (const char* cls : {"uWp6d", "uOm0934", "uOm0886", "uEm14", "uWp02", "uWp0c", ""}) {
        INFO(cls);
        CHECK_FALSE(ThrownExplosive(cls));
    }
}

TEST_CASE("an enemy in a player's hold is that player's melee kill; the neck snap's from behind", "[missions]") {
    const Hold neck = HoldOf("cEmAction_pl_act_attack_neck");
    CHECK(neck.held);
    CHECK(neck.back);
    const Hold thrown = HoldOf("cEmAction_pl_act_attack_throw");
    CHECK(thrown.held);
    CHECK_FALSE(thrown.back);
    for (const char* action : {"cEm10ActDmgFire", "cEm10ActWait", "cPlAction_pl_act_attack_neck", ""}) {
        INFO(action);
        CHECK_FALSE(HoldOf(action).held);
    }
}

TEST_CASE("a grenade's kill goes to the seat that last had a grenade in hand, else the first", "[missions]") {
    const double none[4] = {-100.0, -100.0, -100.0, -100.0};
    CHECK(ThrowerSeat(none, 1) == 0);
    CHECK(ThrowerSeat(none, 2) == 0);
    const double second[4] = {10.0, 12.5, -100.0, -100.0};
    CHECK(ThrowerSeat(second, 2) == 1);
    CHECK(ThrowerSeat(second, 1) == 0);  // solo: only the first
    const double first[4] = {14.0, 12.5, -100.0, -100.0};
    CHECK(ThrowerSeat(first, 2) == 0);
}

// A tester, 2026-12-04: "if you kill uroboros Aheri with a rocket launcher the game crash after the cutscene". The rocket's
// one shot puts her into cEm42ActDead with her health untouched; the mod counts a boss dead in its own death action.
TEST_CASE("a boss's own death action is its death; a killing attack or a damage fall is not", "[missions]") {
    for (const char* death : {"cEm42ActDead", "cEm40ActDead", "cEm44ActDie", "cEm84ActDieNormal", "cEm83ActDieNormal"}) {
        INFO(death);
        CHECK(OwnDeath(death));
    }
    for (const char* other : {"cEm80ActAtkSyutoDie", "cEm82DmgLastPinionDie", "cEm42ActWait", "cEm42ActCoreEnter", "cEm42ActCoreDamage",
                              "cEm80ActShrink", "cEmAction_pl_act_attack_neck", ""}) {
        INFO(other);
        CHECK_FALSE(OwnDeath(other));
    }
}
