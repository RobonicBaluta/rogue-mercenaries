// Supply crates in online co-op (desk online-2: the Online: Next Moves workshop's o-parity and S1 "both"; adapters/re5/src/
// online_supply.h): the crate message each PC sends about its own player's crate, what it refuses, and the rules both PCs
// follow (where crates drop, which crate moves when both draw the same spot, when the partner's shows).
#include <cmath>
#include <limits>
#include <tuple>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_supply.h"

namespace supply = rmre5::online_supply;
using supply::State;

namespace {

const supply::Binding kHost{4, 9, 345, 678, 12}, kGuest{9, 4, 678, 345, 12};

supply::Message HostMessage() {
    supply::Message m;
    m.epoch = 12;
    m.sequence = 7;
    m.fromHost = true;
    m.crate = {State::Standing, 5, 0, {1200.5f, -30.0f, 845.25f}};
    m.fightArena = true;
    m.guestSupplyLine = true;
    m.guestTakePercent = 50;
    // The curse card's (curse_wire.h): the host's Ascension curse, the stops' ninth, fought for the first time this arena; the
    // guest's the fifth, a stop's from an earlier arena.
    m.curses = {rmre5::cursecard::Pack({1u << 8, 1u << 8, 9}), rmre5::cursecard::Pack({1u << 4, 0, 0, 1u << 4})};
    m.guestToll = 0x1234;  // what the guest's shots cost it under Frailty (curse_toll.h)
    return m;
}

supply::Message GuestMessage() {
    supply::Message m;
    m.epoch = 12;
    m.sequence = 3;
    m.fromHost = false;
    m.crate = {State::Taking, 9, 64, {-400.0f, 10.0f, 77.0f}};
    return m;
}

}  // namespace

TEST_CASE("online supply: each PC's crate message goes across as it was sent", "[online-supply]") {
    for (const auto& [from, to, sent] : {std::tuple{kHost, kGuest, HostMessage()}, std::tuple{kGuest, kHost, GuestMessage()}}) {
        supply::Packet p{};
        REQUIRE(supply::Encode(from, sent, p));
        CHECK(p[2] == supply::kProtocol);
        supply::Message got;
        REQUIRE(supply::Decode(to, p, got));
        CHECK(got == sent);
        // Only the arena's other machine reads it: this PC's own binding (its slot first) refuses it.
        supply::Message mine;
        CHECK_FALSE(supply::Decode(from, p, mine));
    }
    // The host's flags, each alone, and the Bet.
    supply::Message bet = HostMessage();
    bet.fightArena = false;
    bet.guestSupplyLine = false;
    bet.noAmmoDrops = true;
    bet.guestTakePercent = 100;
    supply::Packet p{};
    REQUIRE(supply::Encode(kHost, bet, p));
    supply::Message got;
    REQUIRE(supply::Decode(kGuest, p, got));
    CHECK(got.noAmmoDrops);
    CHECK_FALSE(got.fightArena);
    CHECK_FALSE(got.guestSupplyLine);
    CHECK(got.guestTakePercent == 100);
    // The guest's rounds kept under the Quartermaster's Bet (2026-12-22, card E): sent with its crate, for the host's run to pay
    // with its own; none counted (-1) sends nothing.
    supply::Message counted = GuestMessage();
    counted.rounds = 437;
    REQUIRE(supply::Encode(kGuest, counted, p));
    CHECK(p[52] == 1);
    REQUIRE(supply::Decode(kHost, p, got));
    CHECK(got.rounds == 437);
    counted.rounds = 0;  // none kept is a count
    REQUIRE(supply::Encode(kGuest, counted, p));
    REQUIRE(supply::Decode(kHost, p, got));
    CHECK(got.rounds == 0);
    REQUIRE(supply::Encode(kGuest, GuestMessage(), p));
    CHECK(p[52] == 0);
    REQUIRE(supply::Decode(kHost, p, got));
    CHECK(got.rounds == -1);
    // A crate gone: state None, nothing else.
    supply::Message none = GuestMessage();
    none.crate = {};
    REQUIRE(supply::Encode(kGuest, none, p));
    REQUIRE(supply::Decode(kHost, p, got));
    CHECK(got.crate.state == State::None);
}

TEST_CASE("online supply: a message that is not one whole is refused", "[online-supply]") {
    supply::Packet good{};
    REQUIRE(supply::Encode(kHost, HostMessage(), good));
    supply::Message out;
    // Every byte changed alone is refused, save the sequence's (any sequence is a message), the position's floats (any
    // finite one), the guest's take percent (any of 1..255), the seats' curses (any set of the nine; checked below) and the
    // guest's toll (any).
    for (std::size_t i = 0; i < good.size(); ++i) {
        if ((i >= 32 && i < 36) || (i >= 40 && i < 52) || i == 53 || i >= 54) continue;
        supply::Packet bad = good;
        bad[i] ^= 0x40;
        INFO("byte " << i);
        CHECK_FALSE(supply::Decode(kGuest, bad, out));
    }
    // Another arena's binding (its epoch) refuses it.
    supply::Binding later = kGuest;
    later.epoch = 13;
    CHECK_FALSE(supply::Decode(later, good, out));
    // A guest's message carrying the host's facts is refused, sent or received.
    supply::Message guest = GuestMessage();
    guest.guestSupplyLine = true;
    supply::Packet p{};
    CHECK_FALSE(supply::Encode(kGuest, guest, p));
    REQUIRE(supply::Encode(kGuest, GuestMessage(), p));
    p[52] = 4;  // the host's no-ammo bit (2 is the guest's own: the flare's crate broken, since 2026-12-22)
    CHECK_FALSE(supply::Decode(kHost, p, out));
    p[52] = 2;
    REQUIRE(supply::Decode(kHost, p, out));
    CHECK(out.flareCrate);
    // Every legal bag fits. Its high byte belongs to the guest only when a count is present.
    supply::Message hostCounted = HostMessage();
    hostCounted.rounds = 12;
    CHECK_FALSE(supply::Encode(kHost, hostCounted, p));
    auto counted = GuestMessage();
    for (int rounds : {65535, 65536, 72000, 89991}) {
        counted.rounds = rounds;
        REQUIRE(supply::Encode(kGuest, counted, p));
        REQUIRE(supply::Decode(kHost, p, out));
        CHECK(out.rounds == rounds);
        CHECK(p[61] == (rounds >> 16));
    }
    counted.rounds = supply::kMaxBagRounds + 1;
    CHECK_FALSE(supply::Encode(kGuest, counted, p));
    REQUIRE(supply::Encode(kGuest, GuestMessage(), p));
    p[61] = 1;
    CHECK_FALSE(supply::Decode(kHost, p, out));
    p[61] = 0;
    p[62] = 5;
    CHECK_FALSE(supply::Decode(kHost, p, out));
    // The host's message always says the guest's take.
    supply::Message host = HostMessage();
    host.guestTakePercent = 0;
    CHECK_FALSE(supply::Encode(kHost, host, p));
    // The curses: only the host says them; a fresh one it does not hold, Ascension's not held, a stop's not held or Ascension's
    // said a stop's too, a tenth curse or a bit past the stop's are refused, sent or received.
    supply::Message guestCursed = GuestMessage();
    guestCursed.curses[1] = rmre5::cursecard::Pack({1u, 0, 0});
    CHECK_FALSE(supply::Encode(kGuest, guestCursed, p));
    for (const std::uint32_t bad : {rmre5::cursecard::Pack({1u, 2u, 0}), rmre5::cursecard::Pack({1u, 0, 2}), rmre5::cursecard::Pack({1u << 9, 0, 0}),
                                    rmre5::cursecard::Pack({1u, 0, 10}), rmre5::cursecard::Pack({1u, 0, 0, 2u}),
                                    rmre5::cursecard::Pack({1u, 0, 1, 1u}), std::uint32_t{1u << 31}}) {
        supply::Message h = HostMessage();
        h.curses[0] = bad;
        INFO("curses " << bad);
        CHECK_FALSE(supply::Encode(kHost, h, p));
    }
    REQUIRE(supply::Encode(kHost, HostMessage(), p));
    p[55] |= 0x04;  // seat 0: packed bit 10, the second curse fresh without being held
    CHECK_FALSE(supply::Decode(kGuest, p, out));
}

TEST_CASE("online supply: a crate is one of three states and its numbers fit them", "[online-supply]") {
    CHECK(supply::Valid(supply::Crate{}));
    CHECK(supply::Valid(supply::Crate{State::Standing, 63, 0, {1.0f, 2.0f, 3.0f}}));
    CHECK(supply::Valid(supply::Crate{State::Taking, 0, 100, {1.0f, 2.0f, 3.0f}}));
    CHECK_FALSE(supply::Valid(supply::Crate{State::Standing, 64, 0, {1.0f, 2.0f, 3.0f}}));  // the map's first 64 spots
    CHECK_FALSE(supply::Valid(supply::Crate{State::Standing, 3, 20, {1.0f, 2.0f, 3.0f}}));  // standing: no take under way
    CHECK_FALSE(supply::Valid(supply::Crate{State::Taking, 3, 101, {1.0f, 2.0f, 3.0f}}));
    CHECK_FALSE(supply::Valid(supply::Crate{State::None, 3, 0, {}}));  // none: nothing else
    CHECK_FALSE(supply::Valid(supply::Crate{static_cast<State>(3), 3, 0, {1.0f, 2.0f, 3.0f}}));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(supply::Valid(supply::Crate{State::Standing, 3, 0, {nan, 2.0f, 3.0f}}));
    CHECK_FALSE(supply::Valid(supply::Crate{State::Standing, 3, 0, {1.0f, 2.0e8f, 3.0f}}));
}

TEST_CASE("online supply: the partner's newest message of the arena is the one kept", "[online-supply]") {
    supply::Inbox in;
    supply::Message m = GuestMessage();
    REQUIRE(in.Accept(m));
    supply::Message older = m;
    older.sequence = 2;
    older.crate = {};
    CHECK_FALSE(in.Accept(older));
    CHECK(in.latest == m);
    CHECK(in.Accept(m));  // the same again: no change
    supply::Message newer = m;
    newer.sequence = 4;
    newer.crate = {};
    REQUIRE(in.Accept(newer));
    CHECK(in.latest.crate.state == State::None);
    // A new arena starts again from its first.
    supply::Message next = GuestMessage();
    next.epoch = 13;
    next.sequence = 1;
    REQUIRE(in.Accept(next));
    CHECK(in.epoch == 13);
}

TEST_CASE("online supply: where crates drop, the take's length, which crate moves", "[online-supply]") {
    // As solo: a fight arena for both, any arena with Supply Line; the Bet keeps them out; off in economy.json is off.
    CHECK(supply::CratesOnline(true, true, false, false));
    CHECK(supply::CratesOnline(true, false, true, false));
    CHECK_FALSE(supply::CratesOnline(true, false, false, false));
    CHECK_FALSE(supply::CratesOnline(true, true, true, true));
    CHECK_FALSE(supply::CratesOnline(false, true, true, false));
    // Scavenger's half, and a plain take, there and back.
    CHECK(supply::TakePercent(0.5) == 50);
    CHECK(supply::TakePercent(1.0) == 100);
    CHECK(supply::TakeMult(supply::TakePercent(0.5)) == Catch::Approx(0.5));
    CHECK(supply::TakePercent(0.0) == 1);
    CHECK(supply::TakePercent(9.0) == 255);
    CHECK(supply::TakePercent(std::numeric_limits<double>::quiet_NaN()) == 100);
    CHECK(supply::TakeMult(0) == Catch::Approx(1.0));
    // Both drew the same spot: the guest's moves, the host's stays.
    const supply::Crate a{State::Standing, 4, 0, {1.0f, 2.0f, 3.0f}};
    const supply::Crate b{State::Taking, 4, 30, {1.0f, 2.0f, 3.0f}};
    CHECK(supply::MustMove(a, b, false));
    CHECK_FALSE(supply::MustMove(a, b, true));
    CHECK_FALSE(supply::MustMove(a, supply::Crate{State::Standing, 5, 0, {1.0f, 2.0f, 3.0f}}, false));
    CHECK_FALSE(supply::MustMove(a, supply::Crate{}, false));
    // The partner's shows while it stands at a spot this PC's map has too; not while they take it.
    CHECK(supply::ShowPartnerCrate(a, true));
    CHECK_FALSE(supply::ShowPartnerCrate(a, false));
    CHECK_FALSE(supply::ShowPartnerCrate(b, true));
    CHECK_FALSE(supply::ShowPartnerCrate(supply::Crate{}, true));
    CHECK(supply::SameSpot({1200.5f, -30.0f, 845.25f}, {1200.0, -31.0, 848.0}));
    CHECK_FALSE(supply::SameSpot({1200.5f, -30.0f, 845.25f}, {1200.0, -31.0, 850.0}));
}

TEST_CASE("group supply includes only the other guests in seat order, even at spot 64", "[online-supply][coop]") {
    const supply::GroupSpots all{0, 64, 34, 1};
    auto trial = HostMessage();
    for (std::uint8_t a = 0; a <= 128; ++a) for (std::uint8_t b = 0; b <= 128; ++b) {
        trial.others = {a, b};
        supply::Packet wire;
        supply::Message received;
        REQUIRE(supply::Encode(kHost, trial, wire));
        REQUIRE(supply::Decode(kGuest, wire, received));
        REQUIRE(received == trial);
    }
    for (int seat = 1; seat <= 3; ++seat) {
        auto m = HostMessage();
        m.others = supply::Relay(all, seat);
        supply::Packet packet;
        REQUIRE(supply::Encode(kHost, m, packet));
        supply::Message received;
        REQUIRE(supply::Decode(kGuest, packet, received));
        CHECK(received == m);
        const auto spots = supply::ForGuest(received.others, seat);
        for (int s = 1; s <= 3; ++s) CHECK(spots[s] == (s == seat ? 0 : all[s]));
        CHECK(supply::EarlierClaim(spots, seat, 63) == (seat > 1));
    }
    auto m = GuestMessage();
    m.others = {3, 0};
    supply::Packet packet;
    CHECK_FALSE(supply::Encode(kGuest, m, packet));
    m = HostMessage();
    m.others = {0, 129};
    CHECK_FALSE(supply::Encode(kHost, m, packet));
}

TEST_CASE("P3 keeps the crate site while taking, including on other guests", "[online-supply][coop]") {
    auto owner = GuestMessage().crate;
    owner.state = State::Taking;
    owner.spot = 63;
    supply::GroupSpots spots{};
    spots[2] = supply::SiteCode(owner, true);
    CHECK(supply::SiteIndex(spots[2]) == 63);
    CHECK_FALSE(supply::StandingSite(spots[2]));
    CHECK(supply::EarlierClaim(spots, 3, 63));
    for (int recipient : {1, 3}) {
        auto host = HostMessage();
        host.others = supply::Relay(spots, recipient);
        supply::Packet packet;
        REQUIRE(supply::Encode(kHost, host, packet));
        supply::Message received;
        REQUIRE(supply::Decode(kGuest, packet, received));
        const auto guest = supply::ForGuest(received.others, recipient);
        CHECK(supply::SiteIndex(guest[2]) == 63);
        CHECK_FALSE(supply::StandingSite(guest[2]));
    }
    owner.state = State::Standing;
    CHECK(supply::StandingSite(supply::SiteCode(owner, true)));
    CHECK(supply::SiteIndex(supply::SiteCode(owner, false)) == -1);
    owner.state = State::None;
    CHECK(supply::SiteIndex(supply::SiteCode(owner, true)) == -1);
}
