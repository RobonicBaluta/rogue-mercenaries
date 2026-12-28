// Guns as solo shows them, online (desk next-things-for-online, the "Online: the next batch" workshop's G, 2026-12-28;
// adapters/re5/src/online_gun_wire.h): the host's message with both seats' element guns and its blasts and clouds, what it
// refuses, the guest's inbox, which looks each PC paints, the events played once, and each PC's pack guns as the lobby carries them.
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_gun_wire.h"
#include "rm/content.h"
#include "test_support.h"

namespace gw = rmre5::online_gunwire;

namespace {

const gw::Binding kHost{4, 9, 345, 678, 12}, kGuest{9, 4, 678, 345, 12};

gw::Message Full() {
    gw::Message m;
    m.epoch = 12;
    m.sequence = 7;
    gw::PutGuns(m, 0, {{0x0100, 0, false}, {0x0112, 3, true, 4}});
    gw::PutGuns(m, 1, {{0x0104, 2, true, gw::kMaxLevel}});
    m.events[0] = {5, gw::EventKind::Cloud, 0x2A1, 4, {1200.5f, 150.0f, -845.25f}};
    m.events[1] = {6, gw::EventKind::Blast, 0, 0, {-400.0f, 10.0f, 77.0f}, 30, gw::BlastFrom::Bomblet};
    m.eventCount = 2;
    return m;
}

bool Goes(const gw::Message& m) {
    gw::Packet p{};
    return gw::Encode(kHost, m, p);
}

std::shared_ptr<const rm::Content> LoadContent() {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}

}  // namespace

TEST_CASE("online gun wire: the host's message goes across as it was sent", "[online_gun_wire]") {
    gw::Message empty;
    empty.epoch = 12;
    empty.sequence = 1;
    for (const gw::Message& sent : {Full(), empty}) {
        gw::Packet p{};
        REQUIRE(gw::Encode(kHost, sent, p));
        CHECK(p[0] == 15);
        CHECK(p[2] == gw::kProtocol);
        CHECK(p[3] == 0);
        CHECK(p[4] == 'R');
        CHECK(p[5] == 'M');
        CHECK(p[6] == 'W');
        CHECK(p[7] == '1');
        gw::Message got;
        REQUIRE(gw::Decode(kGuest, p, got));
        CHECK(got == sent);
        // Only the arena's other machine reads it: the host's own binding refuses it.
        CHECK_FALSE(gw::Decode(kHost, p, got));
        // Any stray byte, in an unused gun or event or past them, refuses it.
        for (const std::size_t at : {std::size_t{36}, std::size_t{79}, std::size_t{119}, std::size_t{239}}) {
            gw::Packet bad = p;
            bad[at] ^= 0x5A;
            CHECK_FALSE(gw::Decode(kGuest, bad, got));
        }
    }
    CHECK(gw::GunsOf(Full(), 0) == std::vector<gw::Gun>{{0x0100, 0, false}, {0x0112, 3, true, 4}});
    CHECK(gw::GunsOf(Full(), 1) == std::vector<gw::Gun>{{0x0104, 2, true, gw::kMaxLevel}});
    CHECK(gw::GunsOf(Full(), 2).empty());
}

TEST_CASE("online gun wire: what the message refuses", "[online_gun_wire]") {
    CHECK(Goes(Full()));
    gw::Message m = Full();
    m.epoch = 13;  // another arena's binding
    CHECK_FALSE(Goes(m));
    m = Full();
    m.sequence = 0;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.fromHost = false;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.guns[0][0].item = 0x0200;  // no gun
    CHECK_FALSE(Goes(m));
    m = Full();
    m.guns[1][0].element = gw::kElementKinds;  // no element
    CHECK_FALSE(Goes(m));
    m = Full();
    m.guns[0][5] = {0x0100, 1, false};  // past the count
    CHECK_FALSE(Goes(m));
    m = Full();
    m.guns[0][1].level = gw::kMaxLevel + 1;  // more than the flags byte carries
    CHECK_FALSE(Goes(m));
    m = Full();
    m.gunCount[0] = gw::kMaxGuns + 1;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[0].serial = 0;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[1].enemy = 5;  // a blast names no enemy
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[0].at[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[0].at[2] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[0].kind = gw::EventKind::None;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.eventCount = gw::kMaxEvents + 1;
    CHECK_FALSE(Goes(m));
    // A cloud carries no reach and nothing that set it off; a blast's source is one of the two.
    m = Full();
    m.events[0].reach = 5;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[0].from = gw::BlastFrom::Bomblet;
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[1].from = static_cast<gw::BlastFrom>(2);
    CHECK_FALSE(Goes(m));
    m = Full();
    m.events[1].reach = 255;  // 25.5 m: any byte is a reach
    m.events[1].from = gw::BlastFrom::Explosive;
    CHECK(Goes(m));
    // A packet whose evolved flag, event kind or blast source is no known value.
    gw::Packet p{};
    REQUIRE(gw::Encode(kHost, Full(), p));
    gw::Message got;
    // A gun's flags: bit 0 evolved, bits 1..7 its level (an element flamethrower's stream is as long as its level's reach on both
    // PCs, flame_streams.h); every byte is one.
    gw::Packet bad = p;
    CHECK(p[47] == ((4 << 1) | 1));  // the host's second gun: level 4, evolved
    bad[43] = 2;                     // the host's first gun: level 1, not evolved
    REQUIRE(gw::Decode(kGuest, bad, got));
    CHECK(got.guns[0][0].level == 1);
    CHECK_FALSE(got.guns[0][0].evolved);
    bad[43] = 0xFF;  // level 127, evolved
    REQUIRE(gw::Decode(kGuest, bad, got));
    CHECK(got.guns[0][0].level == gw::kMaxLevel);
    CHECK(got.guns[0][0].evolved);
    bad = p;
    bad[122] = 3;  // the first event's kind
    CHECK_FALSE(gw::Decode(kGuest, bad, got));
    bad = p;
    bad[147] = 2;  // the second event's (a blast's) source
    CHECK_FALSE(gw::Decode(kGuest, bad, got));
    bad = p;
    bad[126] = 7;  // the first event's (a cloud's) reach
    CHECK_FALSE(gw::Decode(kGuest, bad, got));
    // The blast's reach and source as they were sent.
    REQUIRE(gw::Decode(kGuest, p, got));
    CHECK(p[146] == 30);
    CHECK(p[147] == 1);
    CHECK(got.events[1].reach == 30);
    CHECK(got.events[1].from == gw::BlastFrom::Bomblet);
}

TEST_CASE("online gun wire: the guest keeps the host's newest message of the arena", "[online_gun_wire]") {
    gw::Inbox in;
    gw::Message m = Full();
    REQUIRE(in.Accept(m));
    CHECK(in.latest == m);
    gw::Message older = m;
    older.sequence = 6;
    older.gunCount[1] = 0;
    older.guns[1] = {};
    CHECK_FALSE(in.Accept(older));
    CHECK(in.latest == m);
    gw::Message newer = m;
    newer.sequence = 9;
    newer.eventCount = 0;
    newer.events = {};
    REQUIRE(in.Accept(newer));
    CHECK(in.latest == newer);
    gw::Message next = Full();
    next.epoch = 40;
    next.sequence = 1;  // a new arena counts again
    REQUIRE(in.Accept(next));
    CHECK(in.latest == next);
    gw::Message invalid = next;
    invalid.sequence = 2;
    invalid.guns[0][0].item = 0x0300;
    CHECK_FALSE(in.Accept(invalid));
    CHECK(in.latest == next);
}

TEST_CASE("online gun wire: each seat's element guns as the host's run holds them, each PC's own first", "[online_gun_wire]") {
    const auto content = LoadContent();
    std::vector<const rm::WeaponBaseDef*> guns;
    for (const rm::WeaponBaseDef& w : content->weapons())
        if (w.game_item >= 0x0100 && w.game_item <= 0x01FF) guns.push_back(&w);
    REQUIRE(guns.size() >= 3);
    std::vector<rm::WeaponInstance> weapons(3);
    weapons[0].base_id = guns[0]->id;
    weapons[0].elements = {rm::Element::Cryo};
    weapons[0].level = 4;  // its level goes with it (the flamethrower's stream's reach)
    weapons[1].base_id = guns[1]->id;  // no element: the game's look
    weapons[2].base_id = guns[2]->id;
    weapons[2].elements = {rm::Element::Toxic, rm::Element::Shock};  // an older gun's two: the first
    weapons[2].element_evolved = true;
    rm::WeaponInstance unknown;
    unknown.base_id = "no_such_gun";
    unknown.elements = {rm::Element::Incendiary};
    weapons.push_back(unknown);
    const auto seat = gw::SeatGuns(*content, weapons);
    REQUIRE(seat.size() == 2);
    CHECK(seat[0] == gw::Gun{static_cast<std::uint16_t>(guns[0]->game_item), static_cast<std::uint8_t>(rm::Element::Cryo), false, 4});
    CHECK(seat[1] == gw::Gun{static_cast<std::uint16_t>(guns[2]->game_item), static_cast<std::uint8_t>(rm::Element::Toxic), true, 1});
    // A level past what the flags byte carries goes as the most it does (an uncapped gun's).
    std::vector<rm::WeaponInstance> high(1, weapons[0]);
    high[0].level = 200;
    CHECK(gw::SeatGuns(*content, high).at(0).level == gw::kMaxLevel);
    // More than the message carries: the first ten, the rest counted.
    std::vector<rm::WeaponInstance> many(gw::kMaxGuns + 3, weapons[0]);
    int left = 0;
    CHECK(gw::SeatGuns(*content, many, &left).size() == gw::kMaxGuns);
    CHECK(left == 3);
    // Each PC paints its own player's first (a picture two guns share shows its own player's), then the partner's.
    const std::array<std::vector<gw::Gun>, 2> seats{std::vector<gw::Gun>{{0x0100, 0, false}}, std::vector<gw::Gun>{{0x0100, 2, true}, {0x0104, 1, false}}};
    CHECK(gw::LooksFor(0, seats) == std::vector<gw::Gun>{{0x0100, 0, false}, {0x0100, 2, true}, {0x0104, 1, false}});
    CHECK(gw::LooksFor(1, seats) == std::vector<gw::Gun>{{0x0100, 2, true}, {0x0104, 1, false}, {0x0100, 0, false}});
}

TEST_CASE("online gun wire: the host's blasts and clouds reach the guest's PC once, while fresh", "[online_gun_wire]") {
    gw::Events events;
    CHECK(events.Add(gw::EventKind::Cloud, 0x77, {1.0f, 2.0f, 3.0f}, 10.0, 40, gw::BlastFrom::Bomblet) == 1);
    CHECK(events.Add(gw::EventKind::Blast, 0x99, {4.0f, 5.0f, 6.0f}, 11.0, gw::ReachTenths(3.5), gw::BlastFrom::Bomblet) == 2);
    gw::Message m;
    m.epoch = 12;
    m.sequence = 1;
    events.Put(m, 11.5);
    REQUIRE(m.eventCount == 2);
    CHECK(m.events[0].serial == 1);
    CHECK(m.events[0].enemy == 0x77);
    CHECK(m.events[0].tenths == 15);
    CHECK(m.events[1].kind == gw::EventKind::Blast);
    CHECK(m.events[1].enemy == 0);  // a blast names none
    CHECK(m.events[1].tenths == 5);
    CHECK(m.events[0].reach == 0);  // a cloud keeps neither a reach nor a source
    CHECK(m.events[0].from == gw::BlastFrom::Explosive);
    CHECK(m.events[1].reach == 35);  // 3.5 m
    CHECK(m.events[1].from == gw::BlastFrom::Bomblet);
    CHECK(Goes(m));
    gw::Played played;
    const auto first = played.Fresh(m);
    REQUIRE(first.size() == 2);
    CHECK(first[0].serial == 1);
    CHECK(first[1].serial == 2);
    CHECK(played.Fresh(m).empty());  // the same message again: nothing twice
    // Past three seconds an event is no longer sent; a new one is.
    CHECK(events.Add(gw::EventKind::Blast, 0, {7.0f, 8.0f, 9.0f}, 13.6) == 3);
    events.Put(m, 13.6);
    REQUIRE(m.eventCount == 2);
    CHECK(m.events[0].serial == 2);
    CHECK(m.events[1].serial == 3);
    const auto second = played.Fresh(m);
    REQUIRE(second.size() == 1);
    CHECK(second[0].serial == 3);
    // An old one a guest hears late is not played (its tenths past kEventFresh never go; a forged one is dropped).
    gw::Message late = m;
    late.events[1].serial = 50;
    late.events[1].tenths = gw::kEventFresh + 1;
    CHECK(played.Fresh(late).empty());
    // The newest six only; the serial never 0.
    for (int i = 0; i < 10; ++i) events.Add(gw::EventKind::Blast, 0, {0.0f, 0.0f, 0.0f}, 14.0);
    events.Put(m, 14.0);
    CHECK(m.eventCount == gw::kMaxEvents);
    // Sent, the burst's rest goes in the next message (second read, 2026-12-28): all ten reach the guest, none twice.
    {
        gw::Events burst;
        for (int i = 0; i < 10; ++i) burst.Add(gw::EventKind::Blast, 0, {1.0f, 0.0f, 0.0f}, 20.0);
        gw::Played heard;
        std::vector<std::uint16_t> got;
        gw::Message one;
        one.epoch = 12;
        for (int n = 1; n <= 3; ++n) {
            one.sequence = static_cast<std::uint16_t>(n);
            burst.Put(one, 20.0 + 0.25 * n);
            CHECK(one.eventCount == gw::kMaxEvents);
            for (const auto& e : heard.Fresh(one)) got.push_back(e.serial);
            burst.Sent(one);
            if (n == 1) CHECK(burst.Unsent(20.25));
        }
        CHECK_FALSE(burst.Unsent(21.0));
        std::sort(got.begin(), got.end());
        CHECK(got == std::vector<std::uint16_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    }
    CHECK(gw::NextSerial(0xFFFF) == 1);
    CHECK(gw::NextSerial(0) == 1);
    // The reach in decimetres: rounded, none for none, at most 25.5 m.
    CHECK(gw::ReachTenths(0.0) == 0);
    CHECK(gw::ReachTenths(-2.0) == 0);
    CHECK(gw::ReachTenths(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(gw::ReachTenths(2.04) == 20);
    CHECK(gw::ReachTenths(4.0) == 40);
    CHECK(gw::ReachTenths(100.0) == 255);
}

TEST_CASE("online gun wire: each PC's pack guns as the lobby carries them", "[online_gun_wire][online_named]") {
    CHECK(gw::EncodePacks({}) == "P1:");
    CHECK(gw::EncodePacks({"matilda", "rev_handgun"}) == "P1:matilda,rev_handgun");
    CHECK(gw::EncodePacks({"Bad Id", "awp"}) == "P1:awp");
    CHECK(gw::DecodePacks("P1:") == rm::StringSet{});
    CHECK(gw::DecodePacks("P1:matilda,rev_handgun") == rm::StringSet{"matilda", "rev_handgun"});
    CHECK(gw::DecodePacks(gw::EncodePacks({"awp", "shorty", "sg09r"})) == rm::StringSet{"awp", "shorty", "sg09r"});
    CHECK_FALSE(gw::DecodePacks(""));                  // an older build: none
    CHECK_FALSE(gw::DecodePacks("matilda"));           // no word of ours
    CHECK_FALSE(gw::DecodePacks("P2:matilda"));        // a later word this build does not read
    CHECK_FALSE(gw::DecodePacks("P1:matilda,"));       // cut
    CHECK_FALSE(gw::DecodePacks("P1:,matilda"));
    CHECK_FALSE(gw::DecodePacks("P1:Matilda"));
    std::string many = "P1:";
    for (std::size_t i = 0; i <= gw::kMaxPacks; ++i) many += (i ? ",p" : "p") + std::to_string(i);
    CHECK_FALSE(gw::DecodePacks(many));
    // The host takes only the pack uniques its content knows: no plain named gun, no unknown id.
    const auto content = LoadContent();
    CHECK(gw::KnownPacks(*content, {"matilda", "red9", "no_such_gun", "laser_colt"}) == rm::StringSet{"laser_colt", "matilda"});
}
