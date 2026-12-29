// Midnight Wesker's rework (2026-11-30, the user: "A and end it early stays"): the chain of his Uroboros attacks, a press kept
// for a move's end, the moves' lengths, his look to the other machine and its codecs both ways.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "../adapters/re5/src/wesker_moves.h"

namespace wk = rmre5::wesker;
namespace sp = rmre5::online_specials;
namespace aw = rmre5::netprobe::arena_wire;
using rmre5::online_inventory::Binding;

TEST_CASE("a chain of the form's attacks: each within 0.6 s of the last one's end counts on, a surge keeps it", "[wesker]") {
    wk::Chain c;
    CHECK(c.Start(10.0, false) == Catch::Approx(1.0));  // the first: no chain
    CHECK(c.Shown(10.5) == 0);
    c.Ended(11.7);
    CHECK(c.Start(12.2, false) == Catch::Approx(1.15));  // 0.5 s after: the second, 15 percent more
    CHECK(c.Shown(12.3) == 2);
    c.Ended(14.4);
    CHECK(c.Start(14.5, true) == Catch::Approx(1.15));  // a surge keeps the count as it is
    c.Ended(15.0);
    CHECK(c.Start(15.5, false) == Catch::Approx(1.30));  // the third
    c.Ended(17.0);
    CHECK(c.Start(17.2, false) == Catch::Approx(1.5));  // the fourth
    c.Ended(19.0);
    CHECK(c.Start(19.1, false) == Catch::Approx(1.5));  // and on: no more than half again
    CHECK(c.count == 5);
    c.Ended(20.0);
    CHECK(c.Shown(21.4) == 5);
    CHECK(c.Shown(21.6) == 0);  // shown 1.5 s after the last
    CHECK(c.Start(20.7, false) == Catch::Approx(1.0));  // 0.7 s after: a new chain
    CHECK(c.count == 1);
}

// The Uroboros Wesker Oomph workshop (2026-12-10, "chain finishers"): the arm dance waits for CHAIN x3, still going.
TEST_CASE("a finisher goes once the chain reaches it, while the chain still goes", "[wesker]") {
    wk::Chain c;
    CHECK(c.Ready(1.0, 0));  // a move without a chain to wait for
    CHECK_FALSE(c.Ready(1.0, 3));
    CHECK(c.Live(1.0) == 0);
    c.Start(1.0, false);
    c.Ended(2.0);
    c.Start(2.3, false);
    CHECK_FALSE(c.Ready(2.5, 3));  // two
    CHECK(c.Live(2.5) == 2);
    c.Ended(3.5);
    c.Start(3.9, false);
    CHECK(c.Ready(4.0, 3));  // the third playing
    c.Ended(5.0);
    CHECK(c.Ready(5.5, 3));  // within the window after it
    CHECK(c.Live(5.5) == 3);
    CHECK_FALSE(c.Ready(5.7, 3));  // past it: the chain is gone
    CHECK(c.Live(5.7) == 0);
    CHECK(c.Ready(5.7, 0));
}

TEST_CASE("a press during a move is kept only in its last half second, and taken once", "[wesker]") {
    wk::Kept k;
    CHECK_FALSE(k.Keep(3, 1.0, 0.8));
    CHECK(k.Take() == -1);
    CHECK(k.Keep(4, 1.0, 0.4));
    CHECK(k.Keep(5, 1.1, 0.3));  // the last press counts
    CHECK(k.at == Catch::Approx(1.1));
    CHECK(k.Take() == 5);
    CHECK(k.Take() == -1);
    CHECK_FALSE(k.Keep(-1, 2.0, 0.1));
}

TEST_CASE("his moves' lengths come from their motions' frames and rates", "[wesker]") {
    CHECK(wk::MotionSeconds(319, 2.2, 0.70) == Catch::Approx(1.69).margin(0.01));  // the lash, cut once the mass is back
    CHECK(wk::MotionSeconds(296, 2.2) == Catch::Approx(2.24).margin(0.01));        // the javelin
    CHECK(wk::MotionSeconds(340, 3.3) + wk::MotionSeconds(231, 3.0) == Catch::Approx(3.0).margin(0.05));  // the slam
    CHECK(wk::MotionSeconds(750, 3.0) == Catch::Approx(4.17).margin(0.01));        // the tornado
    // The arm dance (the boss's whip, swing and chop) and the leap (its jump, cut in the air, then its landing).
    CHECK(wk::MotionSeconds(194, 2.4, 0.85) + wk::MotionSeconds(92, 2.0) + wk::MotionSeconds(57, 1.4) ==
          Catch::Approx(2.59).margin(0.02));
    CHECK(wk::MotionSeconds(76, 1.3, 0.58) + wk::MotionSeconds(68, 1.5, 0.80) == Catch::Approx(1.17).margin(0.02));
    // Midnight's lunge (the shift's blur across, then the knee) and his burst (the boss's Hurricane Kick): mod.cpp's kLungeBusy
    // 1.75 and kBurstBusy 1.1 wait for them.
    CHECK(wk::MotionSeconds(18, 2.0) + wk::MotionSeconds(153, 1.6) == Catch::Approx(1.74).margin(0.01));
    CHECK(wk::MotionSeconds(97, 1.5) == Catch::Approx(1.08).margin(0.01));
    CHECK(wk::MotionSeconds(100, 0.0) == 0.0);
    CHECK(wk::ShownButton("LS") == "L3");
    CHECK(wk::ShownButton("RS") == "R3");
    CHECK(wk::ShownButton("LB") == "LB");
}

TEST_CASE("his look: the borrowed moves by name, and what a new look asks of the copy", "[wesker]") {
    for (std::uint8_t m = 1; m <= wk::kLastMove; ++m) {
        const auto move = static_cast<wk::Move>(m);
        CHECK(wk::MoveOf(wk::BossMoveName(move)) == move);
    }
    CHECK(wk::MoveOf("dual_smg") == wk::Move::DualSmg);  // Twin Fury plays on the copy since 2026-12-21
    CHECK(wk::MoveOf("flip") == wk::Move::None);          // her own dodge: the game's own sync shows it
    CHECK(wk::MoveOf("uroboros_tornado") == wk::Move::Tornado);
    CHECK(wk::MoveOf("uroboros_arm_dance") == wk::Move::ArmDance);
    CHECK(wk::MoveOf("uroboros_leap") == wk::Move::Leap);
    CHECK(static_cast<std::uint8_t>(wk::Move::Leap) <= wk::kLastMove);  // the character skills' chains come after it
    // Midnight Wesker's own dodge and its kick (the Wesker and Uroboros Wesker workshop, 2026-12-28): the boss's moves on the
    // copy too, from the boss Wesker's list; after every move an older build knew, so its numbers stay.
    CHECK(wk::MoveOf("dodge_r") == wk::Move::DodgeRight);
    CHECK(wk::MoveOf("dodge_lb") == wk::Move::DodgeLeftBack);
    CHECK(wk::MoveOf("successive_kick") == wk::Move::SuccessiveKick);
    CHECK(std::string(wk::BossListOwner(wk::Move::SuccessiveKick)) == "wesker");
    CHECK(static_cast<std::uint8_t>(wk::Move::ArmSweep) == 27);
    CHECK(static_cast<std::uint8_t>(wk::Move::DodgeRight) == 28);
    CHECK(wk::kLastMove == static_cast<std::uint8_t>(wk::Move::SuccessiveKick));
    CHECK(wk::Valid(wk::Look{wk::kFormWorn, wk::Move::SuccessiveKick, 3, 9}));
    CHECK(wk::Valid(wk::Look{wk::kFormAll, wk::Move::ArmDance, 3, 9}));
    CHECK(wk::Valid(wk::Look{wk::kFormAll, wk::Move::Leap, 3, 9}));
    CHECK(wk::Valid(wk::Look{wk::kFormAll, wk::Move::Eruption, 3, 9}));
    CHECK_FALSE(wk::Valid(wk::Look{8, wk::Move::None, 0, 0}));
    CHECK_FALSE(wk::Valid(wk::Look{0, static_cast<wk::Move>(wk::kLastMove + 1), 0, 0}));

    // The first look heard only teaches: a move half played is not started, bursts already made are not drawn.
    const wk::Look first{0, wk::Move::Dash, 4, 2};
    wk::LookChange c = wk::Compare(nullptr, first);
    CHECK_FALSE(c.play);
    CHECK(c.rings == 0);
    // A new serial plays its move (the same move twice too), a burst draws its ring, Uroboros on and off.
    c = wk::Compare(&first, wk::Look{0, wk::Move::Burst, 5, 3});
    CHECK(c.play);
    CHECK(c.rings == 1);
    c = wk::Compare(&first, wk::Look{0, wk::Move::Dash, 5, 2});
    CHECK(c.play);
    const wk::Look turned{wk::kFormWorn | wk::kFormScene, wk::Move::Transform, 6, 3};
    c = wk::Compare(&first, turned);
    CHECK(c.wear);
    CHECK_FALSE(c.shed);
    c = wk::Compare(&turned, wk::Look{0, wk::Move::Revert, 7, 3});
    CHECK(c.shed);
    // The bursts count through 255; a gap of many is drawn as three.
    c = wk::Compare(&first, wk::Look{0, wk::Move::Dash, 4, 1});
    CHECK(c.rings == 3);
    CHECK_FALSE(c.play);
}

namespace {
const Binding kGuest{1, 0, 0x2222, 0x1111, 77};
const Binding kHost{0, 1, 0x1111, 0x2222, 77};
}  // namespace

TEST_CASE("the guest's look and its transformation's stacks cross in its specials message", "[wesker][online]") {
    sp::Message m;
    m.epoch = 77;
    m.revision = 4;
    m.look = wk::Look{wk::kFormWorn, wk::Move::Lash, 9, 2};
    m.count = 2;
    m.actions[0].revision = 1;
    m.actions[0].move = sp::Move::Transform;
    m.actions[0].flags = sp::kHoldAll;
    m.actions[0].holdTenths = 40;
    m.actions[0].stacks = 0;
    m.actions[1].revision = 2;
    m.actions[1].move = sp::Move::End;
    m.actions[1].stacks = 12;
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, m, packet));
    CHECK(packet[38] == wk::kFormWorn);
    CHECK(packet[39] == static_cast<std::uint8_t>(wk::Move::Lash));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == m);
    // Stacks only with a transformation or its end; a look out of range is refused.
    auto wrong = m;
    wrong.actions[0].move = sp::Move::Burst;
    wrong.actions[0].flags = 0;
    wrong.actions[0].holdTenths = 0;
    wrong.actions[0].stacks = 3;
    CHECK_FALSE(sp::Encode(kGuest, wrong, packet));
    auto stray = packet;
    REQUIRE(sp::Encode(kGuest, m, stray));
    stray[39] = wk::kLastMove + 1;
    CHECK_FALSE(sp::Decode(kHost, stray, back));
    // The form's moves are moves the host knows.
    for (const sp::Move move : {sp::Move::Lash, sp::Move::Javelin, sp::Move::Slam, sp::Move::Tornado, sp::Move::Surge, sp::Move::Eruption,
                                sp::Move::ArmDance, sp::Move::Leap}) {
        CHECK(sp::FormMove(move));
        sp::Message one;
        one.epoch = 77;
        one.revision = 1;
        one.count = 1;
        one.actions[0].revision = 1;
        one.actions[0].move = move;
        one.actions[0].count = 1;
        one.actions[0].hits[0] = {5, 7560, -1};  // the chop on a boss at CHAIN x4 by arena 12 (over the old 5000)
        CHECK(sp::Encode(kGuest, one, packet));
        sp::Message heard;
        REQUIRE(sp::Decode(kHost, packet, heard));
        CHECK(heard.actions[0].move == move);
        CHECK(heard.actions[0].hits[0].damage == 7560);
    }
    CHECK(sp::Move::Leap < sp::kLastMove);  // the character skill's use comes after it
    CHECK_FALSE(sp::FormMove(sp::Move::Dash));
    CHECK_FALSE(sp::FormMove(sp::Move::End));
}

TEST_CASE("the host's look crosses in the heartbeat's last block", "[wesker][online][combat_hud]") {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    rmre5::netprobe::ArenaHud hud;
    hud.look = wk::Look{wk::kFormWorn | wk::kFormEnding, wk::Move::Revert, 200, 255};
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23), 520 until the skill cues, 480 until the traits block (2026-12-21), 308 until the look, 316 until the guest's arrows (2026-11-30), 320 until the rounds back, 340 until the elites, 380 until the skills, 464 until the named guns, 472 until the perks at work
    CHECK(packet[aw::kLookAt] == 1);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->look);
    CHECK(*copy.snapshot.hud->look == *hud.look);
    auto stray = packet;
    stray[aw::kLookAt + 6] = 1;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kLookAt + 1] = 0x80;  // no such form bit
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    m.snapshot.hud->look.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kLookAt; i < aw::kPacketSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->look);
}

TEST_CASE("the guest's arrows cross in the heartbeat's own block, counted on as they wrap", "[wesker][online][combat_hud]") {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    rmre5::netprobe::ArenaHud hud;
    hud.guestArrows = 0xFFFE;  // near the wrap: the guest adds what is new by the difference
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[aw::kArrowsAt] == 1);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->guestArrows);
    CHECK(*copy.snapshot.hud->guestArrows == 0xFFFE);
    CHECK(static_cast<std::uint16_t>(std::uint16_t{3} - *copy.snapshot.hud->guestArrows) == 5);  // 3 heard next: 5 new
    auto stray = packet;
    stray[aw::kArrowsAt + 1] = 1;  // its spare byte
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    // None: the block is empty, and a stray count without its flag is refused.
    m.snapshot.hud->guestArrows.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kArrowsAt; i < aw::kArrowsAt + aw::kArrowsSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->guestArrows);
    stray = packet;
    stray[aw::kArrowsAt + 2] = 7;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
}

// M11b B3 (2026-11-30): a guest's rounds back from its headshots, by gun, counted on as they wrap.
TEST_CASE("the guest's headshot rounds cross by gun in the heartbeat's own block", "[wesker][online][combat_hud]") {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    rmre5::netprobe::ArenaHud hud;
    rmre5::netprobe::ArenaRounds rounds;
    rounds.count = 2;
    rounds.list[0] = {0x0102, 0xFFFF};  // the M92F, about to wrap
    rounds.list[1] = {0x0105, 3};       // the S75
    hud.guestRounds = rounds;
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[aw::kRoundsAt] == 1);
    CHECK(packet[aw::kRoundsAt + 1] == 2);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->guestRounds);
    CHECK(*copy.snapshot.hud->guestRounds == rounds);
    CHECK(static_cast<std::uint16_t>(std::uint16_t{1} - copy.snapshot.hud->guestRounds->list[0].total) == 2);  // 1 heard next: 2 new
    // A gun without its item, a third entry beyond the count, a count over four, a spare byte: refused.
    auto stray = packet;
    stray[aw::kRoundsAt + 4] = 0;
    stray[aw::kRoundsAt + 5] = 0;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kRoundsAt + 4 + 2 * 4] = 7;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kRoundsAt + 1] = 5;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kRoundsAt + 2] = 1;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    // None yet: the block's flag with no guns (the guest starts listening); none at all: the block empty.
    m.snapshot.hud->guestRounds = rmre5::netprobe::ArenaRounds{};
    REQUIRE(aw::Encode(m, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud->guestRounds);
    CHECK(copy.snapshot.hud->guestRounds->count == 0);
    m.snapshot.hud->guestRounds.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kRoundsAt; i < aw::kRoundsAt + aw::kRoundsSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->guestRounds);
    CHECK(aw::kPacketSize == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23)
}

TEST_CASE("Krauser's arm crosses as its own move", "[wesker][online]") {
    sp::Message one;
    one.epoch = 77;
    one.revision = 1;
    one.count = 1;
    one.actions[0].revision = 1;
    one.actions[0].move = sp::Move::ArmSweep;
    one.actions[0].count = 1;
    one.actions[0].hits[0] = {5, 900, -1};
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, one, packet));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back.actions[0].move == sp::Move::ArmSweep);
    auto past = one;
    past.actions[0].move = static_cast<sp::Move>(static_cast<int>(sp::kLastMove) + 1);  // past the last the host knows
    CHECK_FALSE(sp::Encode(kGuest, past, packet));
}
