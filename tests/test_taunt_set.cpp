// The taunts' set in a fight (adapter taunt_set.h; the Taunts workshop, 2026-12-29): a tap plays the top one, a hold opens the
// wheel and the D-pad picks; the partner's message of which taunt a provoke plays, both directions, and what the partner's
// copy plays without it.
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/taunt_set.h"

using namespace rmre5;
using rm::crates::TauntSet;

namespace {
const tauntset::Binding kHost{4, 9, 345, 678, 21}, kGuest{9, 4, 678, 345, 21};
const TauntSet kFull{"own", "pose-wag", "", "pose-jill"};
}  // namespace

TEST_CASE("the taunt: a tap plays the set's top one on release, a hold opens the wheel and the D-pad picks", "[taunts]") {
    tauntset::Wheel w;
    // A tap: nothing on the press, the top one on the release.
    CHECK(w.Step(true, -1, kFull, true, 1.0).play == -1);
    CHECK(w.Step(true, -1, kFull, true, 1.2).play == -1);
    const tauntset::Out tap = w.Step(false, -1, kFull, true, 1.3);
    CHECK(tap.play == 0);
    CHECK_FALSE(w.Open());
    // A hold: the wheel at half a second, then RIGHT on the D-pad.
    CHECK(w.Step(true, -1, kFull, true, 2.0).play == -1);
    const tauntset::Out opened = w.Step(true, -1, kFull, true, 2.0 + tauntset::kHoldSeconds);
    CHECK(opened.opened);
    CHECK(w.Open());
    CHECK(w.Step(false, -1, kFull, true, 2.7).play == -1);  // let go: still open, for a pick
    CHECK(w.Step(false, 2, kFull, true, 2.8).play == -1);   // DOWN is empty: nothing
    const tauntset::Out pick = w.Step(false, 1, kFull, true, 2.9);
    CHECK(pick.play == 1);
    CHECK(pick.closed);
    CHECK_FALSE(w.Open());
    // The wheel's time runs out once let go.
    w.Step(true, -1, kFull, true, 5.0);
    REQUIRE(w.Step(true, -1, kFull, true, 5.6).opened);
    w.Step(false, -1, kFull, true, 5.7);
    CHECK(w.Step(false, -1, kFull, true, 5.7 + tauntset::kWheelSeconds + 0.1).closed);
    // The taunt pressed again while it is open: closed, nothing played, and that press's release is no tap.
    w.Step(true, -1, kFull, true, 10.0);
    REQUIRE(w.Step(true, -1, kFull, true, 10.6).opened);
    w.Step(false, -1, kFull, true, 10.7);
    const tauntset::Out again = w.Step(true, -1, kFull, true, 10.8);
    CHECK(again.closed);
    CHECK(again.play == -1);
    CHECK(w.Step(false, -1, kFull, true, 10.9).play == -1);
    // Not allowed (no arena, a screen): nothing, and the wheel closes.
    w.Step(true, -1, kFull, true, 20.0);
    REQUIRE(w.Step(true, -1, kFull, true, 20.6).opened);
    CHECK(w.Step(true, -1, kFull, false, 20.7).closed);
    CHECK_FALSE(w.Open());
}

TEST_CASE("the taunt: a set of one plays it on the press; the D-pad's slots", "[taunts]") {
    tauntset::Wheel w;
    const TauntSet one{"", "", "pose-wag", ""};
    CHECK(w.Step(true, -1, one, true, 1.0).play == 2);
    CHECK(w.Step(true, -1, one, true, 1.8).play == -1);  // held: nothing more
    CHECK(w.Step(false, -1, one, true, 2.0).play == -1);  // its release is no tap
    CHECK(w.Step(true, -1, TauntSet{}, true, 3.0).play == -1);  // an empty set: nothing (the game's own taunt)
    // A button held as the arena begins is no press.
    tauntset::Wheel held;
    held.Idle(true);
    CHECK(held.Step(true, -1, kFull, true, 1.0).play == -1);
    CHECK(held.Step(false, -1, kFull, true, 1.1).play == -1);
    CHECK(tauntset::SlotOfDpad(tauntset::kDpadUp) == 0);
    CHECK(tauntset::SlotOfDpad(tauntset::kDpadRight) == 1);
    CHECK(tauntset::SlotOfDpad(tauntset::kDpadDown) == 2);
    CHECK(tauntset::SlotOfDpad(tauntset::kDpadLeft) == 3);
    CHECK(tauntset::SlotOfDpad(tauntset::kDpadUp | tauntset::kDpadLeft) == -1);
    CHECK(tauntset::SlotOfDpad(0x1000) == -1);  // A
}

TEST_CASE("the taunt's message: both directions, bound to the session and the arena; what the partner's copy plays", "[taunts][online]") {
    for (const bool fromHost : {true, false}) {
        const tauntset::Binding& from = fromHost ? kHost : kGuest;
        const tauntset::Binding& to = fromHost ? kGuest : kHost;
        tauntset::Taunt sent;
        sent.epoch = 21;
        sent.sequence = 3;
        sent.fromHost = fromHost;
        sent.id = "pose-dusthands";
        tauntset::Packet p{};
        REQUIRE(tauntset::Encode(from, sent, p));
        CHECK(p[2] == 34);
        CHECK(p[4] == 'R');
        CHECK(p[6] == 'B');
        tauntset::Taunt got;
        REQUIRE(tauntset::Decode(to, p, got));
        CHECK(got == sent);
        tauntset::Taunt mine;
        CHECK_FALSE(tauntset::Decode(from, p, mine));  // its own: the challenges the other way round
        tauntset::Packet bent = p;
        bent[62] = 'x';  // past the id's zero: not as it was sent
        CHECK_FALSE(tauntset::Decode(to, bent, mine));
        tauntset::Binding other = to;
        other.epoch = 22;
        CHECK_FALSE(tauntset::Decode(other, p, mine));
    }
    tauntset::Taunt bad;
    bad.epoch = 21;
    bad.sequence = 1;
    bad.id = "a-very-long-taunt-id-past-24";
    tauntset::Packet p{};
    CHECK_FALSE(tauntset::Encode(kHost, bad, p));
    bad.id = "bad id";
    CHECK_FALSE(tauntset::Encode(kHost, bad, p));
    bad.id = "own";
    bad.sequence = 0;
    CHECK_FALSE(tauntset::Encode(kHost, bad, p));
    // The inbox: newer replaces older, a new arena starts again.
    tauntset::Inbox in;
    tauntset::Taunt t;
    t.epoch = 21;
    t.sequence = 2;
    t.id = "pose-wag";
    CHECK(in.Accept(t));
    t.sequence = 1;
    CHECK_FALSE(in.Accept(t));
    t.epoch = 22;
    CHECK(in.Accept(t));
    // The partner's copy: their message within a second of its provoke; else their set's top one; else their own.
    t.id = "pose-chin";
    const std::optional<tauntset::Taunt> heard = t;
    CHECK(tauntset::PartnerTaunt(heard, 10.2, 10.0, kFull) == "pose-chin");
    CHECK(tauntset::PartnerTaunt(heard, 9.3, 10.0, kFull) == "pose-chin");
    CHECK(tauntset::PartnerTaunt(heard, 5.0, 10.0, TauntSet{"", "pose-wag", "", ""}) == "pose-wag");
    CHECK(tauntset::PartnerTaunt(std::nullopt, 0.0, 10.0, TauntSet{}) == "own");
}
