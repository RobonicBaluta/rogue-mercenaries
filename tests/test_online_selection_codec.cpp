#include <catch_amalgamated.hpp>
#include <set>

#include "rm/capabilities.h"
#include "../adapters/re5/src/online_selection_codec.h"

using namespace rmre5::online_selection;

TEST_CASE("Selection capability bit order matches the core protocol", "[online_selection]") {
    constexpr std::array<std::string_view, 9> expected{
        "outgoing_damage", "incoming_damage", "kill_events", "heal", "melee_detect",
        "weapon_id", "enemy_hp", "inventory", "director"};
    REQUIRE(rm::cap::kAll == expected);
    REQUIRE(kKnownCapabilityBits == ((1u << expected.size()) - 1u));
}

namespace {
Binding Player() { return {1, 0, 22, 11, 42}; }
Binding Host() { return {0, 1, 11, 22, 42}; }
Selection Example() {
    Selection s;
    s.character = "sheva"; s.skin = "sheva_hound_wolf";
    s.equipped = {"steady_aim", "extra_ammo", ""};
    s.catalogDigest[0] = 3;
    s.perkCount = 10; s.weaponCount = 3;
    s.capabilities = 0x014B;
    s.unlockedPerks[0] = 0x81; s.unlockedPerks[1] = 0x02;
    s.unlockedWeapons[0] = 0x04;
    return s;
}
}

TEST_CASE("Online selection descriptor is bounded and bound to its owner", "[online_selection]") {
    const auto selection = Example();
    Sender sender(Player());
    Receiver receiver(Host());
    REQUIRE(sender.Begin(selection));
    REQUIRE_FALSE(sender.Begin(selection));
    Packet packet{};
    REQUIRE(Encode(*sender.Pending(), packet));
    REQUIRE(packet.size() == 464);
    Message message;
    REQUIRE(Decode(packet.data(), packet.size(), message));
    REQUIRE(message.selection == selection);
    REQUIRE(receiver.Inspect(message) == Decision::New);
    Message ack;
    REQUIRE_FALSE(receiver.Acknowledge(message, ack));
    REQUIRE(receiver.Commit(message, true));
    REQUIRE(receiver.Inspect(message) == Decision::Duplicate);
    REQUIRE(receiver.Acknowledge(message, ack));
    REQUIRE(Encode(ack, packet));
    auto dirtyAck = packet;
    dirtyAck[42] = 1; // acknowledgements cannot smuggle capabilities
    Message ignored;
    REQUIRE_FALSE(Decode(dirtyAck.data(), dirtyAck.size(), ignored));
    Message response;
    REQUIRE(Decode(packet.data(), packet.size(), response));
    REQUIRE(sender.OnAck(response));
    REQUIRE(sender.Accepted());
    REQUIRE_FALSE(sender.OnAck(response));
    auto changed = message;
    changed.selection.equipped[0] = "different_perk";
    REQUIRE(receiver.Inspect(changed) == Decision::Reject);
    changed = message; ++changed.senderChallenge;
    REQUIRE(receiver.Inspect(changed) == Decision::Reject);
    changed = message; ++changed.epoch;
    REQUIRE(receiver.Inspect(changed) == Decision::Reject);
}

TEST_CASE("Rejected online selections stay rejected on retry", "[online_selection]") {
    Sender sender(Player());
    Receiver receiver(Host());
    REQUIRE(sender.Begin(Example()));
    const auto message = *sender.Pending();
    REQUIRE(receiver.Commit(message, false));
    REQUIRE(receiver.Inspect(message) == Decision::Refused);
    Message ack;
    REQUIRE(receiver.Acknowledge(message, ack));
    REQUIRE(sender.OnAck(ack));
    REQUIRE(sender.Rejected());
    REQUIRE_FALSE(sender.Begin(Example()));
}

TEST_CASE("Online selection codec refuses malformed data", "[online_selection]") {
    Sender sender(Player());
    REQUIRE(sender.Begin(Example()));
    Packet packet{};
    REQUIRE(Encode(*sender.Pending(), packet));
    Message out;
    REQUIRE_FALSE(Decode(nullptr, packet.size(), out));
    REQUIRE_FALSE(Decode(packet.data(), packet.size() - 1, out));
    SECTION("wrong protocol") { packet[2] = 6; }
    SECTION("wrong magic") { packet[7] = '2'; }
    SECTION("reserved byte") { packet[45] = 1; }  // byte 44 is the kept curse since 2026-12-28 (test_online_ascension)
    SECTION("unknown capability") { packet[43] |= 0x02; }
    SECTION("invalid type") { packet[36] = 9; }
    SECTION("different sender and owner") { packet[37] = 0; }
    SECTION("invalid identifier") { packet[48] = '/'; }
    SECTION("missing terminator") { std::fill(packet.begin() + 48, packet.begin() + 112, 'x'); }
    SECTION("nonzero padding") { packet[56] = 1; }
    SECTION("out of range bit") { packet[401] |= 0x04; }
    SECTION("catalog too big") { packet[38] = 1; packet[39] = 1; }
    SECTION("zero digest") { std::fill(packet.begin() + 368, packet.begin() + 400, 0); }
    REQUIRE_FALSE(Decode(packet.data(), packet.size(), out));
}

TEST_CASE("Catalogs are deterministic and unlock bitmaps cannot be truncated", "[online_selection]") {
    const std::vector<std::string> perks{"alpha", "beta", "zeta"};
    const std::vector<std::string> weapons{"handgun", "shotgun"};
    Bits bits{};
    REQUIRE(BuildBits(perks, {"zeta", "unknown"}, bits));
    REQUIRE_FALSE(Unlocked(bits, perks.size(), 0));
    REQUIRE(Unlocked(bits, perks.size(), 2));
    REQUIRE_FALSE(Unlocked(bits, perks.size(), 3));
    REQUIRE_FALSE(BuildBits({"zeta", "alpha"}, {}, bits));
    REQUIRE_FALSE(BuildBits({"alpha", "alpha"}, {}, bits));
    REQUIRE_FALSE(BuildBits({"bad/id"}, {}, bits));
    std::vector<std::string> many;
    for (int i = 0; i < 257; ++i) many.push_back("x" + std::to_string(1000 + i));
    REQUIRE_FALSE(BuildBits(many, {}, bits));
    std::vector<std::uint8_t> bytes;
    REQUIRE(CatalogBytes(perks, weapons, bytes));
    REQUIRE(bytes.size() > 14);
    const auto one = bytes;
    REQUIRE(CatalogBytes(perks, weapons, bytes));
    REQUIRE(bytes == one);
    REQUIRE(CatalogBytes({"a", "bc"}, {}, bytes));
    const auto first = bytes;
    REQUIRE(CatalogBytes({"ab", "c"}, {}, bytes));
    REQUIRE(bytes != first);
    Selection s = Example();
    REQUIRE(MatchesCatalog(s, s.catalogDigest, 10, 3));
    REQUIRE_FALSE(MatchesCatalog(s, s.catalogDigest, 9, 3));
    auto wrong = s.catalogDigest; wrong[0]++;
    REQUIRE_FALSE(MatchesCatalog(s, wrong, 10, 3));
    s.capabilities = 0x0200;
    REQUIRE_FALSE(Valid(s));
}

TEST_CASE("Group continuation selections carry the owner's checkpoint seat", "[online_selection]") {
    auto pick = Example();
    pick.savedOwner = 3;
    Sender sender(Player());
    REQUIRE(sender.Begin(pick));
    Packet packet{};
    REQUIRE(Encode(*sender.Pending(), packet));
    Message decoded;
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    CHECK(decoded.selection.savedOwner == 3);
    packet[47] = 5;
    CHECK_FALSE(Decode(packet.data(), packet.size(), decoded));
}

TEST_CASE("group selections bind pack ownership to the sending member and weapon suffix", "[online_selection]") {
    const std::vector<std::string> packs{"matilda", "rev_handgun"};
    std::vector<std::uint8_t> original, group, different;
    REQUIRE(CatalogBytes({}, {"base"}, original));
    REQUIRE(CatalogBytes({}, {"base"}, group, packs));
    REQUIRE(CatalogBytes({}, {"base"}, different, {"laser_colt", "matilda"}));
    CHECK(group != original);
    CHECK(group != different);
    for (std::uint8_t slot = 2; slot <= 3; ++slot) {
        auto s = Example();
        const std::set<std::string> installed{packs[slot - 2]};
        REQUIRE(PutPacks(s, packs, installed));
        REQUIRE(s.weaponCount == 5);
        CHECK(Unlocked(s.unlockedWeapons, s.weaponCount, 2));
        Sender sender(Binding{slot, 0, 22, 11, 42});
        REQUIRE(sender.Begin(s));
        Packet packet{};
        REQUIRE(Encode(*sender.Pending(), packet));
        Message message;
        REQUIRE(Decode(packet.data(), packet.size(), message));
        REQUIRE(FromPeer(Binding{0, slot, 11, 22, 42}, message));
        CHECK_FALSE(FromPeer(Host(), message));
        std::set<std::string> found;
        REQUIRE(ReadPacks(message.selection, packs, found));
        CHECK(found == installed);
        s.weaponCount = 255;
        CHECK_FALSE(PutPacks(s, packs, installed));
    }
}
