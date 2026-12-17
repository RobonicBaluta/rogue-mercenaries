#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/boss_holds.h"

using namespace rmre5;

TEST_CASE("U-8 lets go of a fallen player once its kill has played", "[bosses]") {
    const HeldKill* u8 = FindHeldKill("uEm43", "cEm43ActCatchKill");
    REQUIRE(u8 != nullptr);
    CHECK(std::string_view(u8->after) == "cEm43ActWait");

    // The kill still plays: it keeps holding, even with the victim at 0.
    CHECK_FALSE(HeldKillEnds(*u8, 3.0, 0));
    // The victim is down and the kill has played: it fights on (the 2026-11-28 run held 95 s).
    CHECK(HeldKillEnds(*u8, 6.0, 0));
    CHECK(HeldKillEnds(*u8, 7.5, -20));
    // A victim still standing is not let go of early, and one that cannot be read waits for the longest hold.
    CHECK_FALSE(HeldKillEnds(*u8, 8.0, 500));
    CHECK_FALSE(HeldKillEnds(*u8, 8.0, std::nullopt));
    CHECK(HeldKillEnds(*u8, kHeldKillLongest, 500));
    CHECK(HeldKillEnds(*u8, kHeldKillLongest, std::nullopt));
}

TEST_CASE("Only the held kills are treated as held kills", "[bosses]") {
    CHECK(FindHeldKill("uEm43", "cEm43ActCatch") == nullptr);       // the grab itself (a held grenade may still answer it)
    CHECK(FindHeldKill("uEm43", "cEm43ActWait") == nullptr);
    CHECK(FindHeldKill("uEm40", "cEm43ActCatchKill") == nullptr);   // another class
    CHECK(FindHeldKill("uEm40", "cEm40ActNearCatchOk") == nullptr); // the Uroboros' hold is released elsewhere
}

TEST_CASE("U-8's scenes are its fall, the grenade and its own events on a player", "[bosses]") {
    // Discord "Nightmare U8 Cinematics" (2026-12-17): the Lickers attacked through these.
    CHECK(BossSceneAction("uEm43", "cEm43ActDownStart"));
    CHECK(BossSceneAction("uEm43", "cEm43ActGrenadDamageStart"));
    CHECK_FALSE(BossSceneAction("uEm43", "cEm43ActDown"));        // lying down, its mouth open: the players' moment to act
    CHECK_FALSE(BossSceneAction("uEm43", "cEm43ActShift"));
    CHECK_FALSE(BossSceneAction("uEm42", "cEm43ActDownStart"));   // another class

    CHECK(PlayerInBossEvent("uEm43", "cEm43GrenadDamageStart_Pl"));
    CHECK(PlayerInBossEvent("uEm43", "cEm43ActShakeAttack_Pl"));
    CHECK(PlayerInBossEvent("uEm43", "cEm43ActCatchKill_Pl"));
    CHECK_FALSE(PlayerInBossEvent("uEm43", "cEm32PlEvent_TongueCatch"));  // a Licker's own grab is not a scene
    CHECK_FALSE(PlayerInBossEvent("uEm43", "cPlAction_pl_act_wait"));
    CHECK_FALSE(PlayerInBossEvent("uEm43", "cEm43"));
    CHECK_FALSE(PlayerInBossEvent("uEm40", "cEm40ActNearCatchOk_Pl"));  // no scenes listed for the Uroboros
    CHECK_FALSE(PlayerInBossEvent("uEm43", "cEm430ActCatch_Pl"));  // another class that starts the same
}

TEST_CASE("A boss's scene holds the others while it plays and a little after", "[bosses]") {
    BossSceneHold s;
    CHECK_FALSE(BossSceneHolds(s, "", 0.016));
    bool held = true;
    for (int i = 0; i < 77; ++i) held = BossSceneHolds(s, "cEm43ActGrenadDamageStart", 0.1) && held;  // the grenade's 7.7 s
    CHECK(held);
    CHECK(BossSceneHolds(s, "", kBossSceneAfter - 0.05));  // the camera on its way back
    CHECK_FALSE(BossSceneHolds(s, "", 0.1));
    CHECK_FALSE(BossSceneHolds(s, "", 0.1));
}

TEST_CASE("A pause in a boss's scene uses up none of its hold", "[bosses]") {
    BossSceneHold s;
    CHECK(BossSceneHolds(s, "cEm43ActDownStart", 0.016));
    bool held = true;
    for (int i = 0; i < 5000; ++i) held = BossSceneHolds(s, "cEm43ActDownStart", 0.0) && held;  // the pause menu, long
    CHECK(held);
    CHECK(BossSceneHolds(s, "cEm43ActDownStart", 2.6));  // the rest of its fall
    // Paused in the tail too.
    CHECK(BossSceneHolds(s, "", 0.0));
    CHECK(BossSceneHolds(s, "", 0.0));
    CHECK(BossSceneHolds(s, "", kBossSceneAfter - 0.05));
    CHECK_FALSE(BossSceneHolds(s, "", 0.1));
}

TEST_CASE("A player left in a boss's event lets the others go, and the boss's next scene holds them again", "[bosses]") {
    // Split screen: player 2 fell in U-8's kill and stays in its event while player 1 fights on.
    BossSceneHold s;
    const char* stuck = "player 2 in cEm43ActCatchKill_Pl";
    CHECK(BossSceneHolds(s, stuck, 0.016));
    CHECK(BossSceneHolds(s, stuck, kBossSceneLongest - 0.1));
    CHECK(BossSceneHolds(s, stuck, 0.5));                    // past its longest: the tail
    CHECK_FALSE(BossSceneHolds(s, stuck, kBossSceneAfter));
    CHECK_FALSE(BossSceneHolds(s, stuck, 60.0));
    // U-8 falls while player 2 is still in it: that scene holds them.
    CHECK(BossSceneHolds(s, "cEm43ActDownStart", 0.016));
    CHECK(BossSceneHolds(s, "cEm43ActDownStart", 2.7));
    // Then the grenade, straight after its fall: its own count.
    CHECK(BossSceneHolds(s, "cEm43ActGrenadDamageStart", 0.016));
    CHECK(BossSceneHolds(s, "cEm43ActGrenadDamageStart", 7.7));
}
