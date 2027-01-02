// Nemesis' fight in online co-op (desk nemesis-as-a-boss, answered 2026-12-25: "Online in the same build"; adapters/re5/src/
// online_nemesis.h): the host's message about his acts, his rocket's laser and blasts and his hunt, what it refuses, the guest's
// inbox and the counters that tell a new rocket or return.
#include <cmath>
#include <limits>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_nemesis.h"

namespace nem = rmre5::online_nemesis;
using nem::State;

namespace {

const nem::Binding kHost{4, 9, 345, 678, 12}, kGuest{9, 4, 678, 345, 12};

nem::Message Fight() {
    nem::Message m;
    m.epoch = 12;
    m.sequence = 7;
    m.act = 1;
    m.down = true;
    m.aim = {State::Locked, 1, {1200.5f, 150.0f, -845.25f}, {-30.0f, 120.0f, 77.75f}};
    m.blast = 0x1234;
    m.blastAt = {-400.0f, 10.0f, 77.0f};
    m.blastSeat = 1;
    m.hunts = 3;
    m.huntSeat = 1;
    return m;
}

nem::Message NoFight() {
    nem::Message m;
    m.epoch = 12;
    m.sequence = 2;
    return m;
}

bool Goes(const nem::Message& m) {
    nem::Packet p{};
    return nem::Encode(kHost, m, p);
}

}  // namespace

TEST_CASE("online nemesis: the host's message goes across as it was sent", "[online_nemesis]") {
    for (const nem::Message& sent : {Fight(), NoFight()}) {
        nem::Packet p{};
        REQUIRE(nem::Encode(kHost, sent, p));
        CHECK(p[0] == 15);
        CHECK(p[2] == nem::kProtocol);
        CHECK(p[4] == 'R');
        CHECK(p[5] == 'M');
        CHECK(p[6] == 'N');
        CHECK(p[7] == '1');
        nem::Message got;
        REQUIRE(nem::Decode(kGuest, p, got));
        CHECK(got == sent);
        // Only the arena's other machine reads it: the host's own binding (its slot first) refuses it.
        nem::Message mine;
        CHECK_FALSE(nem::Decode(kHost, p, mine));
    }
    // His Nightmare's flag goes across too (the second read: the guest's banners and blasts as the host's Nightmare's).
    {
        nem::Message m = Fight();
        m.nightmare = true;
        nem::Packet p{};
        REQUIRE(nem::Encode(kHost, m, p));
        CHECK((p[38] & 64) != 0);
        nem::Message got;
        REQUIRE(nem::Decode(kGuest, p, got));
        CHECK(got.nightmare);
        CHECK(got == m);
        // ... never on a "no fight".
        nem::Message none = NoFight();
        none.nightmare = true;
        CHECK_FALSE(Goes(none));
    }
    // Each flag and seat alone, each aim state.
    for (const State s : {State::None, State::Aiming, State::Locked}) {
        nem::Message m = Fight();
        m.down = false;
        m.aim.state = s;
        if (s == State::None) m.aim = {};
        m.blastSeat = 0;
        m.huntSeat = 0;
        nem::Packet p{};
        REQUIRE(nem::Encode(kHost, m, p));
        nem::Message got;
        REQUIRE(nem::Decode(kGuest, p, got));
        CHECK(got == m);
    }
    CHECK(nem::kPacketSize == 80);
    CHECK(nem::kProtocol == 28);
}

TEST_CASE("online nemesis: no fight on says nothing else", "[online_nemesis]") {
    CHECK(nem::Valid(NoFight()));
    nem::Message m = NoFight();
    m.down = true;
    CHECK_FALSE(nem::Valid(m));
    m = NoFight();
    m.blast = 1;
    CHECK_FALSE(nem::Valid(m));
    m = NoFight();
    m.hunts = 1;
    CHECK_FALSE(nem::Valid(m));
    m = NoFight();
    m.aim.state = State::Aiming;
    CHECK_FALSE(nem::Valid(m));
    m = NoFight();
    m.blastAt[1] = 1.0f;
    CHECK_FALSE(nem::Valid(m));
    // The guest sees no rocket and no return in it.
    CHECK_FALSE(nem::NewBlast(0, NoFight()));
    CHECK_FALSE(nem::NewHunt(0, NoFight()));
}

TEST_CASE("online nemesis: what the message refuses", "[online_nemesis]") {
    CHECK(Goes(Fight()));
    nem::Message m = Fight();
    m.fromHost = false;  // the guest never sends one
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.act = 3;
    CHECK_FALSE(Goes(m));
    for (const int act : {0, 1, 2}) {
        m = Fight();
        m.act = static_cast<std::uint8_t>(act);
        CHECK(Goes(m));
    }
    m = Fight();
    m.aim.seat = 2;
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.blastSeat = 2;
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.huntSeat = 2;
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.aim.state = static_cast<State>(4);
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.aim.to[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.blastAt[2] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.aim.from[1] = 2.0e7f;
    CHECK_FALSE(Goes(m));
    // No aim: no seat and no points; no blast yet: nowhere and nobody; no return yet: nobody.
    m = Fight();
    m.aim.state = State::None;
    CHECK_FALSE(Goes(m));
    m.aim = {};
    CHECK(Goes(m));
    m = Fight();
    m.blast = 0;
    CHECK_FALSE(Goes(m));
    m.blastAt = {};
    m.blastSeat = 0;
    CHECK(Goes(m));
    m = Fight();
    m.hunts = 0;
    CHECK_FALSE(Goes(m));
    m.huntSeat = 0;
    CHECK(Goes(m));
    // The envelope: no epoch or sequence, another arena's epoch.
    m = Fight();
    m.sequence = 0;
    CHECK_FALSE(Goes(m));
    m = Fight();
    m.epoch = 13;
    CHECK_FALSE(Goes(m));
}

TEST_CASE("online nemesis: a packet changed on the way is refused", "[online_nemesis]") {
    nem::Packet good{};
    REQUIRE(nem::Encode(kHost, Fight(), good));
    nem::Message got;
    REQUIRE(nem::Decode(kGuest, good, got));
    // Every byte of the envelope, the direction and the unused ones.
    for (const std::size_t at : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{6}, std::size_t{7},
                                 std::size_t{9}, std::size_t{17}, std::size_t{25}, std::size_t{36}, std::size_t{42}, std::size_t{43}}) {
        nem::Packet p = good;
        p[at] = static_cast<std::uint8_t>(p[at] ^ 0x40);
        INFO("byte " << at);
        CHECK_FALSE(nem::Decode(kGuest, p, got));
    }
    // The guest's direction.
    nem::Packet p = good;
    p[36] = 2;
    CHECK_FALSE(nem::Decode(kGuest, p, got));
    // An unused flag bit.
    p = good;
    p[38] = static_cast<std::uint8_t>(p[38] | 0x80);
    CHECK_FALSE(nem::Decode(kGuest, p, got));
    // A NaN in the aim.
    p = good;
    p[47] = 0x7F;
    p[46] = 0xC0;
    CHECK_FALSE(nem::Decode(kGuest, p, got));
    // Another session's challenge, another arena.
    const nem::Binding otherChallenge{9, 4, 678, 346, 12}, otherArena{9, 4, 678, 345, 13};
    CHECK_FALSE(nem::Decode(otherChallenge, good, got));
    CHECK_FALSE(nem::Decode(otherArena, good, got));
    // A guest-made packet in the host's shape is still refused: the act past the last.
    nem::Message bad = Fight();
    bad.act = 2;
    REQUIRE(nem::Encode(kHost, bad, p));
    p[37] = 3;
    CHECK_FALSE(nem::Decode(kGuest, p, got));
}

TEST_CASE("online nemesis: the guest keeps the host's newest of the arena", "[online_nemesis]") {
    nem::Inbox in;
    nem::Message a = Fight();
    a.sequence = 5;
    CHECK(in.Accept(a));
    nem::Message older = a;
    older.sequence = 4;
    older.act = 0;
    CHECK_FALSE(in.Accept(older));
    CHECK(in.latest == a);
    CHECK(in.Accept(a));  // the same again: no change, no harm
    nem::Message changedSame = a;
    changedSame.act = 2;
    CHECK_FALSE(in.Accept(changedSame));  // the same number, other contents: not taken
    nem::Message newer = a;
    newer.sequence = 6;
    newer.down = false;
    CHECK(in.Accept(newer));
    CHECK(in.latest == newer);
    // The next arena starts over, whatever its numbers.
    nem::Message next = NoFight();
    next.epoch = 13;
    next.sequence = 1;
    CHECK(in.Accept(next));
    CHECK(in.epoch == 13);
    CHECK(in.sequence == 1);
    CHECK(in.latest == next);
    nem::Message invalid = Fight();
    invalid.epoch = 13;
    invalid.sequence = 9;
    invalid.act = 7;
    CHECK_FALSE(in.Accept(invalid));
    CHECK(in.latest == next);
}

TEST_CASE("online nemesis: the counters never come back to none", "[online_nemesis]") {
    CHECK(nem::NextBlast(0) == 1);
    CHECK(nem::NextBlast(41) == 42);
    CHECK(nem::NextBlast(0xFFFF) == 1);
    CHECK(nem::NextHunt(0) == 1);
    CHECK(nem::NextHunt(9) == 10);
    CHECK(nem::NextHunt(0xFF) == 1);
    nem::Message m = Fight();
    CHECK(nem::NewBlast(0, m));
    CHECK_FALSE(nem::NewBlast(m.blast, m));
    CHECK(nem::NewBlast(static_cast<std::uint16_t>(m.blast - 1), m));
    CHECK(nem::NewHunt(0, m));
    CHECK_FALSE(nem::NewHunt(m.hunts, m));
    m.blast = 0;
    m.blastAt = {};
    m.blastSeat = 0;
    CHECK_FALSE(nem::NewBlast(0, m));
    // A wrapped counter still reads as a new one.
    m = Fight();
    m.blast = 1;
    CHECK(nem::NewBlast(0xFFFF, m));
}

TEST_CASE("every guest sees the actual Nemesis target for each event", "[online_nemesis][online]") {
    for (std::uint8_t players = 2; players <= 4; ++players) {
        for (std::uint8_t seat = 1; seat < players; ++seat) {
            const nem::Binding host{0, seat, 345, 678, 12}, guest{seat, 0, 678, 345, 12};
            auto sent = Fight();
            sent.players = players;
            nem::Packet packet{};
            nem::Inbox inbox;
            for (std::uint8_t target = 0; target < players; ++target) {
                ++sent.sequence;
                sent.aim.seat = target;
                sent.huntSeat = static_cast<std::uint8_t>((target + 1) % players);
                sent.blastSeat = static_cast<std::uint8_t>((target + 2) % players);
                REQUIRE(nem::Encode(host, sent, packet));
                if (players == 2) {
                    CHECK(packet[42] == 0);
                    CHECK(packet[43] == 0);
                }
                nem::Message got;
                REQUIRE(nem::Decode(guest, packet, got));
                REQUIRE(inbox.Accept(got));
                CHECK(inbox.latest == sent);
                CHECK((got.aim.seat == seat) == (target == seat));
                CHECK((got.huntSeat == seat) == (sent.huntSeat == seat));
                auto stale = got;
                --stale.sequence;
                CHECK_FALSE(inbox.Accept(stale));
            }
            sent.huntSeat = players;
            CHECK_FALSE(nem::Encode(host, sent, packet));
        }
    }
}

TEST_CASE("online Nemesis flies past a dodge on the guest and the host confirms one later blast", "[online_nemesis][flight]") {
    namespace r = rmre5::rocket;
    for (int players : {2,3,4}) {
        auto m = Fight();
        m.down = false;
        m.players = static_cast<std::uint8_t>(players);
        const auto seat = static_cast<std::uint8_t>(players-1);
        m.aim = {State::Locked,seat,{0,100,0},{0,100,500}};
        nem::Inbox guest;
        const auto deliver = [&](const nem::Message& host) {
            nem::Packet wire{};
            nem::Message got;
            REQUIRE(nem::Encode(kHost,host,wire));
            REQUIRE(nem::Decode(kGuest,wire,got));
            return guest.Accept(got);
        };
        REQUIRE(deliver(m));
        auto seen = guest.latest.blast;
        auto shot = r::Launch(m.aim.from,m.aim.to,{});
        ++m.sequence;
        m.aim = nem::InFlight(shot,seat);
        const auto launched = m;
        REQUIRE(deliver(m));
        CHECK(guest.latest.aim.state == State::Flying);
        CHECK(guest.latest.aim.seat == seat);
        CHECK(guest.latest.aim.to == shot.start);
        CHECK_FALSE(nem::NewBlast(seen,guest.latest));
        REQUIRE_FALSE(r::Advance(shot,shot.Next(0.4f),{},{}));
        m.sequence += 3;  // intermediate positions lost
        m.aim = nem::InFlight(shot,seat);
        REQUIRE(deliver(m));
        CHECK(guest.latest.aim.to[2] == 1000);
        CHECK(nem::MuzzleOf(guest.latest.aim) == shot.start);
        CHECK_FALSE(deliver(launched));
        CHECK(guest.latest.aim.to == shot.nose);
        auto impact = r::Advance(shot,shot.Next(0.2f),{},r::Point{0,100,1250});
        REQUIRE(impact);
        ++m.sequence;
        m.aim = {};
        m.blast = nem::NextBlast(seen);
        m.blastAt = impact->at;
        m.blastSeat = seat;
        REQUIRE(deliver(m));
        REQUIRE(nem::NewBlast(seen,guest.latest));
        seen = guest.latest.blast;
        CHECK(guest.latest.blastAt == impact->at);
        CHECK(guest.latest.blastSeat == seat);
        REQUIRE(deliver(m));
        CHECK_FALSE(nem::NewBlast(seen,guest.latest));
        CHECK_FALSE(deliver(launched));
        CHECK(guest.latest.aim.state == State::None);
        auto bad = launched;
        bad.aim.from = bad.aim.to;
        CHECK_FALSE(Goes(bad));
    }
}
