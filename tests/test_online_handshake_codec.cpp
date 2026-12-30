#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_handshake_codec.h"

using namespace rmre5::netprobe::wire;

namespace {
Hello Example() {
    Hello h;
    h.slot = 1;
    h.nonce = 0x123456789ABCDEF0ull;
    h.echo = 0xFEDCBA9876543210ull;
    h.identity.modVersion = "0.3.1o";
    h.identity.adapterVersion = "re5-11465250-a1";
    h.identity.configSha256 = std::string(64, 'A');
    return h;
}
}

TEST_CASE("online handshake identities and challenges survive wire encoding", "[online]") {
    const Hello original = Example();
    Packet packet{};
    REQUIRE(Encode(original, packet));
    Hello received;
    REQUIRE(Decode(packet.data(), packet.size(), received));
    CHECK(received.slot == original.slot);
    CHECK(received.nonce == original.nonce);
    CHECK(received.echo == original.echo);
    CHECK(received.identity.modVersion == original.identity.modVersion);
    CHECK(received.identity.adapterVersion == original.identity.adapterVersion);
    CHECK(received.identity.configSha256 == original.identity.configSha256);
}

TEST_CASE("online handshake rejects invalid frames without accepting their identity", "[online]") {
    Packet valid{};
    REQUIRE(Encode(Example(), valid));
    Hello received;
    CHECK_FALSE(Decode(nullptr, valid.size(), received));
    CHECK_FALSE(Decode(valid.data(), valid.size() - 1, received));
    SECTION("unknown packet version") { valid[2] = 4; }
    SECTION("invalid sender") { valid[1] = 16; }
    SECTION("bad signature") { valid[4] = 'X'; }
    SECTION("zero challenge") { std::fill(valid.begin() + 8, valid.begin() + 16, 0); }
    SECTION("bad digest") { valid[88] = 'z'; }
    SECTION("nonzero version padding") { valid[54] = 'X'; }
    CHECK_FALSE(Decode(valid.data(), valid.size(), received));
}

TEST_CASE("online handshake refuses identities that cannot be sent", "[online]") {
    Hello hello = Example();
    Packet packet{};
    SECTION("missing version") { hello.identity.modVersion.clear(); }
    SECTION("version too long") { hello.identity.adapterVersion.assign(32, 'a'); }
    SECTION("invalid digest") { hello.identity.configSha256.assign(64, 'x'); }
    SECTION("slot invalid") { hello.slot = 16; }
    SECTION("challenge missing") { hello.nonce = 0; }
    CHECK_FALSE(Encode(hello, packet));
}

TEST_CASE("online handshake binds a peer and tolerates reordered hellos", "[online]") {
    auto hello = Example();
    CHECK_FALSE(ChangedPeer(0xFF, 0, hello));
    CHECK_FALSE(ChangedPeer(hello.slot, hello.nonce, hello));
    CHECK(ChangedPeer(hello.slot, hello.nonce + 1, hello));
    CHECK(ChangedPeer(hello.slot + 1, hello.nonce, hello));
    CHECK_FALSE(Acknowledged(false, 42, 0));
    CHECK(Acknowledged(false, 42, 42));
    CHECK(Acknowledged(true, 42, 0));
    CHECK_FALSE(Acknowledged(true, 0, 0));
}

TEST_CASE("Rogue lobby discovery requires the same identity as the run handshake", "[online][online_discovery]") {
    const auto host = Example().identity;
    const auto tag = LobbyCompatibilityTag(host);
    REQUIRE_FALSE(tag.empty());
    auto guest = host;
    CHECK(LobbyCompatibilityTag(guest) == tag);
    SECTION("gameplay content") { guest.configSha256.back() = 'B'; }
    SECTION("version boundaries") {
        guest.adapterVersion = guest.modVersion.back() + guest.adapterVersion;
        guest.modVersion.pop_back();
    }
    SECTION("adapter release") { guest.adapterVersion += "b"; }
    SECTION("incomplete fingerprint") {
        guest.configSha256.pop_back();
        CHECK(LobbyCompatibilityTag(guest).empty());
    }
    CHECK(LobbyCompatibilityTag(guest) != tag);
}

TEST_CASE("group hellos bind all slots in host order and target only the intended member", "[online][coop]") {
    namespace roster = rmre5::online_roster;
    rmre5::match_check::View native;
    native.seatByte[9] = 0x82;
    native.seatByte[6] = 0x80;
    native.seatByte[11] = 0x81;
    native.seatByte[1] = 0x83;
    native.seatState.fill(2);
    native.own = 9;
    const auto host = roster::Match(native, 2, 2);
    REQUIRE(host);
    REQUIRE(host->Peers() == 3);
    CHECK(roster::Destination(*host, 0) == 6);
    CHECK(roster::Destination(*host, 1) == 11);
    CHECK(roster::Destination(*host, 2) == 1);
    CHECK(roster::Destination(*host, 3) == roster::kNowhere);
    CHECK(roster::PeerFor(*host, 9) == -1);
    native.own = 1;
    const auto guest = roster::Match(native, 2, 3);
    REQUIRE(guest);
    CHECK(guest->localRunSeat == 3);
    CHECK(host->SignalSeat(true, 1, 0) == 2);   // direct P3 action
    CHECK(host->SignalSeat(true, 1, 3) == -1);  // P3 cannot impersonate P4
    CHECK(guest->SignalSeat(false, 0, 0) == 0);
    CHECK(guest->SignalSeat(false, 0, 2) == 2);  // P4 sees P3 through the host
    CHECK(guest->SignalSeat(false, 0, 3) == -1); // no echo to P4
    CHECK(guest->SignalSeat(false, 0, 4) == -1);
    CHECK(roster::LobbySeat(native, 2, 3) == 3);
    CHECK(roster::LobbySeat(native, 2, 1) == 2);
    native.seatState[0] = 0;
    CHECK(roster::LobbySeat(native, 2, 3) == 2);
    native.seatState[0] = 2;
    CHECK(roster::SavedSeatMatches(*guest, false, 4, 3));
    CHECK_FALSE(roster::SavedSeatMatches(*guest, false, 4, 2));
    CHECK_FALSE(roster::SavedSeatMatches(*guest, false, 3, 3));
    CHECK(roster::Destination(*guest, 0) == 9);
    CHECK(roster::PeerFor(*guest, 6) == -1);
    auto hello = Example();
    GroupPacket packet{};
    REQUIRE(EncodeGroup(*guest, hello, packet));
    Hello decoded;
    REQUIRE(DecodePeer(*host, 2, packet.data(), packet.size(), decoded));
    CHECK(decoded.nonce == hello.nonce);
    CHECK_FALSE(DecodePeer(*host, 1, packet.data(), packet.size(), decoded));
    CHECK_FALSE(DecodePeer(*host, 2, packet.data(), packet.size() - 1, decoded));
    packet.back() ^= 1;
    CHECK_FALSE(DecodePeer(*host, 2, packet.data(), packet.size(), decoded));
    Packet pair{};
    REQUIRE(Encode(hello, pair));
    CHECK_FALSE(DecodePeer(*host, 2, pair.data(), pair.size(), decoded));
    native.seatByte[5] = 0x81;
    CHECK_FALSE(roster::Match(native, 2, 3));
    native.seatByte[5] = native.seatByte[11] = 0;
    CHECK_FALSE(roster::Match(native, 2, 3));
    native.seatState[1] = 0;
    const auto trio = roster::Match(native, 2, 3);
    REQUIRE(trio);
    CHECK(trio->localRunSeat == 2);
    CHECK(trio->players == 3);
    native.seatState[0] = 0;
    native.seatByte[6] = 0;
    const auto two = roster::Match(native, 2, 3);
    REQUIRE(two);
    CHECK(roster::Destination(*two, 0) == -2);
    CHECK_FALSE(DecodePeer(*two, 0, pair.data(), pair.size(), decoded));  // not the bound host
    hello.slot = 9;
    REQUIRE(Encode(hello, pair));
    CHECK(DecodePeer(*two, 0, pair.data(), pair.size(), decoded));
    CHECK_FALSE(EncodeGroup(*two, hello, packet));
}

TEST_CASE("a departed member's stale seated bit cannot join the handshake", "[online][coop]") {
    namespace roster = rmre5::online_roster;
    for (const int stale : {3, 5, 0}) {
        CAPTURE(stale);
        rmre5::match_check::View native;
        native.seatState = {2, 2, stale, 0};
        native.seatByte[0] = 0x80;
        native.seatByte[1] = 0x81;
        native.seatByte[2] = 0x82;
        native.own = 0;
        const auto host = roster::Match(native, 0, 0);
        REQUIRE(host);
        REQUIRE(host->Pair());
        CHECK(host->Peers() == 1);
        CHECK(host->RunSeat(2) == -1);
        CHECK(roster::PeerFor(*host, 2) == -1);
        native.own = 1;
        const auto guest = roster::Match(native, 0, 1);
        REQUIRE(guest);
        CHECK(guest->members == host->members);
        CHECK(guest->localRunSeat == 1);
        Packet packet{};
        Hello decoded;
        auto hello = Example();
        hello.slot = 2;
        REQUIRE(Encode(hello, packet));
        CHECK_FALSE(DecodePeer(*host, 0, packet.data(), packet.size(), decoded));
        hello.slot = 1;
        REQUIRE(Encode(hello, packet));
        REQUIRE(DecodePeer(*host, 0, packet.data(), packet.size(), decoded));
        hello.slot = 0;
        REQUIRE(Encode(hello, packet));
        REQUIRE(DecodePeer(*guest, 0, packet.data(), packet.size(), decoded));

        // A later active slot still joins in lobby order, even while the old member byte lingers.
        native.seatState[3] = 1;
        native.seatByte[3] = 0x83;
        native.own = 3;
        const auto third = roster::Match(native, 0, 3);
        REQUIRE(third);
        REQUIRE(third->players == 3);
        CHECK(third->localRunSeat == roster::LobbySeat(native, 0, 3));
        CHECK(third->localRunSeat == 2);
        native.own = 0;
        native.seatByte[2] = 0;
        const auto stable = roster::Match(native, 0, 0);
        REQUIRE(stable);
        CHECK(roster::DescribeSeats(*stable) == roster::DescribeSeats(*third));
        GroupPacket group{};
        hello.slot = 3;
        REQUIRE(EncodeGroup(*third, hello, group));
        REQUIRE(DecodePeer(*stable, 1, group.data(), group.size(), decoded));
        native.seatState[2] = 1;
        CHECK_FALSE(roster::Match(native, 0, 0));  // a joining guest has not received a member yet
        native.seatState[2] = stale;
        native.seatState[0] = stale;
        CHECK_FALSE(roster::Match(native, 0, 0));
        native.own = 1;
        CHECK_FALSE(roster::Match(native, 0, 1));
        native.seatState[0] = 2;
        native.seatState[1] = stale;
        CHECK_FALSE(roster::Match(native, 0, 1));
    }
}
