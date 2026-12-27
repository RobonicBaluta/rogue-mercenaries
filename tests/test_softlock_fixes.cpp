// The softlock and crash fixes that had no test (the Smaller Improvements workshop, 2026-12-09: "every softlock or crash fix
// without an automatic test gets one"), from the next stage that never came to Browse Hosts' ping. Their decisions moved
// out of mod.cpp, hooks_combat.cpp, autopilot.cpp and online_sessions.cpp into game-free headers; each case names the fix.
#include <catch_amalgamated.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../adapters/re5/src/boss_holds.h"
#include "../adapters/re5/src/online_lobby_browser.h"
#include "../adapters/re5/src/player_rescues.h"
#include "../adapters/re5/src/re5_layout.h"
#include "../adapters/re5/src/sewers_scene.h"
#include "../adapters/re5/src/steam_ping.h"
#include "../adapters/re5/src/stuck_enemies.h"
#include "../adapters/re5/src/zero_health.h"

using namespace rmre5;

// ---- Bosses ------------------------------------------------------------------------------------------------------------

TEST_CASE("A boss's lethal hold lets the player go after 4 s, once (3af76c4)", "[softlocks][bosses]") {
    const BossHold* h = LethalHold("cEm40ActNearCatchOk");
    REQUIRE(h != nullptr);
    CHECK(std::string(h->escape) == "cEm40ActNearEscape");
    REQUIRE(LethalHold("cEm41ActNearCatchOk") != nullptr);
    REQUIRE(LethalHold("cEm82AtkDrillWait") != nullptr);
    CHECK(std::string(LethalHold("cEm82AtkDrillWait")->escape) == "cEm82AtkDrillRelease");
    CHECK(LethalHold("cEm40ActFarCatch") == nullptr);  // the far grabs pull in; they do not kill
    CHECK(LethalHold("") == nullptr);
    CHECK_FALSE(HoldReleaseDue(3.9, false));
    CHECK(HoldReleaseDue(4.0, false));
    CHECK_FALSE(HoldReleaseDue(10.0, true));
}

TEST_CASE("Wesker's knife-hand and the other scripted kills become a plain attack; the drill's a heavy hit, never the last point (8f825af)",
          "[softlocks][bosses]") {
    const ScriptedKill* k = FindScriptedKill("uEm81", "cEm80ActAtkSyutoStart");
    REQUIRE(k != nullptr);
    CHECK(std::string(k->instead) == "cEm80ActAtkKick");
    CHECK(k->hurt == 0.0);
    // Every part of the knife-hand, for both Weskers (2026-11-22: AtkSyutoDie began by itself at zero health).
    for (const char* cls : {"uEm80", "uEm81"}) {
        for (const char* part : {"cEm80ActAtkSyutoStart", "cEm80ActAtkSyuto", "cEm80ActAtkSyutoDie", "cEm80ActAtkMissile", "cEm80ActRokeUke"}) {
            INFO(cls << " " << part);
            CHECK(FindScriptedKill(cls, part) != nullptr);
        }
    }
    CHECK(FindScriptedKill("uEm40", "cEm80ActAtkSyutoStart") == nullptr);  // another class's action of that name
    CHECK(FindScriptedKill("uEm81", "cEm80ActAtkKick") == nullptr);
    const ScriptedKill* drill = FindScriptedKill("uEm82", "cEm82AtkDrillDie");
    REQUIRE(drill != nullptr);
    CHECK(drill->hurt == Catch::Approx(0.35));
    // Never under the game's dying line: health exactly 1 written straight in is the game's "in death" (no bleed-out under
    // way), as the anchor grab's mash found (Discord "Anchor Enemy No Escape", 2026-12-17).
    const int least = re5::off::kPlayerDownAtHp;
    REQUIRE(least > 1);
    CHECK(HealthAfterScriptedKill(1000, 1000, drill->hurt, least) == 650);
    CHECK(HealthAfterScriptedKill(200, 1000, drill->hurt, least) == least);
    CHECK(HealthAfterScriptedKill(1, 1000, drill->hurt, least) == 1);  // already down: their own
    for (int hp = least; hp <= 1000; ++hp) {
        INFO("health " << hp);
        REQUIRE(HealthAfterScriptedKill(hp, 1000, drill->hurt, least) >= least);
    }
}

TEST_CASE("A boss at zero health that fights on is given its fall; one falling by itself is left (48e3eee)", "[softlocks][bosses]") {
    const ScriptedFall* wesker = FindScriptedFall("uEm81");
    REQUIRE(wesker != nullptr);
    CHECK(std::string(wesker->action) == "cEm80ActShrink");
    CHECK(FindScriptedFall("uEm40") == nullptr);  // the Uroboros dies by itself
    CHECK(BossFallStep(nullptr, 0.5, "") == FallStep::ItsOwn);
    CHECK(BossFallStep(wesker, 0.0, "cEm80ActAtkGun") == FallStep::Start);  // a killing hit's own death starts at once
    CHECK(BossFallStep(wesker, 0.1, "cEm80ActShrink") == FallStep::Fell);
    CHECK(BossFallStep(wesker, 4.0, "cEm80ActWalk") == FallStep::Late);
    const ScriptedFall* popo = FindScriptedFall("uEm44");
    REQUIRE(popo != nullptr);
    CHECK(BossFallStep(popo, 0.1, "cEm44ActWalk") == FallStep::Wait);  // its own death may still come from the hit
    CHECK(BossFallStep(popo, 0.3, "cEm44ActWalk") == FallStep::Start);
    CHECK(BossFallStep(popo, 0.3, "cEm44ActDie") == FallStep::Fell);
    CHECK(BossFallStep(popo, 0.3, "cEm44ActAtkDie") == FallStep::Start);  // an attack is no fall, whatever its name
    CHECK(FallingByItself("cEm40ActDead"));
    CHECK_FALSE(FallingByItself("cEm40ActWalk"));
}

TEST_CASE("Fallen, a boss that attacks is put back in its fall, at most 20 times (0c841fe)", "[softlocks][bosses]") {
    CHECK(RefallDue("cEm80ActAtkSyutoDie", 0));
    CHECK(RefallDue("cEm80ActAtkKick", 19));
    CHECK_FALSE(RefallDue("cEm80ActAtkKick", 20));
    CHECK_FALSE(RefallDue("cEm80ActShrink", 0));
}

TEST_CASE("A dead boss stays in its fall while the run's end waits for its match (the boulder, 2026-12-09)", "[softlocks][bosses]") {
    // After FINISH the countdown is 0 and the mod counts the match ended; the dead Uroboros Wesker was free again and his
    // drill grab killed the player or left them "in death" (the game then dropped its time-up).
    CHECK(BossFallKept(true, false, false));
    CHECK(BossFallKept(false, true, true));
    CHECK_FALSE(BossFallKept(false, true, false));  // the game no longer lists him: the match's units are going
    CHECK_FALSE(BossFallKept(false, false, true));  // no run's end waiting: the match is over
}

TEST_CASE("A dead boss's event flags are cleared while its match lasts and while the stage change waits (4a7210d)",
          "[softlocks][bosses]") {
    CHECK(ClearDeadBossFlagsDue(true, true, true, 0.3, true, false));
    CHECK(ClearDeadBossFlagsDue(true, true, true, 5.0, false, true));  // the next stage never came: still cleared
    CHECK_FALSE(ClearDeadBossFlagsDue(true, true, true, 0.2, true, false));
    CHECK_FALSE(ClearDeadBossFlagsDue(true, true, true, 5.0, false, false));
    CHECK_FALSE(ClearDeadBossFlagsDue(false, true, true, 5.0, true, false));
    CHECK_FALSE(ClearDeadBossFlagsDue(true, false, true, 5.0, true, false));
    CHECK_FALSE(ClearDeadBossFlagsDue(true, true, false, 5.0, true, false));
}

// ---- Enemies at zero health (689a769; the hold's grace eed68fa) ---------------------------------------------------------------

TEST_CASE("An enemy at zero health still walking is given its death after 1 s and taken out 5 s on", "[softlocks][enemies]") {
    CHECK(ZeroHealthStepFor(0.9, false, "cEm10ActWalk", true, false) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(1.0, false, "cEm10ActWalk", true, false) == ZeroHealthStep::StartDeath);
    CHECK(ZeroHealthStepFor(5.9, false, "cEm10ActWalk", true, true) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(6.0, false, "cEm10ActWalk", true, true) == ZeroHealthStep::TakeOut);
    // Dying already, or holding the player / climbing (it cannot react): left.
    CHECK(ZeroHealthStepFor(30.0, false, "cEm10ActDieNormal", true, true) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(30.0, false, "", true, false) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(30.0, false, "cEm10ActWalk", false, false) == ZeroHealthStep::Wait);
}

TEST_CASE("A player's hold (a neck snap) keeps its enemy at zero 8 s before the watch steps in", "[softlocks][enemies]") {
    CHECK(ZeroHealthStepFor(7.9, true, "cEm10ActNeckSnap", true, false) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(8.0, true, "cEm10ActNeckSnap", true, false) == ZeroHealthStep::StartDeath);
    CHECK(ZeroHealthStepFor(12.9, true, "cEm10ActNeckSnap", true, true) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(13.0, true, "cEm10ActNeckSnap", true, true) == ZeroHealthStep::TakeOut);
}

TEST_CASE("The death an enemy is given: DieNormal, else Die, else a Dead that is not a head's", "[softlocks][enemies]") {
    CHECK(BestDeathAction({"cEm22ActWalk", "cEm22ActDead", "cEm22ActDie", "cEm22ActDieNormal"}) == 3);
    CHECK(BestDeathAction({"cEm22ActWalk", "cEm22ActDead", "cEm22ActDie"}) == 2);
    CHECK(BestDeathAction({"cEm22ActHeadDead", "cEm22ActDead"}) == 1);
    CHECK(BestDeathAction({"cEm22ActHeadDead", "cEm22ActWalk"}) == -1);
    CHECK(BestDeathAction({}) == -1);
    for (const char* dying : {"cEm10ActDie", "cEm10ActDead", "cEm10ActDeath", "cEm10ActErase", "cEm10ActFlyoff", "cEm10ActHeadExplosion"}) {
        CHECK(DyingAction(dying));
    }
    CHECK_FALSE(DyingAction("cEm10ActAtk"));
}

TEST_CASE("The Reaper blown apart is dying: no death is started over it", "[softlocks][enemies]") {
    CHECK(DyingAction("cEm34ActDisrupted"));
    CHECK(DyingAction("cEm34ActDie"));
    CHECK_FALSE(DyingAction("cEm34ActMove"));
    CHECK_FALSE(DyingAction("cEm34ActAtkCatch"));
    CHECK(ZeroHealthStepFor(30.0, false, "cEm34ActDisrupted", true, false) == ZeroHealthStep::Wait);
}

TEST_CASE("One counted dead back at the game's floor of 1 is the same unit; full health is another or its next form", "[softlocks][enemies]") {
    CHECK(BackFromZero(1, 1500, 1500, true));       // the Reaper after a blast (2026-12-12)
    CHECK_FALSE(BackFromZero(1500, 1500, 1500, true));  // a new Reaper at that address
    CHECK_FALSE(BackFromZero(3000, 3000, 1000, true));  // a Majini's plaga, the game's own next form
    CHECK_FALSE(BackFromZero(1, 1, 1, true));           // a chicken (1 health) at that address
    CHECK_FALSE(BackFromZero(1, 1500, 1500, false));    // another class
    CHECK_FALSE(BackFromZero(1, 1000, 1500, true));     // another maximum
}

// The "skinny adjule" of Discord 1582466102049382593 (split screen, 0.3.9b, 2026-12-15): dog 06E426C0 killed by the Overcharge
// at 11:58:00.097, its death started at 11:58:01.106, at 800 of 800 at 11:58:06.439, and never hit again.
TEST_CASE("A dead dog that tore its head open for new health is the same dog, put back to zero", "[softlocks][enemies]") {
    CHECK(BackFromZero(800, 800, 800, true, true));
    CHECK(BackFromZero(640, 800, 800, true, true));         // a burn's tick on it since
    CHECK(BackFromZero(1, 800, 800, true, false));          // the game's floor, as any enemy's
    CHECK_FALSE(BackFromZero(800, 800, 800, true, false));  // a new dog at that address: its head is whole
    CHECK_FALSE(BackFromZero(800, 800, 800, false, true));
    CHECK_FALSE(BackFromZero(1600, 1600, 800, true, true));  // another maximum (an elite)
    CHECK(TearsHeadForHealth("uEm30"));
    CHECK_FALSE(TearsHeadForHealth("uEm32"));
    CHECK_FALSE(TearsHeadForHealth("uEm10"));
}

TEST_CASE("A dog counted dead without the game's death mark is given its death at once, before it can tear its head", "[softlocks][enemies]") {
    CHECK(ZeroHealthStepFor(0.05, false, "cEm30ActRun", true, false, true) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(0.1, false, "cEm30ActRun", true, false, true) == ZeroHealthStep::StartDeath);
    CHECK(ZeroHealthStepFor(0.5, false, "cEm30ActRun", true, false, true) == ZeroHealthStep::StartDeath);  // the other dog's, back 0.5 s on
    CHECK(ZeroHealthStepFor(0.5, false, "cEm30ActRun", true, false, false) == ZeroHealthStep::Wait);       // marked: the game's own death
    CHECK(ZeroHealthStepFor(0.5, false, "cEm30ActJump", false, false, true) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(0.5, true, "cEm30ActRun", true, false, true) == ZeroHealthStep::Wait);  // in a player's hold
    CHECK(ZeroHealthStepFor(30.0, false, "cEm30ActDmgToDie", true, true, true) == ZeroHealthStep::Wait);
    CHECK(ZeroHealthStepFor(5.1, false, "cEm30ActRun", true, true, true) == ZeroHealthStep::TakeOut);
}

TEST_CASE("A dog thrown or lying from a hit needs only the mark: its fall ends in its death", "[softlocks][enemies]") {
    for (const char* down : {"cEm30ActDmgButtobi", "cEm30ActDmgDown", "cEm30ActDmgRunA"}) CHECK(DogKnockedDown(down));
    for (const char* up : {"cEm30ActRun", "cEm30ActDmgGetup", "cEm30ActDmgZuri", "cEm30ActNeckBite", "cEm30ActDmgToDie"}) {
        CHECK_FALSE(DogKnockedDown(up));
    }
}

TEST_CASE("The online host's dog killed outside a hit: its death, back to zero when it tears its head", "[softlocks][enemies]") {
    const auto next = [](OnlineDog& d, int hp, bool marked, bool torn, const char* action, bool canReact, double now) {
        return OnlineDogNext(d, 7, hp, 800, marked, true, torn, false, action, canReact, now);
    };
    OnlineDog dog;
    CHECK(next(dog, 0, false, false, "cEm30ActWait", true, 1.0) == OnlineDogStep::None);  // just made, its health not read yet
    CHECK(next(dog, 0, false, false, "cEm30ActWait", true, 2.0) == OnlineDogStep::None);
    CHECK(next(dog, 800, false, false, "cEm30ActRun", true, 3.0) == OnlineDogStep::None);
    CHECK(next(dog, 0, false, false, "cEm30ActRun", true, 4.0) == OnlineDogStep::None);
    CHECK(next(dog, 0, false, false, "cEm30ActRun", true, 4.2) == OnlineDogStep::StartDeath);
    CHECK(next(dog, 0, true, false, "cEm30ActDmgToDie", true, 4.3) == OnlineDogStep::None);
    CHECK(next(dog, 0, true, false, "cEm30ActDmgToDie", true, 9.0) == OnlineDogStep::None);

    OnlineDog refused;  // the game turned the action down: marked and still on its feet, asked again 1 s later
    CHECK(next(refused, 800, false, false, "cEm30ActRun", true, 1.0) == OnlineDogStep::None);
    CHECK(next(refused, 0, false, false, "cEm30ActRun", true, 2.0) == OnlineDogStep::None);
    CHECK(next(refused, 0, false, false, "cEm30ActRun", true, 2.2) == OnlineDogStep::StartDeath);
    CHECK(next(refused, 0, true, false, "cEm30ActRun", true, 3.0) == OnlineDogStep::None);
    CHECK(next(refused, 0, true, false, "cEm30ActRun", true, 3.3) == OnlineDogStep::StartDeath);

    OnlineDog jumper;  // in the air at zero, so its death waits, and it tears its head as it lands
    CHECK(next(jumper, 800, false, false, "cEm30ActJump", false, 1.0) == OnlineDogStep::None);
    CHECK(next(jumper, 0, false, false, "cEm30ActJump", false, 2.0) == OnlineDogStep::None);
    CHECK(next(jumper, 800, false, true, "cEm30ActTearHead", true, 3.0) == OnlineDogStep::BackToZero);
    CHECK(next(jumper, 0, false, true, "cEm30ActTearHead", true, 3.2) == OnlineDogStep::StartDeath);

    OnlineDog shot;  // a hit's kill: the game marked it
    CHECK(next(shot, 800, false, false, "cEm30ActRun", true, 1.0) == OnlineDogStep::None);
    CHECK(next(shot, 0, true, false, "cEm30ActDmgBlowF", true, 5.0) == OnlineDogStep::None);

    OnlineDog reused;  // another dog at a dead one's address: its network id differs
    CHECK(OnlineDogNext(reused, 7, 800, 800, false, true, false, false, "cEm30ActRun", true, 1.0) == OnlineDogStep::None);
    CHECK(OnlineDogNext(reused, 7, 0, 800, false, false, false, false, "cEm30ActNeckBite", true, 2.0) == OnlineDogStep::None);
    CHECK(OnlineDogNext(reused, 9, 800, 800, false, true, false, false, "cEm30ActRun", true, 3.0) == OnlineDogStep::None);

    OnlineDog torn;  // tore its head alive, as dogs do: nothing to put back
    CHECK(next(torn, 300, false, false, "cEm30ActRun", true, 1.0) == OnlineDogStep::None);
    CHECK(next(torn, 800, false, true, "cEm30ActTearHead", true, 2.0) == OnlineDogStep::None);
    CHECK(next(torn, 800, false, true, "cEm30ActRun", true, 3.0) == OnlineDogStep::None);
}

// The game hands a dog to the PC of the player it bites (0x009DB0A0), and that PC hands it back with its own health (0x0078CA00).
TEST_CASE("A dog at zero on the host while the guest's PC runs it dies once it is handed back", "[softlocks][enemies][online]") {
    const auto next = [](OnlineDog& d, int hp, bool marked, bool ownedHere, const char* action, double now) {
        return OnlineDogNext(d, 7, hp, 800, marked, ownedHere, false, false, action, true, now);
    };
    OnlineDog dog;
    CHECK(next(dog, 800, false, true, "cEm30ActRun", 1.0) == OnlineDogStep::None);
    CHECK(next(dog, 800, false, false, "cEm30ActNeckBite", 2.0) == OnlineDogStep::None);    // at the guest's throat
    CHECK(next(dog, 0, false, false, "cEm30ActNeckBiteHit", 3.0) == OnlineDogStep::None);   // the guest's special, applied by the host
    CHECK(next(dog, 0, false, false, "cEm30ActNeckBiteHit", 5.0) == OnlineDogStep::None);   // never marked while the guest's
    CHECK(next(dog, 800, false, true, "cEm30ActRun", 6.0) == OnlineDogStep::BackToZero);    // handed back, whole again
    CHECK(next(dog, 0, false, true, "cEm30ActRun", 6.2) == OnlineDogStep::StartDeath);
    CHECK(next(dog, 0, true, true, "cEm30ActDmgToDie", 6.3) == OnlineDogStep::None);

    OnlineDog still;  // handed back at zero
    CHECK(next(still, 800, false, true, "cEm30ActRun", 1.0) == OnlineDogStep::None);
    CHECK(next(still, 0, false, false, "cEm30ActNeckBite", 2.0) == OnlineDogStep::None);
    CHECK(next(still, 0, false, true, "cEm30ActRun", 3.0) == OnlineDogStep::StartDeath);

    OnlineDog alive;  // bit the guest and came back alive, never at zero: nothing to do
    CHECK(next(alive, 800, false, false, "cEm30ActNeckBite", 1.0) == OnlineDogStep::None);
    CHECK(next(alive, 400, false, true, "cEm30ActRun", 2.0) == OnlineDogStep::None);
    CHECK(next(alive, 800, false, true, "cEm30ActRun", 3.0) == OnlineDogStep::None);
}

// ---- Enemies stuck or out of reach (a410e1a; traps 6e567fc; cannot be moved 2d5f750; missing spawns 303ca93) -----------------

TEST_CASE("An enemy is moved only after 30 s unmoved far away in a quiet fight; a boss after 8 s", "[softlocks][enemies]") {
    CHECK_FALSE(StuckFar(false, false, 2000.0f, 25.0, 29.0));
    CHECK(StuckFar(false, false, 2000.0f, 25.0, 31.0));
    CHECK_FALSE(StuckFar(false, false, 2000.0f, 19.0, 31.0));  // the fight not quiet
    CHECK_FALSE(StuckFar(false, false, kStuckFar, 25.0, 31.0));  // not far
    CHECK_FALSE(StuckFar(true, false, 2000.0f, 25.0, 31.0));     // the very last one: its own rule
    CHECK(StuckFar(false, true, 2000.0f, 0.0, 8.5));
    CHECK_FALSE(StuckFar(false, true, 2000.0f, 0.0, 7.5));
    // One still down in the water it started in (the Stilt Village): close by too, the waits as ever.
    CHECK(StuckFar(false, false, 300.0f, 25.0, 31.0, true));
    CHECK_FALSE(StuckFar(false, false, 300.0f, 25.0, 29.0, true));
    CHECK_FALSE(StuckFar(false, false, 300.0f, 19.0, 31.0, true));
    CHECK_FALSE(StuckFar(true, false, 300.0f, 25.0, 31.0, true));
}

// Discord "Jill Boss Has No-Clip, ban her! She's Cheating!" (MrPatriot, 0.3.9f, 2026-12-18): "she teleported mid-attack". The
// stuck rescue moved Nightmare Jill three times as she fought from 11-24 m: each moment from their log.
TEST_CASE("A boss in the fight is not stuck: a clear line to the player, and hurt in the last 8 s or attacking in the last 12 s",
          "[softlocks][enemies]") {
    // 17:55:42 "uEm84 stuck 8 s at -983 1 971, 20 m from the player": her aim (cEm84ActReady) after her sweep, unhurt since she
    // came (19500/19500 from 17:55:17).
    CHECK(BossAttacking("uEm84", "cEm84ActReady"));
    CHECK(BossInFight(25.0, 0.0, true) == BossFight::Attacking);
    // 17:56:07 "stuck 13 s at -348 1 1255": her roll and burst, poisoned (Plague), her health going down every half second.
    CHECK(BossAttacking("uEm84", "cEm84ActRollFire"));
    CHECK(BossInFight(0.5, 0.0, true) == BossFight::Hurt);
    // 17:56:27 "stuck 12 s at -369 37 -735, 24 m from the player": mid-sweep (cEm84ActWideFire), unhurt 17 s.
    CHECK(BossAttacking("uEm84", "cEm84ActWideFire"));
    CHECK(BossInFight(17.0, 0.0, true) == BossFight::Attacking);
    // Between her bursts or sweeps (waiting, turning): still in the fight for a while after her last attack.
    CHECK(BossInFight(17.0, 3.0, true) == BossFight::Attacking);
    CHECK(BossInFight(17.0, kBossAttackMemory - 0.1, true) == BossFight::Attacking);
    CHECK(BossInFight(17.0, kBossAttackMemory, true) == BossFight::Out);
    CHECK(kBossAttackMemory > 10.0);  // the mod's sweep every 10 s (maps.json wide_fire_every) is within it
    // Behind a wall: stuck as before, firing at it or poisoned (Toxic's stacks tick until death) as it may be.
    CHECK(BossInFight(17.0, 0.0, false) == BossFight::Out);
    CHECK(BossInFight(0.2, 0.0, false) == BossFight::Out);
    // Standing about unhurt with nothing between: as before too.
    CHECK(BossInFight(kBossStuckSeconds, 1.0e9, true) == BossFight::Out);
    CHECK(BossInFight(kBossStuckSeconds - 0.1, 1.0e9, true) == BossFight::Hurt);
    // Her other attacks count; her standing, turning, entrance and reels do not.
    for (const char* a : {"cEm84ActAtckHiKick", "cEm84ActAtckSliding", "cEm84ActDash", "cEm84ActFire", "cEm84ActReadyBgn", "cEm84ActHang_Fire"}) {
        INFO(a);
        CHECK(BossAttacking("uEm84", a));
    }
    for (const char* a : {"cEm84ActWait", "cEm84ActTurn", "cEm84ActAppear", "cEm84ActDmgNormalU", "cEm84ActRoll", "cEm84ActWalk"}) {
        INFO(a);
        CHECK_FALSE(BossAttacking("uEm84", a));
    }
    // Other bosses by their action's name; the Uroboros walking into a door (the rule's first case) is no attack.
    CHECK(BossAttacking("uEm41", "cEm41ActAtckTail"));
    CHECK(BossAttacking("uEm43", "cEm43ActShakeAttack_Pl"));
    CHECK_FALSE(BossAttacking("uEm40", "cEm40ActWalk"));
    CHECK(BossInFight(30.0, 1.0e9, false) == BossFight::Out);
}

TEST_CASE("One of the last three, quiet 25 s and 15 m away, is pulled in; never a boss nor the very last", "[softlocks][enemies]") {
    CHECK(Straggler(false, false, 3, 26.0, 1600.0f));
    CHECK_FALSE(Straggler(false, false, 4, 26.0, 1600.0f));
    CHECK_FALSE(Straggler(false, false, 3, 24.0, 1600.0f));
    CHECK_FALSE(Straggler(false, false, 3, 26.0, 1400.0f));
    CHECK_FALSE(Straggler(false, true, 3, 26.0, 1600.0f));
    CHECK_FALSE(Straggler(true, false, 1, 26.0, 1600.0f));
}

TEST_CASE("One of the last that goes back after two moves is finished so the arena ends; never a boss", "[softlocks][enemies]") {
    CHECK(CannotBeMoved(2, 3, false, 5.0));
    CHECK_FALSE(CannotBeMoved(1, 3, false, 5.0));
    CHECK_FALSE(CannotBeMoved(2, 4, false, 5.0));
    CHECK_FALSE(CannotBeMoved(2, 3, true, 5.0));
    CHECK_FALSE(CannotBeMoved(2, 3, false, 4.0));
}

TEST_CASE("Moves come one at a time: an enemy's own 15 s apart, anyone's 6 s; the last one's pull any time", "[softlocks][enemies]") {
    CHECK_FALSE(MoveDue(false, false, false, false, 100.0, 100.0));
    CHECK(MoveDue(true, false, false, false, 15.0, 6.0));
    CHECK_FALSE(MoveDue(true, false, false, false, 14.0, 6.0));
    CHECK_FALSE(MoveDue(true, false, false, false, 15.0, 5.0));
    CHECK(MoveDue(true, false, false, true, 15.0, 0.0));  // a boss waits for nobody else
    CHECK(MoveDue(false, false, true, false, 0.0, 6.0));
    CHECK(MoveDue(false, true, false, false, 20.0, 7.0));
}

TEST_CASE("A dog no nearer to anyone for 10 s behind a wall is moved, the fight's quiet aside (enemy-issues, 2026-12-14)",
          "[softlocks][enemies]") {
    // Pacing behind a fence 12 m away, never nearer: asked about walls from 8 s, stuck at 10 s with the wall seen 2 s.
    GroundClosing c;
    double now = 0.0;
    c.Step(1200.0f, false, now);
    for (; now < 7.9; now += 0.5) {
        c.Step(now == 0.0 ? 1200.0f : 1250.0f, false, now);
        CHECK_FALSE(c.AskWalls(true, false, 1250.0f, now));
    }
    for (; now < 10.0; now += 0.5) {
        c.Step(1180.0f, false, now);  // 20 cm nearer is no nearer
        REQUIRE(c.AskWalls(true, false, 1180.0f, now));
        c.Walled(true, now);
        CHECK_FALSE(c.Stuck(true, false, 1180.0f, now));
    }
    c.Step(1180.0f, false, now);
    c.Walled(true, now);
    CHECK(c.Stuck(true, false, 1180.0f, now));
    CHECK(c.NoNearerFor(now) == Catch::Approx(10.0));
    // Never a boss, never one not ground-bound, never one this close.
    CHECK_FALSE(c.Stuck(true, true, 1180.0f, now));
    CHECK_FALSE(c.Stuck(false, false, 1180.0f, now));
    CHECK_FALSE(c.Stuck(true, false, 250.0f, now));
    // One open line to a player (it can walk to them) and the wait for the wall starts over.
    c.Walled(false, now);
    CHECK_FALSE(c.Stuck(true, false, 1180.0f, now));
    c.Walled(true, now + 0.5);
    CHECK_FALSE(c.Stuck(true, false, 1180.0f, now + 2.0));
    CHECK(c.Stuck(true, false, 1180.0f, now + 2.5));
    // A metre nearer, hurt, or moved: its 10 s start over.
    GroundClosing nearer = c;
    nearer.Step(1050.0f, false, now + 3.0);
    CHECK(nearer.NoNearerFor(now + 3.0) == Catch::Approx(0.0));
    CHECK_FALSE(nearer.Stuck(true, false, 1050.0f, now + 3.0));
    GroundClosing hurt = c;
    hurt.Step(1180.0f, true, now + 3.0);
    CHECK_FALSE(hurt.Stuck(true, false, 1180.0f, now + 3.0));
    c.Moved();
    c.Step(1500.0f, false, now + 3.0);
    CHECK(c.NoNearerFor(now + 3.0) == Catch::Approx(0.0));
    // Spacing as every move: its own 15 s apart and anyone's 6 s.
    CHECK(MoveDue(true, false, false, false, 1.0e9, 6.0));
    CHECK_FALSE(MoveDue(true, false, false, false, 1.0e9, 5.0));
}

TEST_CASE("An enemy 30 m under the map's floor fell out: moved back once, finished when it falls again; never a boss",
          "[softlocks][enemies]") {
    // Discord "enemy outside the map" (2026-12-12): The Port's points go down to -393, its dog was found at -93890 and
    // "16 m from the player" (flat); a dog at -18691 under points at 0 to 600.
    const std::vector<std::array<double, 3>> port = {{-2564, -393, -4159}, {44, 56, -1985}, {-495, 320, -6272}};
    const std::vector<std::array<double, 3>> standing = {{-878, -5, -899}};
    double floor = 0.0;
    REQUIRE(MapFloor(port, standing, floor));
    CHECK(floor == -393.0);
    CHECK(FellOut(false, -93890.0, floor));
    CHECK(FellOut(false, -18849.0, floor));
    CHECK_FALSE(FellOut(false, floor - kFellBelow + 1.0, floor));  // a lower floor the points miss: not yet
    CHECK_FALSE(FellOut(false, -400.0, floor));
    CHECK_FALSE(FellOut(true, -93890.0, floor));  // a boss goes under on purpose (the Uroboros, U-8)
    // A player below every point (a pit) is the floor.
    const std::vector<std::array<double, 3>> pit = {{0, -1500, 0}};
    REQUIRE(MapFloor(port, pit, floor));
    CHECK(floor == -1500.0);
    CHECK_FALSE(FellOut(false, -4000.0, floor));
    // Nothing known: no floor, nothing falls.
    CHECK_FALSE(MapFloor({}, {}, floor));
    // Its last spot on the map: down to 2.5 m under the floor.
    CHECK(OnMap(-393.0 - kOnMapBand, -393.0));
    CHECK_FALSE(OnMap(-393.0 - kOnMapBand - 1.0, -393.0));
    // The first fall moves it back (once anyone's last move is kMoveSpacing old); the second finishes it.
    CHECK(OutOfMapNext(0, kMoveSpacing) == OutOfMapStep::Move);
    CHECK(OutOfMapNext(0, kMoveSpacing - 0.5) == OutOfMapStep::Wait);
    CHECK(OutOfMapNext(1, 0.0) == OutOfMapStep::Finish);
    CHECK(OutOfMapNext(1, 100.0) == OutOfMapStep::Finish);
    // A move and three finish tries; one still standing after them goes back to the stuck and last ones' rules.
    CHECK(FallRuleOwns(0));
    CHECK(FallRuleOwns(kFallTries - 1));
    CHECK_FALSE(FallRuleOwns(kFallTries));
}

TEST_CASE("A spot an enemy stood stuck at keeps others 4 m away, 64 spots a match at most", "[softlocks][enemies]") {
    TrapSpots t;
    CHECK(t.Note({0, 0, 0}));
    CHECK_FALSE(t.Note({300, 0, 0}));  // near a known one
    CHECK(t.Near({0, 399, 0}));
    CHECK_FALSE(t.Near({0, 401, 0}));
    for (int i = 1; i < 80; ++i) t.Note({i * 1000.0, 0, 0});
    CHECK(t.size() == kMaxTrapSpots);
    t.Clear();
    CHECK(t.size() == 0);
    CHECK_FALSE(t.Near({0, 0, 0}));
}

TEST_CASE("A spawn that never shows in the enemy list is counted dead after 2 s", "[softlocks][enemies]") {
    CHECK_FALSE(SpawnNeverShowed(false, false, 10.0, 11.9));
    CHECK(SpawnNeverShowed(false, false, 10.0, 12.0));
    CHECK_FALSE(SpawnNeverShowed(true, false, 10.0, 20.0));
    CHECK_FALSE(SpawnNeverShowed(false, true, 10.0, 20.0));
    CHECK_FALSE(SpawnNeverShowed(false, false, -1.0, 20.0));
}

// ---- Players -------------------------------------------------------------------------------------------------------------

TEST_CASE("A co-op fall with a player standing is no game over and the freeze is taken back (303ca93)", "[softlocks][coop]") {
    const std::vector<PlayerSeen> oneDown{{kControlHuman, true}, {kControlHuman, false}};
    const std::vector<PlayerSeen> bothDown{{kControlHuman, true}, {kControlHuman, true}};
    const std::vector<PlayerSeen> none{{kControlHuman, false}, {kControlHuman, false}};
    CHECK(StandingHumans(oneDown) == 1);
    CHECK(FallWithSurvivor(oneDown));
    CHECK_FALSE(FallWithSurvivor(bothDown));
    CHECK_FALSE(FallWithSurvivor(none));
    CHECK(AnswerGameOverCheck(true, false, true, FallWithSurvivor(oneDown), false) == GameOverAnswer::CoopFall);
    // The mod ends the match itself (a stage change with a player down): the game's own check.
    CHECK(AnswerGameOverCheck(true, true, true, true, false) == GameOverAnswer::Game);
    CHECK(AnswerGameOverCheck(true, false, true, FallWithSurvivor(bothDown), false) == GameOverAnswer::Game);
}

TEST_CASE("A computer partner's fall in a run keeps the player's HUD and is no game over (f14062e)", "[softlocks][coop]") {
    const std::vector<PlayerSeen> partnerDown{{kControlHuman, false}, {kControlComputer, true}};
    const std::vector<PlayerSeen> humanDown{{kControlHuman, true}, {kControlComputer, false}};
    CHECK(ComputerPartnerDown(partnerDown));
    CHECK_FALSE(ComputerPartnerDown(humanDown));
    CHECK_FALSE(ComputerPartnerDown({{kControlHuman, true}, {kControlComputer, true}}));
    CHECK(AnswerGameOverCheck(false, false, true, false, true) == GameOverAnswer::PartnerFall);
    CHECK(AnswerGameOverCheck(false, false, false, false, true) == GameOverAnswer::Game);  // no run: the story's way
    CHECK(AnswerGameOverCheck(false, true, true, false, true) == GameOverAnswer::Game);
}

TEST_CASE("A co-op player is down 2 s into a death action, or a minute at zero whatever they play (1cce20e)", "[softlocks][coop]") {
    CHECK_FALSE(SeatCountsDown(1.9, "cPlAction_pl_act_die_common"));
    CHECK(SeatCountsDown(2.0, "cPlAction_pl_act_die_common"));
    CHECK_FALSE(SeatCountsDown(30.0, "cPlAction_pl_act_dying"));  // bleeding out: the other can still help them up
    CHECK_FALSE(SeatCountsDown(59.9, "cPlAction_pl_act_dying"));
    CHECK(SeatCountsDown(60.0, "cPlAction_pl_act_dying"));
}

TEST_CASE("A dying player's camera left in the other half of a split screen goes back once their death has run "
          "(Discord 1582433213698154596)", "[softlocks][coop]") {
    const std::uintptr_t p1 = 0x1000, p2 = 0x2000, event = 0x3000;
    const std::vector<DyingView> dogKill{{p1, false}, {p2, true}};
    // P2 bitten to death while P1's half still showed P2's dying camera.
    CHECK(DyingViewLeft({{p1, p2, p2}}, dogKill) == 1);
    // The other way round, P1 the one killed (P2's half is the second view; the first has no swap).
    CHECK(DyingViewLeft({{0, 0, p1}, {p2, p1, p1}}, {{p1, true}, {p2, false}}) == 0);
    // Still dying, so the partner can save them: the game's own countdown takes the camera back.
    CHECK(DyingViewLeft({{p1, p2, p2}}, {{p1, false}, {p2, false}}) == -1);
    // Dead with nothing swapped, or the view already on its own camera again.
    CHECK(DyingViewLeft({}, dogKill) == -1);
    CHECK(DyingViewLeft({{0, p2, p2}}, dogKill) == -1);
    CHECK(DyingViewLeft({{p2, p2, p2}}, dogKill) == -1);
    // A record left from a match that ended mid-swap: the view has its own camera, whatever the record says.
    CHECK(DyingViewLeft({{p1, p2, p1}}, dogKill) == -1);
    // Another camera is shown (an event's), or the player standing is the one shown.
    CHECK(DyingViewLeft({{p1, event, event}}, dogKill) == -1);
    CHECK(DyingViewLeft({{p2, p1, p1}}, dogKill) == -1);
    // A player without a camera never matches, not even a view with none.
    CHECK(DyingViewLeft({{p1, p2, p2}}, {{0, true}}) == -1);
    CHECK(DyingViewLeft({{p1, 0, 0}}, {{0, true}}) == -1);
}

TEST_CASE("A split screen's half on another camera after a fall gets its own player's camera back "
          "(Discord 1585851395037331639)", "[softlocks][coop]") {
    const std::uintptr_t p1 = 0x05E55740, p2 = 0x05E146E0, dogShot = 0x07000000, sheva = 0x06100000;
    // Mr.Worlds' log, 20:35:12: after the dog's kill both halves showed one camera, neither player's own.
    const std::vector<SplitHalf> dogKill{{0, dogShot, p1}, {1, dogShot, p2}};
    CHECK(HalvesOffTheirCamera(dogKill) == std::vector<int>{0, 1});
    // The December case: the fallen player's own camera left in the survivor's half.
    CHECK(HalvesOffTheirCamera({{0, p1, p1}, {1, p1, p2}}) == std::vector<int>{1});
    // Every other fall: each half on its own player's camera, nothing to do.
    CHECK(HalvesOffTheirCamera({{0, p1, p1}, {1, p2, p2}}).empty());
    // A half with no player, or no camera, is never touched.
    CHECK(HalvesOffTheirCamera({{0, dogShot, 0}, {1, 0, p2}}).empty());
    // A standing player's own camera is the game's (Josh's backup Sheva at 1 health shown in a half; a camera event).
    CHECK(HalvesOffTheirCamera({{0, p1, p1}, {1, sheva, p2, true}}).empty());

    // The dog's kill: the kill's own shot plays 2 s, then both halves get their own cameras back.
    std::array<HalfClock, kSplitClocks> clocks{};
    CHECK(HalvesDue(dogKill, clocks, 100.0, true, true, false).empty());
    CHECK(HalvesDue(dogKill, clocks, 101.9, true, true, false).empty());
    CHECK(HalvesDue(dogKill, clocks, 100.0 + kHalvesBackAfter, true, true, false) == std::vector<int>{0, 1});
    // Back on their own cameras, then the game puts the same camera back (an event that never ends): taken away at once.
    CHECK(HalvesDue({{0, p1, p1}, {1, p2, p2}}, clocks, 102.1, true, true, false).empty());
    CHECK(HalvesDue(dogKill, clocks, 102.2, true, true, false) == std::vector<int>{0, 1});
    // Later in the arena another camera (a fresh event): its own 2 s, though the fall was long ago.
    const std::vector<SplitHalf> later{{0, p1, p1}, {1, dogShot + 0x100, p2}};
    CHECK(HalvesDue(later, clocks, 130.0, true, true, false).empty());
    CHECK(HalvesDue(later, clocks, 131.9, true, true, false).empty());
    CHECK(HalvesDue(later, clocks, 132.0, true, true, false) == std::vector<int>{1});

    // The one standing is in a grab: its camera is the game's; the clock runs on and the half is given back once free.
    clocks = {};
    CHECK(HalvesDue(dogKill, clocks, 200.0, true, true, true).empty());
    CHECK(HalvesDue(dogKill, clocks, 205.0, true, true, true).empty());
    CHECK(HalvesDue(dogKill, clocks, 205.1, true, true, false) == std::vector<int>{0, 1});
    // Both down: the game over's camera is the game's.
    clocks = {};
    CHECK(HalvesDue(dogKill, clocks, 300.0, true, false, false).empty());
    CHECK(HalvesDue(dogKill, clocks, 310.0, true, false, false).empty());
    // Nobody down: a half off its camera is the game's (a grab, an event), and its clock stops.
    clocks = {};
    CHECK(HalvesDue(dogKill, clocks, 400.0, false, true, false).empty());
    CHECK(HalvesDue(dogKill, clocks, 410.0, false, true, false).empty());
    CHECK(clocks[0].since < 0.0);
    CHECK(HalvesDue(dogKill, clocks, 411.0, true, true, false).empty());  // a fall: the 2 s start now
    CHECK(HalvesDue(dogKill, clocks, 413.0, true, true, false) == std::vector<int>{0, 1});

    // A grab is an action an enemy put the player in (the log's own names); the player's own actions are not.
    CHECK(HeldByEnemy("cEm30PlEvent_NeckBiteHit"));
    CHECK(HeldByEnemy("cEm10ActNeckHang_PL"));
    CHECK(HeldByEnemy("cEm22ActAtkCutsDown_PL"));
    CHECK_FALSE(HeldByEnemy("cPlAction_pl_act_weapon_fire"));
    CHECK_FALSE(HeldByEnemy("cPlAction_pl_act_damage_common"));
    CHECK_FALSE(HeldByEnemy("cEm"));
    CHECK_FALSE(HeldByEnemy(""));
}

TEST_CASE("A jump down at a no_jump_down place is refused; one that holds a player 6 s puts them back (a6b257d)", "[softlocks][players]") {
    CHECK(JumpDownAction("cPlAction_pl_act_jump_down"));
    CHECK(JumpDownAction("cPlAction_pl_act_jump_down_end"));
    CHECK_FALSE(JumpDownAction("cPlAction_pl_act_jump"));
    CHECK(JumpRefused(28544.0 + 1000.0, -92638.0, 28544.0, -92638.0, 1500.0));
    CHECK_FALSE(JumpRefused(28544.0 + 1600.0, -92638.0, 28544.0, -92638.0, 1500.0));
    CHECK_FALSE(JumpHeldTooLong(5.9));
    CHECK(JumpHeldTooLong(6.0));
}

TEST_CASE("A player on their last point, or alive but marked dying, is lifted so the stage change's time-up is taken (3f9d1c3, 6015268)",
          "[softlocks][players]") {
    CHECK(LiftFromLastPointDue(1));
    CHECK_FALSE(LiftFromLastPointDue(0));  // fallen: not this
    CHECK_FALSE(LiftFromLastPointDue(2));
    CHECK(kLiftedHealth == 2);
    constexpr std::uint32_t mark = 0x2;
    CHECK(StillMarkedDying(387, 0x2, 0, mark));
    CHECK(StillMarkedDying(387, 0, 0x6, mark));
    CHECK_FALSE(StillMarkedDying(387, 0x4, 0x4, mark));
    CHECK_FALSE(StillMarkedDying(0, 0x2, 0x2, mark));
    CHECK(WithoutDeathMark(0x7, mark) == 0x5);
    CHECK(WithoutDeathMark(0x5, mark) == 0x5);
}

TEST_CASE("The mod's own hurt never writes the game's \"in death\" health of 1 (Discord \"Anchor Enemy No Escape\")",
          "[softlocks][players]") {
    // A stop's hurt, the Frailty curse's drain and an online stop's: written straight in, 1 is the game's "in death" (no
    // bleed-out under way) and the next action's end kills; the dying line keeps a standing player standing.
    const int least = re5::off::kPlayerDownAtHp;
    REQUIRE(least > 1);
    CHECK(LiftFromLastPointDue(1));                               // what the game reads as death once written...
    CHECK_FALSE(LiftFromLastPointDue(HealthAfterOwnHurt(294, 500, least)));  // ...is never what the hurt leaves
    CHECK(HealthAfterOwnHurt(1000, 300, least) == 700);
    CHECK(HealthAfterOwnHurt(294, 500, least) == least);
    CHECK(HealthAfterOwnHurt(3, 1, least) == least);
    CHECK(HealthAfterOwnHurt(500, 0, least) == 500);
    CHECK(HealthAfterOwnHurt(500, -20, least) == 500);  // a hurt never heals
    CHECK(HealthAfterOwnHurt(1, 100, least) == 1);       // already down (bleeding out): their own
    CHECK(HealthAfterOwnHurt(0, 100, least) == 0);
    for (int hp = least; hp <= 1000; ++hp) {
        INFO("health " << hp);
        REQUIRE(HealthAfterOwnHurt(hp, 1000, least) == least);
    }
}

TEST_CASE("A cheat death gets the player up with its share, from low health too (Discord \"Sherry's G-Virus\")", "[players][perks]") {
    // Sherry with G-Virus: 800 health, half of it back; the game's dying line is 2.
    constexpr int kLine = 2;
    // The reporter's runs: killing blows at 94, 134, 16, 83 health left her there with the charge spent; now she gets up.
    CHECK(CheatDeathOutcome(94, 800, 300, 400, kLine) == CheatDeathStep{0, 400});
    CHECK(CheatDeathOutcome(83, 720, 82, 360, kLine) == CheatDeathStep{0, 360});
    // Full health and a huge hit (a chainsaw): cut to the share, as before.
    CHECK(CheatDeathOutcome(800, 800, 9999, 400, kLine) == CheatDeathStep{400, 0});
    // A hit leaving 2 is the game's dying too: caught. One leaving 3 is no killing blow here: taken as it is.
    CHECK(CheatDeathOutcome(300, 800, 298, 400, kLine) == CheatDeathStep{0, 400});
    CHECK(CheatDeathOutcome(300, 800, 297, 400, kLine) == CheatDeathStep{297, 0});
    // Already dying (held at 1): lifted, which the game's AddHp turns into getting up.
    CHECK(CheatDeathOutcome(1, 800, 1, 400, kLine) == CheatDeathStep{0, 400});
    // At the share already: nothing taken, nothing to lift. A share above the maximum stops at it.
    CHECK(CheatDeathOutcome(400, 800, 500, 400, kLine) == CheatDeathStep{0, 0});
    CHECK(CheatDeathOutcome(50, 300, 100, 400, kLine) == CheatDeathStep{0, 300});
}

TEST_CASE("Dying as the stage ended, the next arena starts with the revive share, not dying again (3a0aeb1)", "[softlocks][players]") {
    CHECK(ArrivalHealth(1, 1000, 1000, 0.3) == 300);
    CHECK(ArrivalHealth(2, 1000, 1000, 0.3) == 300);
    CHECK(ArrivalHealth(2, 1000, 1000, 0.001) == 3);  // at least 3
    CHECK(ArrivedDying(2, 1000));
    CHECK_FALSE(ArrivedDying(3, 1000));
    CHECK(ArrivalHealth(500, 1000, 1000, 0.3) == 500);  // the carried health as ever
    CHECK(ArrivalHealth(1000, 1000, 1000, 0.3) == -1);  // no less than the match's own: left
    CHECK(ArrivalHealth(-1, 1000, 1000, 0.3) == -1);    // nothing carried
}

// ---- Online ----------------------------------------------------------------------------------------------------------------

TEST_CASE("A Reunion character's costume slot takes an empty record's rank instead of crashing the ready lobby (da68ea1)",
          "[softlocks][online]") {
    CHECK(online_lobby::SeatHasRecord(false, 1, 7, 7));
    CHECK_FALSE(online_lobby::SeatHasRecord(false, 1, 7, 8));
    CHECK_FALSE(online_lobby::SeatHasRecord(false, 1, 7, 17));  // Rebecca's slot
    CHECK(online_lobby::SeatHasRecord(true, 2, 7, 9));
    CHECK_FALSE(online_lobby::SeatHasRecord(true, 2, 7, 10));
    CHECK_FALSE(online_lobby::SeatHasRecord(true, 3, 0, 0));
    CHECK_FALSE(online_lobby::SeatHasRecord(false, 2, 0, 0));
    CHECK_FALSE(online_lobby::SeatHasRecord(false, 0, 8, 0));
    CHECK(online_lobby::kNoRecordRank == 6);
}

TEST_CASE("A native search that never answers gives up after 20 s, a join after 2 minutes (303ca93)", "[softlocks][online]") {
    using online_lobby::State;
    CHECK_FALSE(online_lobby::BrowserGivesUp(State::Searching, 20000));
    CHECK(online_lobby::BrowserGivesUp(State::Searching, 20001));
    CHECK_FALSE(online_lobby::BrowserGivesUp(State::Joining, 120000));
    CHECK(online_lobby::BrowserGivesUp(State::Joining, 120001));
    CHECK_FALSE(online_lobby::BrowserGivesUp(State::Browsing, 1000000));
    CHECK_FALSE(online_lobby::BrowserGivesUp(State::Hidden, 1000000));
}

TEST_CASE("Browse Hosts' ping uses Steam's real slots and trusts slot 1 only when it answers as the status (20e6e18)",
          "[softlocks][online]") {
    // Slot 1 is GetRelayNetworkStatus, never InitRelayNetworkAccess (Valve's inline CheckPingDataUpToDate, slot 7).
    CHECK(steamping::kSlotRelayStatus == 1);
    CHECK(steamping::kSlotCheckPingData == 7);
    CHECK(steamping::kSlotLocalPing == 2);
    CHECK(steamping::kSlotEstimateFromHere == 4);
    CHECK(steamping::kSlotPingToText == 5);
    CHECK(steamping::kSlotPingFromText == 6);
    CHECK(steamping::kInitRelayMaxAge == 1e10f);
    CHECK(steamping::RelayStatusTrusted(false, 100, 100));
    CHECK(steamping::RelayStatusTrusted(false, -10, -10));
    CHECK_FALSE(steamping::RelayStatusTrusted(true, 100, 100));     // a fault left steamclient's lock taken
    CHECK_FALSE(steamping::RelayStatusTrusted(false, 100, 3));      // not the status's own field
    CHECK_FALSE(steamping::RelayStatusTrusted(false, 0x1234, 0x1234));  // no availability: another vtable
    CHECK_FALSE(steamping::RelayStatusTrusted(false, INT32_MIN, INT32_MIN));
}

// ---- The Sewers --------------------------------------------------------------------------------------------------------

namespace {
// The two steps of the game's own update (0x00761550) that sewers_scene.h is about, for the presses the stage has (0: hidden).
// False when it would read a press that is not there (0x00761F42).
bool SewersUpdate(SewersScene& scene, const std::array<std::uintptr_t, 4>& stage, int players, int& gettingUp) {
    for (std::size_t i = 0; i < stage.size(); ++i) {
        if (scene.presses[i] == 0) scene.presses[i] = stage[i];
    }
    if (scene.introStep == 0) {
        scene.introStep = 1;
    } else if (scene.introStep == 1) {
        if (players == 2) scene.introStep = 2;
    } else if (scene.introStep == 2) {
        ++gettingUp;
        scene.introStep = 3;
    }
    if (scene.pressStep == 0) {  // it looks whether they are there, and goes on either way
        scene.pressStep = 1;
        return true;
    }
    for (const std::uintptr_t press : scene.presses) {
        if (press == 0) return false;
    }
    scene.pressStep = 2;
    return true;
}

// Ten seconds of an arena, the steps put back before each update when `fixed`: the update that crashes (from 0), or -1.
int SewersArena(SewersScene& scene, const std::array<std::uintptr_t, 4>& stage, int players, bool mercenaries, bool fixed, int& gettingUp) {
    gettingUp = 0;
    for (int update = 0; update < 600; ++update) {
        if (fixed) {
            const SewersSteps steps = SewersStepsFor(scene, mercenaries);
            scene.pressStep = steps.press;
            scene.introStep = steps.intro;
        }
        if (!SewersUpdate(scene, stage, players, gettingUp)) return update;
    }
    return -1;
}
}  // namespace

TEST_CASE("The Sewers without its presses does not crash as the arena starts (Discord 1582702395186614273, 1582721704793481246)",
          "[softlocks][sewers]") {
    using Presses = std::array<std::uintptr_t, 4>;
    const Presses hidden{}, there{0x1000, 0x2000, 0x3000, 0x4000}, three{0x1000, 0x2000, 0, 0x4000};
    int gettingUp = 0;
    SewersScene scene;
    CHECK(SewersArena(scene, hidden, 1, true, false, gettingUp) == 1);  // without the fix: the second update
    for (const Presses& stage : {hidden, three}) {
        for (const int players : {1, 2}) {
            scene = {};
            CHECK(SewersArena(scene, stage, players, true, true, gettingUp) == -1);
            CHECK(gettingUp == 0);
        }
    }
    // The presses built (the map editor can show them again): their count runs as the game's does.
    scene = {};
    CHECK(SewersArena(scene, there, 1, true, true, gettingUp) == -1);
    CHECK(scene.pressStep == 2);
    const SewersSteps built = SewersStepsFor(SewersScene{there, 3, kSewersIntroNone}, true);
    CHECK(built.press == 3);
    CHECK_FALSE(built.pressHeld);
    CHECK_FALSE(built.introSkipped);
}

TEST_CASE("The Sewers' way in is left out of a Mercenaries match, and stays the campaign's", "[softlocks][sewers]") {
    const std::array<std::uintptr_t, 4> there{0x1000, 0x2000, 0x3000, 0x4000};
    int gettingUp = 0;
    SewersScene scene;
    CHECK(SewersArena(scene, there, 2, false, true, gettingUp) == -1);
    CHECK(gettingUp == 1);  // the campaign's two players get up, once
    scene = {};
    CHECK(SewersArena(scene, there, 2, true, true, gettingUp) == -1);
    CHECK(gettingUp == 0);
    CHECK(scene.introStep == kSewersIntroNone);
}

namespace {
// s705's two collision meshes as the stage file has them (s705h_scr, s705h_eff; every object on when the stage loads): what
// of each press's cell is there, by part.
struct SewersCollision {
    std::array<std::array<bool, 16>, 2> on{};
    SewersCollision() {
        for (auto& mesh : on) mesh.fill(true);
    }
    void Switch(const StagePart& p, bool v) { on[p.mesh][p.part] = v; }
    // An invisible floor 1 m up (A), a wall across the front (B) or rubble (C) in that cell, for walking or for shots.
    bool CellBlocked(std::size_t press) const {
        for (const StagePart& p : kSewersPressParts[press]) {
            if (on[p.mesh][p.part]) return true;
        }
        return false;
    }
};

// What stage_fixes.cpp PressPartsOff does with the step's plan after each of the scene's updates when `fixed`, the game's
// switch as `stage`.
SewersPressPlan SewersPartsAfterUpdate(SewersPressFix& fix, const SewersScene& scene, SewersCollision& stage, bool fixed,
                                       bool newMatch = false, bool walkLoaded = true) {
    if (!fixed) return {};
    const SewersPressPlan plan = SewersPressStep(fix, 0x5000, scene, newMatch, [walkLoaded] { return walkLoaded; });
    for (std::size_t i = 0; i < plan.partsOff.size(); ++i) {
        if (!plan.partsOff[i]) continue;
        for (const StagePart& p : kSewersPressParts[i]) stage.Switch(p, false);
    }
    return plan;
}

// A press that is there switches its own as it stands (0x00B323A0): A on, B and C off; for shots A on, C off.
void PressLands(std::size_t press, SewersCollision& stage) {
    const auto& p = kSewersPressParts[press];
    stage.Switch(p[0], true);
    stage.Switch(p[1], false);
    stage.Switch(p[2], false);
    stage.Switch(p[3], true);
    stage.Switch(p[4], false);
}
}  // namespace

TEST_CASE("The Sewers' presses' parts are the game's table (0x00F57AF0)", "[softlocks][sewers]") {
    const re5::Signature* table = nullptr;
    for (const re5::Signature& sig : re5::kSignatures) {
        if (std::string(sig.name) == "s705_press_parts") table = &sig;
    }
    REQUIRE(table != nullptr);
    CHECK(table->va == re5::addr::kS705PressParts);
    std::vector<int> words;
    const std::string hex = table->bytes;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 3) {
        const int byte = std::stoi(hex.substr(i, 2), nullptr, 16);
        if (i / 3 % 4 == 0) words.push_back(byte);
        else CHECK(byte == 0);  // every one of them below 256
    }
    REQUIRE(words.size() == 20);
    for (std::size_t press = 0; press < 4; ++press) {
        for (std::size_t k = 0; k < 5; ++k) {
            const StagePart& p = kSewersPressParts[press][k];
            CHECK(p.mesh == (k < 3 ? 0 : 1));
            CHECK(p.part == words[press * 5 + k]);
        }
    }
    // Each part one press's, and none of them the scene's own (part 13 of the walls, the gate it shuts at 0x00761BBB).
    for (std::size_t a = 0; a < 20; ++a) {
        const StagePart& pa = kSewersPressParts[a / 5][a % 5];
        CHECK(pa.part >= 1);
        CHECK(pa.part <= 12);
        for (std::size_t b = a + 1; b < 20; ++b) CHECK_FALSE(pa == kSewersPressParts[b / 5][b % 5]);
    }
}

TEST_CASE("The Sewers' hidden presses leave no invisible floor or wall in their cells (Discord 1583166767172419714)",
          "[softlocks][sewers]") {
    using Presses = std::array<std::uintptr_t, 4>;
    const Presses hidden{}, there{0x1000, 0x2000, 0x3000, 0x4000}, three{0x1000, 0x2000, 0, 0x4000};
    int gettingUp = 0;
    // Without the fix: the map hides the presses, and all four cells keep their floor 1 m up and their wall.
    {
        SewersScene scene;
        SewersCollision stage;
        SewersPressFix fix;
        for (int update = 0; update < 60; ++update) {
            const SewersSteps steps = SewersStepsFor(scene, true);
            scene.pressStep = steps.press;
            scene.introStep = steps.intro;
            REQUIRE(SewersUpdate(scene, hidden, 1, gettingUp));
            SewersPartsAfterUpdate(fix, scene, stage, false);
        }
        for (std::size_t i = 0; i < 4; ++i) CHECK(stage.CellBlocked(i));
    }
    // With it: the first update opens every cell whose press is not there; one that is stands as the game switches it.
    for (const Presses& presses : {hidden, three, there}) {
        SewersScene scene;
        SewersCollision stage;
        SewersPressFix fix;
        for (std::size_t i = 0; i < 4; ++i) {
            if (presses[i] != 0) PressLands(i, stage);
        }
        for (int update = 0; update < 60; ++update) {
            const SewersSteps steps = SewersStepsFor(scene, true);
            scene.pressStep = steps.press;
            scene.introStep = steps.intro;
            REQUIRE(SewersUpdate(scene, presses, 1, gettingUp));
            SewersPartsAfterUpdate(fix, scene, stage, true);
            if (update == 0) {
                for (std::size_t i = 0; i < 4; ++i) CHECK(stage.CellBlocked(i) == (presses[i] != 0));
            }
        }
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& p = kSewersPressParts[i];
            if (presses[i] == 0) {
                CHECK_FALSE(stage.CellBlocked(i));
            } else {  // the press's own: standing, with no wall and no rubble
                CHECK(stage.on[p[0].mesh][p[0].part]);
                CHECK_FALSE(stage.on[p[1].mesh][p[1].part]);
                CHECK_FALSE(stage.on[p[2].mesh][p[2].part]);
            }
        }
        // The stage's other parts (13, the scene's gate) are not touched.
        CHECK(stage.on[0][13]);
        CHECK(stage.on[1][13]);
    }
}

TEST_CASE("The Sewers' hidden presses: parts each update, the line and the walk mesh once a match", "[softlocks][sewers]") {
    SewersPressFix fix;
    SewersScene three;
    three.presses = {0x1000, 0x2000, 0, 0x4000};
    auto countOf = [](const std::array<bool, 4>& a) {
        int n = 0;
        for (const bool b : a) n += b ? 1 : 0;
        return n;
    };
    int asked = 0;
    auto notLoaded = [&asked] {
        ++asked;
        return false;
    };
    // The walk mesh not loaded yet: the parts go off and the line is written, the cell waits.
    SewersPressPlan plan = SewersPressStep(fix, 0x5000, three, true, notLoaded);
    CHECK(plan.hidden == 1);
    CHECK(plan.partsOff[2]);
    CHECK(countOf(plan.partsOff) == 1);
    CHECK(plan.tell[2]);
    CHECK(countOf(plan.walk) == 0);
    CHECK(asked == 1);
    plan = SewersPressStep(fix, 0x5000, three, false, [] { return true; });
    CHECK(plan.partsOff[2]);  // each update
    CHECK_FALSE(plan.tell[2]);  // the line once
    CHECK(plan.walk[2]);
    CHECK(countOf(plan.walk) == 1);
    // Then never again this match, and the walk mesh is not even asked about.
    asked = 0;
    for (int update = 0; update < 100; ++update) {
        plan = SewersPressStep(fix, 0x5000, three, false, notLoaded);
        CHECK(plan.partsOff[2]);
        CHECK(countOf(plan.tell) == 0);
        CHECK(countOf(plan.walk) == 0);
    }
    CHECK(asked == 0);
    // The next match on the same scene (a match ended in between), or a new scene: all again.
    plan = SewersPressStep(fix, 0x5000, three, true, [] { return true; });
    CHECK(plan.tell[2]);
    CHECK(plan.walk[2]);
    plan = SewersPressStep(fix, 0x6000, three, false, [] { return true; });
    CHECK(plan.tell[2]);
    CHECK(plan.walk[2]);
    // All four there: nothing to do, nothing asked.
    SewersScene there;
    there.presses = {0x1000, 0x2000, 0x3000, 0x4000};
    asked = 0;
    plan = SewersPressStep(fix, 0x7000, there, true, notLoaded);
    CHECK(plan.hidden == 0);
    CHECK(countOf(plan.partsOff) + countOf(plan.tell) + countOf(plan.walk) == 0);
    CHECK(asked == 0);
}

TEST_CASE("The Sewers' empty cells' walk mesh: the press's top shut, the floor open where the report's enemies stood",
          "[softlocks][sewers]") {
    // The report's spawns and chest in the cells (adapter.log 16:23:53.332, 16:25:46.222, 16:26:30.220; 16:23:50.334), x and z.
    struct Point {
        float x, z;
        std::size_t press;
    };
    const Point inCells[] = {{1408, -2091, 0}, {-1102, 711, 2}, {1085, 1404, 3}, {1407.6f, -2091.2f, 0}};
    for (const Point& p : inCells) {
        const auto boxes = SewersEmptyCell(p.press);
        const WalkMeshBox& ground = boxes[1];
        CHECK(ground.open);
        CHECK(p.x > ground.x - ground.halfX);
        CHECK(p.x < ground.x + ground.halfX);
        CHECK(p.z > ground.z - ground.halfZ);
        CHECK(p.z < ground.z + ground.halfZ);
        for (std::size_t other = 0; other < 4; ++other) {  // and in no other press's cell
            if (other == p.press) continue;
            const WalkMeshBox& o = SewersEmptyCell(other)[1];
            CHECK((p.x < o.x - o.halfX || p.x > o.x + o.halfX || p.z < o.z - o.halfZ || p.z > o.z + o.halfZ));
        }
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const auto boxes = SewersEmptyCell(i);
        const WalkMeshBox &top = boxes[0], &ground = boxes[1];
        CHECK_FALSE(top.open);
        // As the press's own (0x00B32100, 0x00B32250): the top from 10 to 210 (its level at about 120), the floor -40 to 40.
        CHECK(top.y - top.halfY == 10.0f);
        CHECK(top.y + top.halfY == 210.0f);
        CHECK(ground.y - ground.halfY == -40.0f);
        CHECK(ground.y + ground.halfY == 40.0f);
        CHECK(top.x == ground.x);
        CHECK(top.z == ground.z);
        CHECK(top.halfX == 310.0f);
        CHECK(ground.halfX == 290.0f);
    }
}

TEST_CASE("Online, The Sewers' players stand on its floor: the start is looked at again as the fight begins (Discord 1584566990960464023)",
          "[softlocks][sewers][online]") {
    // maps.json lin_sewers: the start (the host's) and start2 (the guest's). The game's own spot as the area loads is about
    // the origin: within 10 m of both and on their level, so the look as the match started found nothing to do.
    const float start[3] = {222.9f, 0.0f, 105.9f}, start2[3] = {301.8f, 0.0f, 314.0f};
    const auto at = [](const float (&s)[3], float x, float y, float z) { return StandsAtStart(x - s[0], y - s[1], z - s[2], kStartTolerance); };
    CHECK(at(start, 0, 0, 0));
    CHECK(at(start2, 0, 0, 0));
    // Two seconds on they are under the level: every solo log's "arena start: player 12.0 m from the start (11.7 m below)",
    // the report's MOVE MEs, the host's "from 0 -1490 0" and the guest's "from 28 -1260 10". A second look moves them.
    CHECK_FALSE(at(start, 0, -1170, 0));
    CHECK_FALSE(at(start, 0, -1490, 0));
    CHECK_FALSE(at(start2, 28, -1260, 10));
    CHECK_FALSE(at(start, 222.9f, -41.0f, 105.9f));  // a step down is another level
    CHECK(at(start, 222.9f, -40.0f, 105.9f));
    CHECK_FALSE(at(start, 222.9f + 1001.0f, 0, 105.9f));  // another entrance of the area

    // The looks of the report's arena 3 on the host (adapter.log 14:29:49.558 match detected, 14:29:51.665 the continuation's
    // phase 0, 14:29:52.927 the fight's phase 1).
    OnlineStartChecks c;
    CHECK(OnlineStartCheckDue(c, 12, 2) == OnlineStartCheck::MatchStart);  // arena 2's won phase still shown
    OnlineStartCheckDone(c, OnlineStartCheck::MatchStart);                  // at the game's spot: nothing to do
    CHECK(OnlineStartCheckDue(c, 12, 2) == OnlineStartCheck::None);
    CHECK(OnlineStartCheckDue(c, 12, 0) == OnlineStartCheck::None);
    CHECK(OnlineStartCheckDue(c, 12, 1) == OnlineStartCheck::ArenaStart);  // the fight begins: under the level, moved
    CHECK(OnlineStartCheckDue(c, 12, 1) == OnlineStartCheck::ArenaStart);  // not placed yet: again on the next tick
    OnlineStartCheckDone(c, OnlineStartCheck::ArenaStart);
    for (const int phase : {1, 2, 3, 1}) CHECK(OnlineStartCheckDue(c, 12, phase) == OnlineStartCheck::None);  // once a match

    // The next match: a fight phase left over from the last arena is not its beginning.
    CHECK(OnlineStartCheckDue(c, 13, 1) == OnlineStartCheck::MatchStart);
    OnlineStartCheckDone(c, OnlineStartCheck::MatchStart);
    CHECK(OnlineStartCheckDue(c, 13, 1) == OnlineStartCheck::None);
    CHECK(OnlineStartCheckDue(c, 13, 0) == OnlineStartCheck::None);
    CHECK(OnlineStartCheckDue(c, 13, 1) == OnlineStartCheck::ArenaStart);

    // A player the game has not placed by the fight's start: the match's look first, then the fight's at once.
    CHECK(OnlineStartCheckDue(c, 14, 0) == OnlineStartCheck::MatchStart);
    CHECK(OnlineStartCheckDue(c, 14, 1) == OnlineStartCheck::MatchStart);
    OnlineStartCheckDone(c, OnlineStartCheck::MatchStart);
    CHECK(OnlineStartCheckDue(c, 14, 1) == OnlineStartCheck::ArenaStart);

    // Not a campaign area (the match's look never done): no look as the fight begins either.
    CHECK(OnlineStartCheckDue(c, 15, 0) == OnlineStartCheck::MatchStart);
    CHECK(OnlineStartCheckDue(c, 15, 1) == OnlineStartCheck::MatchStart);
}

TEST_CASE("The Hangar: a player falling from the world's origin is not moved as the match starts (Discord 1586829670693871717)",
          "[softlocks][start][hangar]") {
    // maps.json campaign_s506: the start. The user's 0.4.0c log, the arena that stayed black: 21:24:40.246 "the player is not
    // placed yet (0 0 0)", 21:24:40.698 "player 10.6 m from the start (6.5 m above); moved there (4 copies)": half a metre
    // under the origin.
    const float start[3] = {-137.7f, -700.0f, 821.5f};
    const float fallen[3] = {0.0f, -50.0f, 0.0f};
    const float dx = fallen[0] - start[0], dy = fallen[1] - start[1], dz = fallen[2] - start[2];
    CHECK(std::sqrt(dx * dx + dy * dy + dz * dz) == Catch::Approx(1056.6).margin(1.0));  // the log's 10.6 m, 6.5 m above
    CHECK(LookAtStart(fallen, start, kStartTolerance, true) == StartLook::LeftToArena);
    CHECK(LookAtStart(fallen, start, kEditedStartTolerance, true) == StartLook::LeftToArena);  // a start from the map editor
    // Drifted a little as it fell (the November test's "not placed yet (0 0 27)"), or further down.
    CHECK(LookAtStart({0.0f, -60.0f, 27.0f}, start, kStartTolerance, true) == StartLook::LeftToArena);
    CHECK(LookAtStart({-49.0f, -650.0f, 49.0f}, start, kStartTolerance, true) == StartLook::LeftToArena);
    // Left once, it stays left for the look as the match starts (split screen repeats that look while player 2 is not placed),
    // even drifted out of the origin's column; the look as the arena begins still decides.
    CHECK(LookAtStart({60.0f, -300.0f, 0.0f}, start, kStartTolerance, true) == StartLook::Move);
    CHECK(LookAtStart({60.0f, -300.0f, 0.0f}, start, kStartTolerance, true, true) == StartLook::LeftToArena);
    CHECK(LookAtStart({60.0f, -300.0f, 0.0f}, start, kStartTolerance, false, true) == StartLook::Move);
    CHECK(LookAtStart(start, start, kStartTolerance, true, true) == StartLook::AtStart);
    // Still inside engine.cpp's "not placed" box: a move as before (the warp refuses it, the look comes again next tick).
    CHECK(LookAtStart({0.0f, 0.0f, 0.0f}, start, kStartTolerance, true) == StartLook::Move);
    CHECK(LookAtStart({0.0f, -49.0f, 0.0f}, start, kStartTolerance, true) == StartLook::Move);
    // Two seconds on, the look as the arena begins: landed on the hangar's floor, 8.4 m from the start on its level: left
    // there; still falling, or under the floor: moved.
    CHECK(LookAtStart({0.0f, -700.0f, 0.0f}, start, kStartTolerance, false) == StartLook::AtStart);
    CHECK(LookAtStart(fallen, start, kStartTolerance, false) == StartLook::Move);
    CHECK(LookAtStart({0.0f, -1500.0f, 0.0f}, start, kStartTolerance, false) == StartLook::Move);
    // The game's own spot (the reload that played, and 31 of the 51 logged starts): nothing to do.
    CHECK(LookAtStart(start, start, kStartTolerance, true) == StartLook::AtStart);

    // The Sewers (lin_sewers): its players stand at the origin within 10 m of its start, so the look as the match starts finds
    // nothing to do; fallen under the level by the arena's look, they are moved, the origin no reason to wait then.
    const float sewers[3] = {222.9f, 0.0f, 105.9f};
    CHECK(LookAtStart({0.0f, 0.0f, 0.0f}, sewers, kStartTolerance, true) == StartLook::AtStart);
    CHECK(LookAtStart({0.0f, -1170.0f, 0.0f}, sewers, kStartTolerance, false) == StartLook::Move);
    CHECK(LookAtStart({0.0f, -1490.0f, 0.0f}, sewers, kStartTolerance, false) == StartLook::Move);
    // Last Platform (campaign_s704): its players slide off the origin onto a floor 25.8 m under its start: moved as the match
    // starts, as before (every log's "25.9 m from the start (25.8 m below)").
    const float platform[3] = {-4.8f, 2580.0f, -184.6f};
    CHECK(LookAtStart({0.0f, 0.0f, 55.0f}, platform, kStartTolerance, true) == StartLook::Move);
    // Another of an area's entrances (s304's upper level, 110 m over the dome floor; 702's 198 m away): moved as the match
    // starts, as before.
    const float dome[3] = {470.0f, -10900.0f, 524.0f};
    CHECK(LookAtStart({336.9f, 0.0f, 5018.4f}, dome, kStartTolerance, true) == StartLook::Move);
    CHECK(LookAtStart({336.9f, -50.0f, 5018.4f}, dome, kStartTolerance, true) == StartLook::Move);
}
