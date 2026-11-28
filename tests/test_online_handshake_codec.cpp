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
