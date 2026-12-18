// Nightmare Jill's two Jills as a team (adapters/re5/src/jill_pair.h; the Nightmare Jill workshop, 2026-12-18).
#include <catch_amalgamated.hpp>

#include <cmath>

#include "../adapters/re5/src/jill_pair.h"

using namespace rmre5::jillpair;

TEST_CASE("Jill's clone: her reels, attacks and free moments by name", "[nightmare][jill]") {
    for (const char* reel : {"cEm83ActDmgNormalU", "cEm83ActDmgNormalM", "cEm83ActDmgBlowL", "cEm83ActDmgKnockDown", "cEm83ActDmgGuard"}) {
        INFO(reel);
        CHECK(HurtReaction(reel));
        CHECK_FALSE(Free(reel));
    }
    CHECK_FALSE(HurtReaction("cEm83ActDieNormal"));
    CHECK_FALSE(HurtReaction("cEm84ActDmgNormalU"));  // the boss Jill's: hers, not the clone's
    CHECK(Attack("cEm83ActAtckKick"));
    CHECK(Attack("cEm83ActFire"));
    CHECK_FALSE(Attack("cEm83ActReady"));
    for (const char* free : {"cEm83ActWait", "cEm83ActWalk", "cEm83ActRun", "cEm83ActTurn", "cEm83ActBack", "cEm83ActReady"}) {
        INFO(free);
        CHECK(Free(free));
    }
    for (const char* busy : {"cEm83ActFire", "cEm83ActAtckKick", "cEm83ActAvoid", "cEm83ActReload", "cEm83ActAppear", "cEm83ActJumpDown",
                             "cEm83ActReadyBgn", "cEm83ActCaught", ""}) {
        INFO(busy);
        CHECK_FALSE(Free(busy));
    }
    // Refused reels: any from her own moves; never her getting up, nor a blow's knock-down while a reel let through plays.
    CHECK(Refused("cEm83ActReady", "cEm83ActDmgNormalU"));
    CHECK(Refused("cEm83ActFire", "cEm83ActDmgBlowL"));
    CHECK(Refused("cEm83ActWait", "cEm83ActDmgKnockDown"));
    CHECK_FALSE(Refused("cEm83ActDmgBlowL", "cEm83ActDmgKnockDown"));
    CHECK_FALSE(Refused("cEm83ActDmgKnockDown", "cEm83ActDmgGetup"));
    CHECK_FALSE(Refused("cEm83ActWait", "cEm83ActDmgGetup"));
    CHECK(Refused("cEm83ActDmgBlowS", "cEm83ActDmgNormalU"));  // bullets during a let-through reel: no new reel
    CHECK_FALSE(Refused("cEm83ActReady", "cEm83ActAvoid"));
    CHECK(GrabStep("cEm83ActCaught"));
    CHECK(GrabStep("cEm83ActPinionedAtk"));
    CHECK(GrabStep("cEm83ActPlEvent_Catch"));
    CHECK_FALSE(GrabStep("cEm83ActFire"));
}

TEST_CASE("Jill's clone: the boss Jill's close moves, reels and free moments", "[nightmare][jill]") {
    CHECK(JillCloseMove("cEm84ActAtckHiKick"));
    CHECK(JillCloseMove("cEm84ActAtckAshibarai"));
    CHECK(JillCloseMove("cEm84ActAtckSliding"));
    CHECK_FALSE(JillCloseMove("cEm84ActWideFire"));
    CHECK(JillReel("cEm84ActDmgNormalU"));
    CHECK_FALSE(JillReel("cEm84ActDmgCore"));  // the rescue's stagger, refused anyway
    CHECK_FALSE(JillReel("cEm84ActRoll"));
    CHECK(JillFree("cEm84ActWait"));
    CHECK(JillFree("cEm84ActRun"));
    CHECK(JillFree("cEm84ActReady"));
    for (const char* busy : {"cEm84ActAtckHiKick", "cEm84ActFire", "cEm84ActRollFire", "cEm84ActClimbPiller_ReadyBgn", "cEm84ActDmgNormalU",
                             "cEm84ActDashBgn", ""}) {
        INFO(busy);
        CHECK_FALSE(JillFree(busy));
    }
    CHECK(PlayerHurt("cPlAction_pl_act_damage_knock_down"));
    CHECK(PlayerHurt("cPlAction_pl_act_damage_get_up_back"));
    CHECK_FALSE(PlayerHurt("cPlAction_pl_act_walk"));
}

TEST_CASE("Jill's clone: the pincer's point is behind or beside the player, away from Jill, the clone's side", "[nightmare][jill]") {
    const Flat player{0, 0}, jill{0, -500};  // Jill 5 m in front (south) of the player
    const double turn = 0.6;
    const Flat east = FlankPoint(player, jill, Flat{800, 0}, 700, turn);
    const Flat west = FlankPoint(player, jill, Flat{-800, 0}, 700, turn);
    CHECK(Distance(east, player) == Catch::Approx(700).margin(0.5));
    CHECK(Distance(west, player) == Catch::Approx(700).margin(0.5));
    CHECK(east.z > 0.0);  // past the player, away from Jill
    CHECK(west.z > 0.0);
    CHECK(east.x > 0.0);  // on the side the clone is
    CHECK(west.x < 0.0);
    // The angle between Jill's line and the point: the turn.
    CHECK(std::fabs(std::atan2(east.x, east.z)) == Catch::Approx(turn).margin(1e-6));
    // Jill on the player: on the clone's side of the player.
    const Flat onTop = FlankPoint(player, player, Flat{0, 900}, 700, 0.0);
    CHECK(onTop.z == Catch::Approx(700));
    CHECK(YawToward(Flat{0, 0}, Flat{0, 100}) == Catch::Approx(0.0));
    CHECK(YawToward(Flat{0, 0}, Flat{100, 0}) == Catch::Approx(1.5707963).epsilon(1e-6));
}

TEST_CASE("Jill's clone, the gunner: kicks up close and rolls away, fires from range, never idle", "[nightmare][jill]") {
    const Gunner t;
    GunnerState s;
    // Busy or no one to fight: nothing.
    CHECK(PickGunner(t, s, 0.0, false, true, true, 800) == Move::None);
    CHECK(PickGunner(t, s, 0.0, true, false, true, 800) == Move::None);
    // In range, first sight: a burst at once (none before).
    CHECK(PickGunner(t, s, 1.0, true, true, true, 800) == Move::Fire);
    // Right after: nothing yet, then the burst again past the pause.
    CHECK(PickGunner(t, s, 1.2, true, true, true, 800) == Move::None);
    CHECK(PickGunner(t, s, 1.0 + t.fire_every + 0.01, true, true, true, 800) == Move::Fire);
    // Up close: the kick, and once it is done the roll away; no second kick inside kick_every.
    double now = 10.0;
    CHECK(PickGunner(t, s, now, true, true, true, 150) == Move::Kick);
    CHECK(PickGunner(t, s, now + 1.0, false, true, true, 150) == Move::None);  // kicking
    CHECK(PickGunner(t, s, now + 1.5, true, true, true, 150) == Move::RollBack);
    CHECK(PickGunner(t, s, now + 2.0, true, true, true, 150) == Move::Fire);  // still close, no kick yet: a burst
    CHECK(PickGunner(t, s, now + 3.1, true, true, true, 150) == Move::Kick);
    // No kick on another floor.
    GunnerState up;
    up.lastFire = 100.0;
    CHECK(PickGunner(t, up, 100.5, true, true, false, 150) != Move::Kick);
    // Far: she runs closer, and fires less often.
    GunnerState distant;
    distant.lastFire = 50.0;
    CHECK(PickGunner(t, distant, 50.0 + t.fire_every + 0.1, true, true, true, 2000) == Move::Run);
    CHECK(PickGunner(t, distant, 50.0 + 1.5 * t.fire_every + 0.1, true, true, true, 2000) == Move::Fire);
    // Near (inside range_near, outside the kick): a roll back now and then to keep her range.
    GunnerState nearby;
    nearby.lastFire = 200.0;
    CHECK(PickGunner(t, nearby, 200.2, true, true, true, 400) == Move::RollBack);
    CHECK(PickGunner(t, nearby, 200.4, true, true, true, 400) == Move::None);
    // Never idle: free past idle_max with nothing due is a burst.
    GunnerState idle;
    idle.lastFire = 300.0;
    Gunner slow = t;
    slow.fire_every = 10.0;
    CHECK(PickGunner(slow, idle, 300.1, true, true, true, 800) == Move::None);
    CHECK(PickGunner(slow, idle, 300.1 + slow.idle_max + 0.01, true, true, true, 800) == Move::Fire);
    // A roll instead of a reel: a burst after it.
    GunnerState rolled;
    rolled.lastFire = 400.0;
    rolled.fireAfterRoll = true;
    CHECK(PickGunner(t, rolled, 400.2, true, true, true, 800) == Move::Fire);
    CHECK_FALSE(rolled.fireAfterRoll);
}

TEST_CASE("Jill's clone: crossfire every so often, a beat between raising and firing, later when one is busy", "[nightmare][jill]") {
    Crossfire c;
    CHECK(StepCrossfire(c, 0.0, 0.0, 1.0, true) == CrossStep::None);  // off
    CHECK(StepCrossfire(c, 0.0, 20.0, 1.0, true) == CrossStep::None);  // the first in 20 s
    CHECK(StepCrossfire(c, 19.9, 20.0, 1.0, true) == CrossStep::None);
    CHECK(StepCrossfire(c, 20.0, 20.0, 1.0, false) == CrossStep::None);  // one of them busy: soon
    CHECK(StepCrossfire(c, 20.5, 20.0, 1.0, true) == CrossStep::None);
    CHECK(StepCrossfire(c, 21.0, 20.0, 1.0, true) == CrossStep::Raise);
    CHECK(StepCrossfire(c, 21.5, 20.0, 1.0, false) == CrossStep::None);  // the beat
    CHECK(StepCrossfire(c, 22.0, 20.0, 1.0, false) == CrossStep::Shoot);
    CHECK(StepCrossfire(c, 30.0, 20.0, 1.0, true) == CrossStep::None);
    CHECK(StepCrossfire(c, 42.0, 20.0, 1.0, true) == CrossStep::Raise);
}

TEST_CASE("Jill's clone: Jill's finisher comes as the kicked player is up again", "[nightmare][jill]") {
    Finisher f;
    CHECK(StepFinisher(f, 0.0, false) == FinisherStep::None);  // no kick landed
    f.seat = 0;
    f.hitAt = 10.0;
    CHECK(StepFinisher(f, 10.1, true) == FinisherStep::None);   // reeling
    CHECK(StepFinisher(f, 11.5, true) == FinisherStep::None);   // getting up
    CHECK(StepFinisher(f, 12.0, false) == FinisherStep::Due);   // up: Jill comes in
    CHECK(f.seat == -1);
    // A kick that put them in no reaction: dropped.
    f.seat = 1;
    f.hitAt = 20.0;
    CHECK(StepFinisher(f, 20.5, false) == FinisherStep::None);
    CHECK(StepFinisher(f, 20.9, false) == FinisherStep::Dropped);
    // Down too long (held, dying): dropped.
    f.seat = 0;
    f.hitAt = 30.0;
    CHECK(StepFinisher(f, 31.0, true) == FinisherStep::None);
    CHECK(StepFinisher(f, 36.1, true) == FinisherStep::Dropped);
}

TEST_CASE("Jill's clone: one Jill each in split screen, both on the one left standing", "[nightmare][jill]") {
    Split s;
    AssignSplit(s, true, true, 900, 300);  // player 2 nearer Jill
    CHECK(s.jill == 1);
    CHECK(s.clone == 0);
    AssignSplit(s, true, true, 100, 900);  // kept while both stand
    CHECK(s.jill == 1);
    AssignSplit(s, true, false, 100, 900);  // player 2 down: both on player 1
    CHECK(s.jill == 0);
    CHECK(s.clone == 0);
    AssignSplit(s, true, true, 100, 900);  // up again: assigned anew
    CHECK(s.jill == 0);
    CHECK(s.clone == 1);
    AssignSplit(s, false, false, 0, 0);
    CHECK(s.jill == -1);
    CHECK(s.clone == -1);
    // Solo: both on the one player.
    Split solo;
    AssignSplit(solo, true, false, 500, 0);
    CHECK(solo.jill == 0);
    CHECK(solo.clone == 0);
}

TEST_CASE("Jill's clone: Due runs a clock, 0 is off", "[nightmare][jill]") {
    double next = 0.0;
    CHECK_FALSE(Due(next, 5.0, 0.0));
    CHECK(Due(next, 5.0, 3.0));
    CHECK(next == 8.0);
    CHECK_FALSE(Due(next, 7.9, 3.0));
    CHECK(Due(next, 8.0, 3.0));
    CHECK(Aside(0) == RollWay::SideA);
    CHECK(Aside(1) == RollWay::SideB);
}
