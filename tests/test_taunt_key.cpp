#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/taunt_key.h"
#include "rm/missions.h"

using namespace rmre5;

namespace {
constexpr const char* kWait = "cPlAction_pl_act_wait";
constexpr const char* kRun = "cPlAction_pl_act_run";
constexpr const char* kAim = "cPlAction_pl_act_weapon_ready_loop";
}  // namespace

// Discord "Taunt botton not present for a timer" (2026-12-18): the keyboard has no taunt in RE5, so the cards that ask one
// could not be done there.
TEST_CASE("the taunt key: the actions it taunts from", "[taunt_key]") {
    CHECK(tauntkey::From(kWait));
    CHECK(tauntkey::From("cPlAction_pl_act_relax"));
    // Walking or running, a keyboard player still holds W: the stick would cut the taunt on its first step.
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_walk"));
    CHECK_FALSE(tauntkey::From(kRun));
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_back"));
    CHECK_FALSE(tauntkey::From(tauntkey::kTauntClass));  // not again while it plays
    CHECK_FALSE(tauntkey::From(kAim));
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_weapon_fire"));
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_knife_ready"));
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_damage_common"));
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_test"));  // a move of the mod's (its hold)
    CHECK_FALSE(tauntkey::From("cPlAction_pl_act_die_common"));
    CHECK_FALSE(tauntkey::From(""));
}

TEST_CASE("the taunt key: a press taunts once, at once when standing", "[taunt_key]") {
    tauntkey::Seat s;
    CHECK_FALSE(tauntkey::Step(s, false, kWait, true, 10.0));
    CHECK(tauntkey::Step(s, true, kWait, true, 10.1));          // pressed: the taunt now
    CHECK_FALSE(tauntkey::Step(s, true, kWait, true, 10.2));    // held: no second one
    CHECK_FALSE(tauntkey::Step(s, true, kWait, true, 12.0));
    CHECK_FALSE(tauntkey::Step(s, false, kWait, true, 12.1));
    CHECK(tauntkey::Step(s, true, "cPlAction_pl_act_relax", true, 12.2));  // pressed again: another
}

TEST_CASE("the taunt key: a press while running taunts once the player stands", "[taunt_key]") {
    tauntkey::Seat s;
    CHECK_FALSE(tauntkey::Step(s, true, kRun, true, 3.0));
    CHECK_FALSE(tauntkey::Step(s, false, kRun, true, 3.3));
    CHECK(tauntkey::Step(s, false, kWait, true, 3.8));  // W let go: standing within kKeepSeconds
    CHECK_FALSE(tauntkey::Step(s, false, kWait, true, 3.9));
}

TEST_CASE("the taunt key: T held as the arena starts is no press", "[taunt_key]") {
    tauntkey::Seat s;
    tauntkey::Idle(s, true);  // no arena yet, T down
    CHECK_FALSE(tauntkey::Step(s, true, kWait, true, 1.0));
    CHECK_FALSE(tauntkey::Step(s, false, kWait, true, 1.1));
    CHECK(tauntkey::Step(s, true, kWait, true, 1.2));  // let go and pressed: a taunt

    tauntkey::Seat kept;
    CHECK_FALSE(tauntkey::Step(kept, true, kAim, true, 2.0));  // a press waiting ...
    tauntkey::Idle(kept, false);                                // ... the arena over: forgotten
    CHECK_FALSE(tauntkey::Step(kept, false, kWait, true, 2.1));
}

TEST_CASE("the taunt key: a press while aiming waits a moment for the gun to come down", "[taunt_key]") {
    tauntkey::Seat s;
    CHECK_FALSE(tauntkey::Step(s, true, kAim, true, 5.0));
    CHECK_FALSE(tauntkey::Step(s, false, kAim, true, 5.2));
    CHECK(tauntkey::Step(s, false, kWait, true, 5.9));  // let go, the gun down within kKeepSeconds: it taunts
    CHECK_FALSE(tauntkey::Step(s, false, kWait, true, 6.0));

    tauntkey::Seat late;
    CHECK_FALSE(tauntkey::Step(late, true, kAim, true, 5.0));
    CHECK_FALSE(tauntkey::Step(late, false, kWait, true, 5.0 + tauntkey::kKeepSeconds + 0.1));  // too late: forgotten
}

TEST_CASE("the taunt key: never while the player may not (a screen, a move of the mod's, a form)", "[taunt_key]") {
    tauntkey::Seat s;
    CHECK_FALSE(tauntkey::Step(s, true, kWait, false, 1.0));
    CHECK_FALSE(tauntkey::Step(s, true, kWait, false, 1.2));
    CHECK(tauntkey::Step(s, true, kWait, true, 1.3));  // still within the press's moment once it may
}

TEST_CASE("the taunt key: the taunt it started shows, or the log says it never did", "[taunt_key]") {
    tauntkey::Seat s;
    CHECK(tauntkey::Seen(s, kWait, 0.0) == tauntkey::Shown::Waiting);  // nothing started
    tauntkey::Started(s, 1.0);
    CHECK(tauntkey::Seen(s, kWait, 1.1) == tauntkey::Shown::Waiting);  // the next action step takes it
    CHECK(tauntkey::Seen(s, tauntkey::kTauntClass, 1.2) == tauntkey::Shown::Yes);
    CHECK(tauntkey::Seen(s, tauntkey::kTauntClass, 1.3) == tauntkey::Shown::Waiting);  // told once

    tauntkey::Started(s, 2.0);
    CHECK(tauntkey::Seen(s, kWait, 2.0 + tauntkey::kTakeSeconds) == tauntkey::Shown::No);
    CHECK(tauntkey::Seen(s, kWait, 3.0) == tauntkey::Shown::Waiting);
}

TEST_CASE("the taunt key: the key from adapter.json, and the card's hint", "[taunt_key]") {
    CHECK(tauntkey::KeyOn(tauntkey::kDefaultKey));
    CHECK_FALSE(tauntkey::KeyOn(0));  // "taunt_key_scancode": 0 turns it off
    CHECK_FALSE(tauntkey::KeyOn(-1));
    CHECK_FALSE(tauntkey::KeyOn(256));
    CHECK(tauntkey::Hint("T") == "TAUNT  T / L3+R3");
    CHECK(tauntkey::Hint("") == "TAUNT  L3+R3");  // the key off: the pad's alone
}

TEST_CASE("the cards a taunt finishes name the taunt's buttons", "[taunt_key]") {
    CHECK(rm::AsksTaunt(rm::MissionKind::Showboat));
    CHECK(rm::AsksTaunt(rm::MissionKind::Combo));
    CHECK(rm::AsksTaunt(rm::MissionKind::BossTaunt));
    CHECK(rm::AsksTaunt(rm::MissionKind::PairTaunt));
    CHECK_FALSE(rm::AsksTaunt(rm::MissionKind::Headshots));
    CHECK_FALSE(rm::AsksTaunt(rm::MissionKind::BossUntouched));
    CHECK_FALSE(rm::AsksTaunt(rm::MissionKind::PairStep));
}
