// Elites online (M11b B6, 2026-11-30, "continue with the online work"): the host's director makes them, its arena plays
// them and its heartbeat lists the live ones (each one's network id, its kind, its health and an armored one's armor) for
// the guest's copies; a vampiric mini-boss's hit on the guest crosses to the host as its own use.
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_elites.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "rm/content.h"
#include "test_support.h"

namespace oe = rmre5::online_elites;
namespace aw = rmre5::netprobe::arena_wire;
namespace sp = rmre5::online_specials;
using rmre5::netprobe::ArenaElite;
using rmre5::netprobe::ArenaElites;

TEST_CASE("Every elite of the economy has a kind on the wire, and back", "[online][online_elites]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& el = loaded.content->economy().elites;
    REQUIRE_FALSE(el.affixes.empty());
    REQUIRE_FALSE(el.elements.empty());
    for (const auto* names : {&el.affixes, &el.elements}) {
        for (const std::string& name : *names) {
            const auto kind = oe::KindOf(name);
            CHECK(kind >= 1);
            CHECK(kind <= oe::kLastKind);
            CHECK(oe::NameOf(kind) == name);
        }
    }
    CHECK(oe::KindOf("") == 0);
    CHECK(oe::KindOf("vampire") == 0);
    CHECK(oe::NameOf(0).empty());
    CHECK(oe::NameOf(oe::kLastKind + 1).empty());
    // The shares: nothing left is 0, a sliver still 1, all of it 255.
    CHECK(oe::Share255(0, 100) == 0);
    CHECK(oe::Share255(1, 100000) == 1);
    CHECK(oe::Share255(100, 100) == 255);
    CHECK(oe::Share255(50, 100) == 128);
    CHECK(oe::Share255(10, 0) == 0);
    CHECK(oe::Share255(150, 100) == 255);
}

namespace {
aw::Message Heartbeat() {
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
    m.snapshot.hud = rmre5::netprobe::ArenaHud{};
    return m;
}
}  // namespace

TEST_CASE("The host's elites cross in the heartbeat's own block", "[online][online_elites]") {
    auto m = Heartbeat();
    ArenaElites elites;
    elites.count = 2;
    elites.list[0] = {0x0123, oe::KindOf("armored"), 200, 90};
    elites.list[1] = {0x0456, oe::KindOf("incendiary"), 255, 0};
    m.snapshot.hud->elites = elites;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(aw::kPacketSize == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23)
    CHECK(packet[aw::kElitesAt] == 1);
    CHECK(packet[aw::kElitesAt + 1] == 2);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->elites);
    CHECK(*copy.snapshot.hud->elites == elites);

    // Refused: an enemy twice, a kind past the last or none, no health, armor on what is not armored, an entry past the
    // count, a count over the most, a spare byte.
    const auto refused = [&](auto&& change) {
        auto bad = m;
        change(*bad.snapshot.hud->elites);
        aw::Packet out{};
        return !aw::Encode(bad, out);
    };
    CHECK(refused([](ArenaElites& e) { e.list[1].enemy = e.list[0].enemy; }));
    CHECK(refused([](ArenaElites& e) { e.list[1].kind = oe::kLastKind + 1; }));
    CHECK(refused([](ArenaElites& e) { e.list[1].kind = 0; }));
    CHECK(refused([](ArenaElites& e) { e.list[1].health = 0; }));
    CHECK(refused([](ArenaElites& e) { e.list[1].armor = 10; }));
    CHECK(refused([](ArenaElites& e) { e.list[2] = {0x0789, 1, 10, 0}; }));
    CHECK(refused([](ArenaElites& e) { e.count = ArenaElites::kMax + 1; }));
    auto stray = packet;
    stray[aw::kElitesAt + 4 + 5] = 1;  // the first entry's spare byte
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kElitesAt + 4 + 2 * 6] = 7;  // an entry past the count
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kElitesAt + 2] = 1;  // the header's spare byte
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));

    // None alive: the block's flag with no entries; none sent: the block empty.
    m.snapshot.hud->elites = ArenaElites{};
    REQUIRE(aw::Encode(m, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud->elites);
    CHECK(copy.snapshot.hud->elites->count == 0);
    m.snapshot.hud->elites.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kElitesAt; i < aw::kElitesAt + aw::kElitesSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->elites);
}

TEST_CASE("A vampiric mini-boss's hit on the guest crosses as its own use", "[online][online_elites]") {
    using sp::Binding;
    const Binding guest{1, 0, 0x2222, 0x1111, 77};
    const Binding host{0, 1, 0x1111, 0x2222, 77};
    sp::Message m;
    m.epoch = 77;
    m.revision = 1;
    m.count = 1;
    m.actions[0].revision = 1;
    m.actions[0].move = sp::Move::Vampire;
    m.actions[0].count = 1;
    m.actions[0].hits[0] = {0x0123, 45, -1};  // the mini-boss, the health its hit took
    sp::Packet packet{};
    REQUIRE(sp::Encode(guest, m, packet));
    sp::Message back;
    REQUIRE(sp::Decode(host, packet, back));
    CHECK(back.actions[0].move == sp::Move::Vampire);
    CHECK(back.actions[0].hits[0].damage == 45);
    // One hit only, no holds or crits; and nothing past it.
    auto bad = m;
    bad.actions[0].count = 2;
    bad.actions[0].hits[1] = {0x0124, 10, -1};
    CHECK_FALSE(sp::Encode(guest, bad, packet));
    bad = m;
    bad.actions[0].crits = 1;
    CHECK_FALSE(sp::Encode(guest, bad, packet));
    bad = m;
    bad.actions[0].flags = sp::kHoldHits;
    bad.actions[0].holdTenths = 5;
    CHECK_FALSE(sp::Encode(guest, bad, packet));
    bad = m;
    bad.actions[0].move = static_cast<sp::Move>(static_cast<int>(sp::kLastMove) + 1);
    CHECK_FALSE(sp::Encode(guest, bad, packet));
}

// The 9 Dec tester logs (lobby 243754637611098): the guest logged "health 0" for each copy of the host's mini-bosses, and
// a copy keeps the game's 1000 of a plain Majini while the host's has 3000.
TEST_CASE("A guest's copy of a mini-boss shows the host's health from the heartbeat, never its own", "[online][online_elites]") {
    // The host's regenerating Majini, full at 3000, then hurt to 2400; the heartbeat carries each as a share.
    auto m = Heartbeat();
    ArenaElites elites;
    elites.count = 1;
    elites.list[0] = {27, oe::KindOf("regenerating"), oe::Share255(3000, 3000), 0};
    m.snapshot.hud->elites = elites;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message heard;
    REQUIRE(aw::Decode(packet.data(), packet.size(), heard));
    REQUIRE(heard.snapshot.hud->elites);
    const auto full = heard.snapshot.hud->elites->list[0].health;
    CHECK(full == 255);
    // The copy here is a plain Majini's 1000 of 1000, or already 0 in the game while the host's lives: the host's share shows.
    CHECK(oe::ShownHealth(true, 1000, 1000, full) == Catch::Approx(1.0f));
    CHECK(oe::ShownHealth(true, 0, 1000, full) == Catch::Approx(1.0f));
    CHECK(oe::ShownHealth(true, 1000, 1000, oe::Share255(2400, 3000)) == Catch::Approx(204.0f / 255.0f));
    CHECK(oe::ShownHealth(true, 1000, 1000, oe::Share255(1, 3000)) > 0.0f);  // a sliver still shows
    // This machine's own elite (the host's, or offline): its own health.
    CHECK(oe::ShownHealth(false, 2400, 3000, 0) == Catch::Approx(0.8f));
    CHECK(oe::ShownHealth(false, 0, 3000, 255) == 0.0f);
    CHECK(oe::ShownHealth(false, 10, 0, 255) == 0.0f);
}
