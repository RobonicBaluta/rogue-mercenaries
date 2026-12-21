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

// 2026-12-21, online, arena 12, the user: "Wesked if he kills someone with the tornado the game is softlocked like with U-8".
TEST_CASE("Uroboros Wesker's tornado lets go once the one it killed is down, and gives the other player their input back", "[bosses]") {
    const HeldKill* tornado = FindHeldKill("uEm82", "cEm82AtkTornado");
    REQUIRE(tornado != nullptr);
    CHECK(std::string_view(tornado->after) == "cEm82ActWait");
    REQUIRE(tornado->victimIn != nullptr);
    CHECK(HeldKillEvent("cEm8ePlEvent_Tornado"));
    CHECK_FALSE(HeldKillEvent("cEm43ActCatchKill_Pl"));  // U-8 keeps a pointer to the one it holds
    CHECK_FALSE(HeldKillEvent("cPlAction_pl_act_wait"));
    CHECK_FALSE(HeldKillEvent(""));

    // An ordinary attack until it has caught somebody: never cut short, however long it runs.
    for (const double held : {1.0, tornado->played, kHeldKillLongest, 60.0}) {
        INFO(held);
        CHECK_FALSE(HeldKillEnds(*tornado, held, std::nullopt));
        CHECK_FALSE(HeldKillEnds(*tornado, held, 700));
        CHECK_FALSE(HeldKillEnds(*tornado, held, 700, true));
    }
    // Its victim down: once the kill has played.
    CHECK_FALSE(HeldKillEnds(*tornado, tornado->played - 0.1, 0));
    CHECK(HeldKillEnds(*tornado, tornado->played, 0));
    // The body stays in the event for the rest of the arena, and his next tornado finds it there: nothing to play again.
    CHECK(HeldKillEnds(*tornado, 0.0, 0, true));

    // The players' input it took is given back as soon as its victim is down with another player standing.
    CHECK(HeldKillFreesInput(*tornado, 0, true));
    CHECK_FALSE(HeldKillFreesInput(*tornado, 0, false));   // nobody left: the match ends as the game means it to
    CHECK_FALSE(HeldKillFreesInput(*tornado, 300, true));  // still alive in it
    CHECK_FALSE(HeldKillFreesInput(*tornado, std::nullopt, true));
    const HeldKill* u8 = FindHeldKill("uEm43", "cEm43ActCatchKill");
    REQUIRE(u8 != nullptr);
    CHECK_FALSE(HeldKillFreesInput(*u8, 0, true));  // U-8's freeze is the survivors' (online_survivors.h)
    CHECK_FALSE(HeldKillEnds(*u8, 0.0, 0, true));   // and a kill that starts afresh each time plays each time
}

TEST_CASE("Only the held kills are treated as held kills", "[bosses]") {
    CHECK(FindHeldKill("uEm82", "cEm82ActWait") == nullptr);
    CHECK(FindHeldKill("uEm80", "cEm82AtkTornado") == nullptr);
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

// U-8's trips as the saved logs have them: each cEm43ActShift by its id, the level as the game writes it (as a Shift ends).
TEST_CASE("U-8 is out of reach from the Shift that leaves the platform to the end of the one that comes back", "[bosses]") {
    struct Step {
        int level;
        const char* action;
        int id;
    };
    const auto away = [](const Step& s) { return U8Away(s.level, s.action, s.id) != nullptr; };
    const auto words = [](const char* where) { return std::string(where != nullptr ? where : "in reach"); };
    // The user's fight, 2026-12-20 18:08:29: up (15), its young dropped (33), down again (18).
    CHECK(away({kU8Platform, "cEm43ActShift", 15}));
    CHECK(away({kU8Ceiling, "cEm43ActChildAttack", 33}));
    CHECK(away({kU8Ceiling, "cEm43ActShift", 18}));
    CHECK_FALSE(away({kU8Platform, "cEm43ActRageEnd", 36}));
    // By the shaft to the ceiling: 17, 19, 33, 18.
    CHECK(away({kU8Platform, "cEm43ActShift", 17}));
    CHECK(away({kU8Shaft, "cEm43ActShift", 19}));
    CHECK(away({kU8Ceiling, "cEm43ActChildAttack", 33}));
    CHECK(away({kU8Ceiling, "cEm43ActShift", 18}));
    // From the shaft straight back.
    CHECK(away({kU8Shaft, "cEm43ActShift", 16}));
    CHECK(words(U8Away(kU8Platform, "cEm43ActShift", 15)) == "up on the ceiling");
    CHECK(words(U8Away(kU8Platform, "cEm43ActShift", 17)) == "down the shaft");
    // On the platform: its moves along the edge are Shifts too, and no other action is a trip whatever its id.
    for (int id = 3; id <= 6; ++id) CHECK_FALSE(away({kU8Platform, "cEm43ActShift", id}));
    CHECK_FALSE(away({kU8Platform, "cEm43ActHookB", 28}));
    CHECK_FALSE(away({kU8Platform, "cEm43ActWait", 15}));
    CHECK_FALSE(away({kU8Platform, "cEm43ActShift", 20}));
    CHECK_FALSE(away({kU8Platform, "cEm43ActShift", -1}));
    // A level that is none of the three holds no one.
    CHECK_FALSE(away({7, "cEm43ActShift", 18}));
    CHECK_FALSE(away({-1, "cEm43ActWait", 0}));
}

TEST_CASE("U-8's longest trip holds the others whole, one that never ends lets them go", "[bosses]") {
    BossSceneHold s;
    bool held = BossSceneHolds(s, "out of reach", 0.016, kBossAwayLongest);
    for (int i = 0; i < 310; ++i) held = BossSceneHolds(s, "out of reach", 0.1, kBossAwayLongest) && held;  // 31 s, the longest seen
    CHECK(held);
    CHECK(BossSceneHolds(s, "", 0.1, kBossSceneLongest));  // and a little after
    BossSceneHold stuck;
    held = true;
    for (int i = 0; i < 420; ++i) held = BossSceneHolds(stuck, "out of reach", 0.1, kBossAwayLongest);
    CHECK_FALSE(held);
    // A scene of its own keeps its own, shorter limit.
    BossSceneHold scene;
    for (int i = 0; i < 160; ++i) held = BossSceneHolds(scene, "cEm43ActDownStart", 0.1);
    CHECK_FALSE(held);
}

TEST_CASE("A player on the floor from the boss's own hit is a scene, from anyone else's is not", "[bosses]") {
    CHECK(KnockedDownByBoss("uEm43", "cPlAction_pl_act_damage_blow_l", 0.02));      // its hook, 18:08:57.9
    CHECK(KnockedDownByBoss("uEm43", "cPlAction_pl_act_damage_get_up_front", 2.6));  // up again 2.7 s after
    CHECK(KnockedDownByBoss("uEm43", "cPlAction_pl_act_damage_knock_down_2", 0.5));
    CHECK_FALSE(KnockedDownByBoss("uEm43", "cPlAction_pl_act_damage_common", 0.02));  // a flinch
    CHECK_FALSE(KnockedDownByBoss("uEm43", "cPlAction_pl_act_wait", 0.5));
    CHECK_FALSE(KnockedDownByBoss("uEm43", "cPlAction_pl_act_damage_blow_l", 30.0));  // another's hit, long after
    CHECK_FALSE(KnockedDownByBoss("uEm43", "cPlAction_pl_act_damage_blow_l", -1.0));
    CHECK_FALSE(KnockedDownByBoss("uEm84", "cPlAction_pl_act_damage_blow_l", 0.02));  // a boss with no scenes
}

TEST_CASE("What a scene does with a Licker: let go, land, its attack ended, then still", "[bosses]") {
    const auto licker = [](const char* action, bool holds, bool off, double air, bool stood) {
        return SceneHoldFor("uEm32", action, holds, off, air, stood);
    };
    CHECK(licker("cEm32ActWait", false, false, 0.0, false) == SceneHold::Still);
    CHECK(licker("cEm32ActRun", false, false, 0.0, false) == SceneHold::Still);
    // Its tongue round the player as U-8 goes up (18:08:33), the player's release still playing, its pounce on one lying down.
    CHECK(licker("cEm32ActTongueCatch", true, false, 0.0, false) == SceneHold::LetGo);
    CHECK(licker("cEm32ActDmgS", true, false, 0.0, false) == SceneHold::LetGo);
    CHECK(licker("cEm32ActMountHold", false, false, 0.0, true) == SceneHold::LetGo);  // the partner's
    // Off the ground: it lands first, however it got there, but not for ever.
    CHECK(licker("cEm32ActAtkJump", false, true, 0.3, false) == SceneHold::LetLand);
    CHECK(licker("cEm32ActDmgBlown", false, true, 0.3, true) == SceneHold::LetLand);
    CHECK(licker("cEm32ActDmgBlown", false, true, kSceneLandLongest, false) == SceneHold::Still);
    CHECK(licker("cEm32ActAtkJump", false, true, kSceneLandLongest, false) == SceneHold::StopMove);
    // In an attack as the scene begins: ended. One its brain starts while it is held goes no further than its first frame.
    for (const char* a : {"cEm32ActAtkTongue", "cEm32ActAtkScratch", "cEm32ActAtkUpper", "cEm32ActAtkJump"}) {
        CHECK(licker(a, false, false, 0.0, false) == SceneHold::StopMove);
        CHECK(licker(a, false, false, 0.0, true) == SceneHold::Still);
    }
    // Any other enemy of the fight: still, unless it has a player.
    CHECK(SceneHoldFor("uEm10", "cEm10ActAttack", false, false, 0.0, false) == SceneHold::Still);
    CHECK(SceneHoldFor("uEm10", "cEm10ActCatch", true, false, 0.0, true) == SceneHold::LetGo);
    // ... and one thrown off its player falls before it is held.
    CHECK(SceneHoldFor("uEm10", "cEm10ActDmgFlyoff", false, false, 0.0, false, 0.4) == SceneHold::LetLand);
    CHECK(SceneHoldFor("uEm10", "cEm10ActDmgFlyoff", false, false, 0.0, false, kSceneLandLongest) == SceneHold::Still);
}
