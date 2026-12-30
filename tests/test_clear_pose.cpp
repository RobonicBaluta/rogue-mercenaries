#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/clear_pose.h"

using namespace rmre5;
using clearpose::End;
using clearpose::Stage;

namespace {
constexpr const char* kWait = "cPlAction_pl_act_wait";
constexpr const char* kAim = "cPlAction_pl_act_weapon_ready_loop";
constexpr const char* kLower = "cPlAction_pl_act_weapon_ready_end";
constexpr const char* kHurt = "cPlAction_pl_act_damage_common";
}  // namespace

TEST_CASE("the pose at the stage clear: the actions a player taunts from", "[clear_pose]") {
    CHECK(clearpose::Calm("cPlAction_pl_act_wait"));
    CHECK(clearpose::Calm("cPlAction_pl_act_relax"));
    CHECK_FALSE(clearpose::Calm("cPlAction_pl_act_run"));  // the moves are held: a running player stops into wait first
    CHECK_FALSE(clearpose::Calm("cPlAction_pl_act_walk"));
    CHECK_FALSE(clearpose::Calm("cPlAction_pl_act_turn_180"));
    CHECK_FALSE(clearpose::Calm(clearpose::kTauntClass));  // never asked for again while it plays
    CHECK_FALSE(clearpose::Calm(kAim));
    CHECK_FALSE(clearpose::Calm("cPlAction_pl_act_weapon_fire"));
    CHECK_FALSE(clearpose::Calm("cPlAction_pl_act_test"));  // a move of the mod's (the hold)
    CHECK_FALSE(clearpose::Calm("cPlAction_pl_act_die_common"));
    CHECK_FALSE(clearpose::Calm(""));
}

TEST_CASE("the pose at the stage clear: one player's taunt, then the panel", "[clear_pose]") {
    clearpose::Beat beat;
    beat.Begin(100.0, 1);
    clearpose::Player& p = beat.players[0];
    REQUIRE(beat.Holds(100.0));

    SECTION("standing: the taunt starts at once and the panel waits for its end") {
        REQUIRE(clearpose::Step(p, 0.0, kWait, true));
        clearpose::Started(p, true, 0.0);
        CHECK(p.stage == Stage::Posing);
        CHECK_FALSE(clearpose::Step(p, 0.1, kWait, true));  // the request not taken yet: still waits
        CHECK(beat.Holds(100.1));
        CHECK_FALSE(clearpose::Step(p, 0.2, clearpose::kTauntClass, true));
        CHECK_FALSE(clearpose::Step(p, 2.3, clearpose::kTauntClass, true));  // the whole taunt, past kTakeSeconds
        CHECK(beat.Holds(102.3));
        CHECK_FALSE(clearpose::Step(p, 2.4, kWait, true));  // over: back to wait
        CHECK(p.stage == Stage::Done);
        CHECK(p.end == End::Posed);
        CHECK_FALSE(beat.Holds(102.4));
    }
    SECTION("aiming: waits for the gun to come down, then taunts") {
        CHECK_FALSE(clearpose::Step(p, 0.0, kAim, true));
        CHECK_FALSE(clearpose::Step(p, 0.4, kLower, true));
        CHECK(beat.Holds(100.4));
        REQUIRE(clearpose::Step(p, 0.7, kWait, true));
        clearpose::Started(p, true, 0.7);
        CHECK_FALSE(clearpose::Step(p, 0.8, clearpose::kTauntClass, true));
        CHECK(p.seen);
    }
    SECTION("never standing in time (hurt, grabbed): no taunt, the panel opens") {
        CHECK_FALSE(clearpose::Step(p, 0.0, kHurt, true));
        CHECK_FALSE(clearpose::Step(p, 1.9, kHurt, true));
        CHECK(beat.Holds(101.9));
        CHECK_FALSE(clearpose::Step(p, clearpose::kSettleSeconds, kHurt, true));
        CHECK(p.end == End::NotCalm);
        CHECK_FALSE(beat.Holds(102.0));
    }
    SECTION("running when the arena ends: the taunt waits for the stop") {
        CHECK_FALSE(clearpose::Step(p, 0.0, "cPlAction_pl_act_run", true));
        CHECK(p.stage == Stage::Settling);
        REQUIRE(clearpose::Step(p, 0.3, kWait, true));
    }
    SECTION("an enemy comes near: the beat ends at once, a taunt already shown still counts") {
        REQUIRE(clearpose::Step(p, 0.0, kWait, true));
        clearpose::Started(p, true, 0.0);
        CHECK_FALSE(clearpose::Step(p, 0.2, clearpose::kTauntClass, true));
        beat.Finish(End::EnemyNear);
        CHECK_FALSE(beat.on);
        CHECK_FALSE(beat.Holds(100.3));
        CHECK(p.end == End::Posed);
    }
    SECTION("an enemy near before the taunt: no taunt") {
        CHECK_FALSE(clearpose::Step(p, 0.0, kAim, true));
        beat.Finish(End::EnemyNear);
        CHECK(p.end == End::EnemyNear);
    }
    SECTION("down, or in a form of the mod's: skipped at once") {
        CHECK_FALSE(clearpose::Step(p, 0.0, kWait, false));
        CHECK(p.end == End::Skipped);
        CHECK_FALSE(beat.Holds(100.0));
    }
    SECTION("the start refused (no taunt among its actions): the panel opens") {
        REQUIRE(clearpose::Step(p, 0.0, kWait, true));
        clearpose::Started(p, false, 0.0);
        CHECK(p.end == End::Refused);
        CHECK_FALSE(beat.Holds(100.0));
    }
    SECTION("asked for, but never shown: given up after kTakeSeconds") {
        REQUIRE(clearpose::Step(p, 0.0, kWait, true));
        clearpose::Started(p, true, 0.0);
        CHECK_FALSE(clearpose::Step(p, 0.4, kWait, true));
        CHECK(p.stage == Stage::Posing);
        CHECK_FALSE(clearpose::Step(p, clearpose::kTakeSeconds, kWait, true));
        CHECK(p.end == End::NotTaken);
    }
    SECTION("a taunt that goes on: the panel opens at kMaxSeconds") {
        REQUIRE(clearpose::Step(p, 0.0, kWait, true));
        clearpose::Started(p, true, 0.0);
        CHECK_FALSE(clearpose::Step(p, 4.9, clearpose::kTauntClass, true));
        CHECK(beat.Holds(104.9));
        CHECK_FALSE(beat.Holds(100.0 + clearpose::kMaxSeconds));
        beat.Finish();
        CHECK_FALSE(beat.on);
        CHECK(p.end == End::Posed);  // seen: it did taunt
    }
    SECTION("the time runs out before the taunt shows") {
        CHECK_FALSE(clearpose::Step(p, 0.0, kAim, true));
        beat.Finish();
        CHECK(p.end == End::TimedOut);
    }
}

TEST_CASE("the tally catches the gesture on the playing motion, including a cut and a later split seat", "[clear_pose]") {
    clearpose::Beat beat;
    beat.Begin(0.0, 2);
    auto& p = beat.players[0];
    auto& second = beat.players[1];
    REQUIRE(beat.WaitForFeet(1.0));
    CHECK_FALSE(beat.WaitForFeet(clearpose::kSettleSeconds));
    REQUIRE(clearpose::Step(p, 0.1, kWait, true));
    p.as = "cPlAction_pl_act_test";
    clearpose::Started(p, true, 0.1);
    CHECK_FALSE(clearpose::Highlight(p, "pose-point", 95, 210));  // request still pending
    clearpose::Step(p, 0.2, p.as, true);
    CHECK_FALSE(clearpose::Highlight(p, "pose-point", 0, 0));
    CHECK_FALSE(clearpose::Highlight(p, "pose-point", 83, 210));
    REQUIRE(clearpose::Highlight(p, "pose-point", 84, 210));
    CHECK_FALSE(clearpose::Highlight(p, "pose-point", 85, 210));
    CHECK(p.end == End::Highlight);
    CHECK_FALSE(beat.Holds(1.6));  // a late seat cannot make player one relax before the tally
    beat.Begin(0.0, 2);
    clearpose::Gone(p);
    REQUIRE(clearpose::Step(second, 1.6, kWait, true));
    clearpose::Started(second, true, 1.6);
    clearpose::Step(second, 1.7, clearpose::kTauntClass, true);
    CHECK_FALSE(clearpose::Highlight(second, "", 70, 140));
    CHECK(clearpose::Highlight(second, "", 76, 140));
    CHECK_FALSE(beat.Holds(3.0));
    CHECK(clearpose::HighlightFrame("pose-turnback", 568) == 108);
    CHECK(clearpose::HighlightFrame("pose-glasses", 240) == 108);
}

TEST_CASE("the pose at the stage clear: split screen's two players", "[clear_pose]") {
    clearpose::Beat beat;
    beat.Begin(0.0, 2);
    clearpose::Player& one = beat.players[0];
    clearpose::Player& two = beat.players[1];
    REQUIRE(clearpose::Step(one, 0.0, kWait, true));
    clearpose::Started(one, true, 0.0);
    CHECK_FALSE(clearpose::Step(two, 0.0, kAim, true));
    CHECK_FALSE(clearpose::Step(one, 0.2, clearpose::kTauntClass, true));
    CHECK_FALSE(clearpose::Step(two, 0.6, kLower, true));
    REQUIRE(clearpose::Step(two, 1.0, kWait, true));  // player 2's gun down: their taunt starts later than player 1's
    clearpose::Started(two, true, 1.0);
    CHECK_FALSE(clearpose::Step(two, 1.2, clearpose::kTauntClass, true));
    CHECK_FALSE(clearpose::Step(one, 2.0, kWait, true));
    CHECK(one.end == End::Posed);
    CHECK(beat.Holds(2.0));  // player 2 still taunting
    clearpose::Gone(two);  // the match left
    CHECK(two.end == End::Gone);
    CHECK_FALSE(beat.Holds(2.3));
    beat.Finish();
    CHECK(one.end == End::Posed);
    CHECK(two.end == End::Gone);
}

TEST_CASE("the pose at the stage clear: the beat's players", "[clear_pose]") {
    clearpose::Beat beat;
    CHECK_FALSE(beat.Holds(0.0));  // none begun
    beat.Begin(0.0, 9);
    CHECK(beat.count == clearpose::kMaxPlayers);
    beat.Begin(0.0, 0);
    CHECK_FALSE(beat.Holds(0.0));  // nobody to pose: nothing waits
    CHECK(std::string(clearpose::EndName(End::NotCalm)).find("standing") != std::string::npos);
}

TEST_CASE("the pose at the stage clear: a pose bought for Credits shows as the hold its motion plays in", "[clear_pose][crates]") {
    clearpose::Beat beat;
    beat.Begin(100.0, 1);
    clearpose::Player& p = beat.players[0];
    constexpr const char* kHold = "cPlAction_pl_act_test";
    REQUIRE(clearpose::Step(p, 0.0, kWait, true));
    p.as = kHold;  // the caller started the hold (rm/crates.h Pose, clear_pose_borrowed.inc)
    clearpose::Started(p, true, 0.0);
    CHECK_FALSE(clearpose::Step(p, 0.1, kWait, true));
    CHECK_FALSE(clearpose::Step(p, 0.2, clearpose::kTauntClass, true));  // a taunt is not this pose
    CHECK_FALSE(p.seen);
    CHECK_FALSE(clearpose::Step(p, 0.3, kHold, true));
    CHECK(p.seen);
    CHECK_FALSE(clearpose::Step(p, 3.0, kHold, true));  // its motion plays on: the panel waits
    CHECK(beat.Holds(103.0));
    CHECK_FALSE(clearpose::Step(p, 3.1, "cPlAction_pl_act_relax", true));  // the caller ended the hold: posed
    CHECK(p.end == End::Posed);
    CHECK_FALSE(beat.Holds(103.1));
    // A new beat: the taunt again.
    beat.Begin(200.0, 1);
    CHECK(beat.players[0].as == clearpose::kTauntClass);
}
