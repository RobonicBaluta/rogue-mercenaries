// The boss Jill flinches less (adapters/re5/src/boss_armor.h; the user, 2026-12-04: "make it that one in X attacks are not
// broken by shooting at her, and next shots after the first one deal decreasingly less damage until she finishes her
// animation, except for the focused fire one, so the one the she directly points and shoots at you").
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/boss_armor.h"

using namespace rmre5::bossarmor;

TEST_CASE("Jill's aimed fire is the opening; her other attacks may be armoured", "[director]") {
    for (const char* aim : {"cEm84ActReadyBgn", "cEm84ActReady", "cEm84ActReadyTurn", "cEm84ActFire"}) {
        INFO(aim);
        CHECK(FocusedFire(aim));
        CHECK_FALSE(Attack(aim));
    }
    for (const char* attack : {"cEm84ActAtckHiKick", "cEm84ActAtckAshibarai", "cEm84ActAtckAshibaraiHit", "cEm84ActAtckSliding",
                               "cEm84ActAtckCatch", "cEm84ActWideFire", "cEm84ActRollFire", "cEm84ActHang_Fire", "cEm84ActDashBgn",
                               "cEm84ActDash"}) {
        INFO(attack);
        CHECK(Attack(attack));
        CHECK_FALSE(FocusedFire(attack));
    }
    for (const char* other : {"cEm84ActWait", "cEm84ActWalk", "cEm84ActRoll", "cEm84ActDmgNormalU", "cEm84ActDieNormal", "cEm84ActReadyEnd"}) {
        INFO(other);
        CHECK_FALSE(Attack(other));
        CHECK_FALSE(FocusedFire(other));
    }
    CHECK(HurtReaction("cEm84ActDmgNormalU"));
    CHECK(HurtReaction("cEm84ActDmgSpecial"));
    CHECK_FALSE(HurtReaction("cEm84ActDieNormal"));  // never her death
    CHECK_FALSE(HurtReaction("cEm84ActRoll"));
}

// The user, 2026-12-04: "can you remove the possibility to "talk" to jill (boss) and "save" her?". A tester's run: DmgCore
// (the device hit), Caught, DownStripped, DownStrippedAtk.
TEST_CASE("every step of the story's rescue is one; nothing else of hers is", "[director]") {
    for (const char* step : {"cEm84ActDmgCore", "cEm84ActCaught", "cEm84ActPinioned", "cEm84ActPinionedAtk", "cEm84ActStripped",
                             "cEm84ActStrippedAtk", "cEm84ActStrippedEnd", "cEm84ActDownStripped", "cEm84ActDownStrippedAtk",
                             "cEm84ActDownStrippedEnd"}) {
        INFO(step);
        CHECK(RescueStep(step));
    }
    for (const char* other : {"cEm84ActDmgNormalU", "cEm84ActDmgSpecial", "cEm84ActCatch", "cEm84ActAtckCatch", "cEm84ActDieNormal",
                              "cEm84ActDieBlow", "cEm84ActWideFire", "cEm84ActRoll", "cEm84ActFire"}) {
        INFO(other);
        CHECK_FALSE(RescueStep(other));  // her own grab of a player (Catch, AtckCatch) and her death stay hers
    }
}

TEST_CASE("one in X of her attacks is armoured", "[director]") {
    int armoured = 0;
    for (int i = 0; i < 1000; ++i) armoured += Armoured(i / 1000.0, 3.0) ? 1 : 0;
    CHECK(armoured == 334);  // rolls 0.000 .. 0.333
    CHECK(Armoured(0.0, 1.0));
    CHECK(Armoured(0.99, 1.0));       // every attack
    CHECK_FALSE(Armoured(0.0, 0.0));  // not set: none
}

TEST_CASE("each hit after the first in one animation takes less, never under the floor; her aimed fire in full", "[director]") {
    CHECK(RepeatShare(1, 0.7, 0.25) == Catch::Approx(1.0));
    CHECK(RepeatShare(2, 0.7, 0.25) == Catch::Approx(0.7));
    CHECK(RepeatShare(3, 0.7, 0.25) == Catch::Approx(0.49));
    CHECK(RepeatShare(4, 0.7, 0.25) == Catch::Approx(0.343));
    CHECK(RepeatShare(6, 0.7, 0.25) == Catch::Approx(0.25));  // 0.168 under the floor
    Chain c;
    CHECK(TakeHit(c, "cEm84ActWideFire", 0.7, 0.25) == Catch::Approx(1.0));
    CHECK(TakeHit(c, "cEm84ActDmgNormalU", 0.7, 0.25) == Catch::Approx(0.7));  // her reaction: the same chain
    CHECK(TakeHit(c, "cEm84ActRoll", 0.7, 0.25) == Catch::Approx(0.49));
    CHECK_FALSE(ChainOver(c, "cEm84ActWideFire"));
    CHECK_FALSE(ChainOver(c, "cEm84ActDmgSpecial"));
    CHECK(ChainOver(c, "cEm84ActWalk"));  // on to something else
    // Her aimed fire: in full however many came before, and it adds none.
    CHECK(TakeHit(c, "cEm84ActFire", 0.7, 0.25) == Catch::Approx(1.0));
    CHECK(c.hits == 3);
    CHECK(ChainOver(c, "cEm84ActFire"));
    c = {};
    CHECK(TakeHit(c, "cEm84ActWalk", 0.7, 0.25) == Catch::Approx(1.0));  // a new chain: the first in full again
}
