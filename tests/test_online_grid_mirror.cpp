// What your partner sees of you (desk online-2, the Online: Next Moves workshop's o-looks, 2026-12-20: "Your partner's copy of
// you carrying your real guns, not your costume's own, and your gun looks on their screen when they have the pack").
// online_grid_mirror.h: each PC sends its own grid through the game's co-op message 0x11, and the partner's game writes it into
// its copy of that player (modelled here by ApplyNative, the receiving side 0x0078BC90); online_gun_looks.h and the heartbeat's
// named-guns block: which seat holds which named gun, for both PCs to dress them.
#include <catch_amalgamated.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_grid_mirror.h"
#include "../adapters/re5/src/online_gun_looks.h"
#include "rm/content.h"
#include "test_support.h"

namespace gm = rmre5::online_grid_mirror;
namespace gl = rmre5::online_gun_looks;
namespace aw = rmre5::netprobe::arena_wire;

namespace {

gm::Cell Gun(std::uint16_t item, std::int16_t rounds, std::uint8_t firepower = 0, std::uint8_t state = 0) {
    gm::Cell c;
    c.item = item;
    c.count = rounds;
    c.state = state;
    c.levels = {firepower, 0, 2, 10, 0, 5, 0, 0, 0};
    return c;
}

// Chris (BSAA)'s own Mercenaries grid, as the costume's table makes his copy on the partner's PC.
gm::Grid CostumeGrid() {
    gm::Grid g{};
    g[0] = Gun(0x0102, 10);   // M92F
    g[1] = Gun(0x0103, 50);   // its rounds
    g[2] = Gun(0x0106, 2);    // hand grenades
    return g;
}

// The run's grid: a magnum in the hands, the handgun upgraded, a shotgun.
gm::Grid RunGrid() {
    gm::Grid g{};
    g[0] = Gun(0x0102, 15, 3);
    g[1] = Gun(0x0103, 50);
    g[3] = Gun(0x0111, 6, 1, 1);  // in the hands
    g[4] = Gun(0x010B, 7, 2);
    g[5] = Gun(0x0209, 12);
    return g;
}

bool SameThings(const gm::Grid& a, const gm::Grid& b) {
    for (std::size_t c = 0; c < a.size(); ++c) {
        if (!gm::SameThing(a[c], b[c])) return false;
    }
    return true;
}

// The two PCs over `seconds` at 20 ticks a second: the sender's Due/Sent, each message through the partner's game unless
// `lost` says it went missing (its index among all messages sent).
template <class Lost>
void Play(gm::Sender& sender, const gm::Grid& own, gm::Grid& copy, double from, double seconds, int gen, Lost lost, int& messages) {
    for (double t = from; t < from + seconds; t += 0.05) {
        for (const int c : sender.Due(gen, own, t)) {
            sender.Sent(c, own[static_cast<std::size_t>(c)]);
            if (!lost(messages++)) gm::ApplyNative(copy, c, own[static_cast<std::size_t>(c)]);
        }
    }
}

const rm::Content& Shipped() {
    static const rm::ContentLoadResult loaded = [] {
        std::vector<std::string> errors;
        const rm::ContentSources src = rm::ReadContentSources(rm::test::ConfigDir(), &errors);
        REQUIRE(errors.empty());
        return rm::Content::LoadFromStrings(src);
    }();
    REQUIRE(loaded.ok());
    return *loaded.content;
}

rm::WeaponInstance Weapon(std::string base, std::string named = {}) {
    rm::WeaponInstance w;
    w.instance_id = base + "-" + named;
    w.base_id = std::move(base);
    w.named_id = std::move(named);
    return w;
}

}  // namespace

TEST_CASE("o-looks: your grid goes to the partner's copy a little after the arena begins, all of it", "[online][online-grid-mirror]") {
    gm::Sender s;
    const gm::Grid own = RunGrid();
    CHECK(s.Due(1, own, 100.0).empty());   // the arena's first look: the partner's copy may not stand yet
    CHECK(s.Due(1, own, 101.9).empty());
    const auto first = s.Due(1, own, 102.0);
    CHECK(first == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8});  // the whole grid, the empty cells too (they clear the copy's)
    for (const int c : first) s.Sent(c, own[static_cast<std::size_t>(c)]);
    CHECK(s.Due(1, own, 103.0).empty());   // nothing changed
    CHECK(s.Due(1, own, 106.0).size() == 9);  // again at 6 s and 12 s (the partner's copy may stand later than ours)
    CHECK(s.Due(1, own, 111.9).empty());
    CHECK(s.Due(1, own, 112.0).size() == 9);
    CHECK(s.Due(1, own, 121.9).empty());   // then every ten seconds
    CHECK(s.Due(1, own, 122.0).size() == 9);
    CHECK(s.passes == 4);
    // A new arena (a new match's stage) starts over.
    CHECK(s.Due(2, own, 130.0).empty());
    CHECK(s.Due(2, own, 132.0).size() == 9);
    CHECK(s.passes == 1);
}

TEST_CASE("o-looks: another gun in a cell goes at once, a count alone waits for the pass", "[online][online-grid-mirror]") {
    gm::Sender s;
    gm::Grid own = RunGrid();
    CHECK(s.Due(1, own, 0.0).empty());  // the arena begins
    for (const int c : s.Due(1, own, 2.0)) s.Sent(c, own[static_cast<std::size_t>(c)]);
    REQUIRE(s.passes == 1);
    // Shots and pickups: counts change, nothing is due.
    own[3].count = 2;
    own[1].count = 31;
    own[3].state = 2;  // the hands moved on: the game's stream carries that
    CHECK(s.Due(1, own, 3.0).empty());
    // A gun bought into cell 6 (a crate's rifle, a reward): sent once it has stood a quarter second, once.
    own[6] = Gun(0x0116, 5, 0);
    CHECK(s.Due(1, own, 3.10).empty());
    CHECK(s.Due(1, own, 3.30).empty());
    CHECK(s.Due(1, own, 3.35) == std::vector<int>{6});
    s.Sent(6, own[6]);
    CHECK(s.Due(1, own, 3.40).empty());
    // A refined gun: same item, new levels; the partner's game keeps a standing record's own, so nothing goes before the pass.
    own[4].levels[0] = 4;
    CHECK(s.Due(1, own, 4.0).empty());
    CHECK(s.Due(1, own, 4.3).empty());
    // A gun sold from a cell: the empty cell goes (the partner's copy loses it).
    own[0] = gm::Cell{};
    (void)s.Due(1, own, 5.0);
    CHECK(s.Due(1, own, 5.3) == std::vector<int>{0});
    // Changed back before it went: nothing to send.
    gm::Sender t;
    gm::Grid back = RunGrid();
    (void)t.Due(1, back, 0.0);
    for (const int c : t.Due(1, back, 2.0)) t.Sent(c, back[static_cast<std::size_t>(c)]);
    const gm::Cell was = back[5];
    back[5] = Gun(0x0115, 1);
    CHECK(t.Due(1, back, 2.5).empty());
    back[5] = was;
    CHECK(t.Due(1, back, 2.9).empty());
}

TEST_CASE("o-looks: the partner's game writes a cell the way 0x0078BC90 does", "[online][online-grid-mirror]") {
    gm::Grid copy = CostumeGrid();
    gm::Cell m = Gun(0x0102, 3, 9, 1);
    gm::ApplyNative(copy, 0, m);  // the same item: its count and state only (the record and its gun stay)
    CHECK(copy[0].count == 3);
    CHECK(copy[0].state == 1);
    CHECK(copy[0].levels[0] == 0);
    gm::ApplyNative(copy, 2, Gun(0x0111, 6, 1));  // another item: the record made anew with the sender's levels
    CHECK(copy[2] == Gun(0x0111, 6, 1));
    gm::ApplyNative(copy, 1, gm::Cell{});  // no item: the cell cleared
    CHECK(copy[1] == gm::Cell{});
    gm::ApplyNative(copy, 9, Gun(0x0111, 6));  // past the grid: nothing
    gm::ApplyNative(copy, -1, Gun(0x0111, 6));
    CHECK(copy[0].item == 0x0102);
}

TEST_CASE("o-looks: both PCs: the partner's copy of you ends up holding your guns, a lost message made up by the next pass",
          "[online][online-grid-mirror]") {
    const gm::Grid own = RunGrid();
    SECTION("every message arrives: the first pass does it") {
        gm::Sender s;
        gm::Grid copy = CostumeGrid();
        int messages = 0;
        Play(s, own, copy, 0.0, 2.5, 1, [](int) { return false; }, messages);
        CHECK(messages == 9);
        CHECK(SameThings(copy, own));
        CHECK(copy[3] == own[3]);        // the magnum, made anew with its levels
        CHECK(copy[0].levels[0] == 0);   // the M92F's record kept (the same item): its levels stay the costume's
        CHECK(copy[0].count == 15);
    }
    SECTION("the partner's copy not standing for the first two passes, then one message in four lost") {
        gm::Sender s;
        gm::Grid copy = CostumeGrid();
        int messages = 0;
        Play(s, own, copy, 0.0, 7.0, 1, [](int) { return true; }, messages);  // 2 s and 6 s: nobody there
        CHECK(messages == 18);
        CHECK_FALSE(SameThings(copy, own));
        Play(s, own, copy, 7.0, 6.0, 1, [](int i) { return i % 4 == 0; }, messages);  // the pass at 12 s: two cells lost
        CHECK_FALSE(SameThings(copy, own));
        Play(s, own, copy, 13.0, 10.0, 1, [](int i) { return i % 4 == 0; }, messages);  // the one at 22 s brings them
        CHECK(SameThings(copy, own));
    }
    SECTION("a gun bought mid-arena reaches the copy without waiting for the pass") {
        gm::Sender s;
        gm::Grid copy = CostumeGrid();
        gm::Grid now = own;
        int messages = 0;
        Play(s, now, copy, 0.0, 3.0, 1, [](int) { return false; }, messages);
        now[7] = Gun(0x0116, 5);
        const int before = messages;
        Play(s, now, copy, 3.0, 0.5, 1, [](int) { return false; }, messages);
        CHECK(messages == before + 1);
        CHECK(copy[7].item == 0x0116);
        CHECK(SameThings(copy, now));
    }
}

TEST_CASE("o-looks: the partner's copy: a new gun in its hands' cell goes to its hands, a back gun made anew is forgotten",
          "[online][online-grid-mirror]") {
    gm::CopyWatch w;
    gm::CopyView v;
    v.records = {{0x1000, 0x0102}, {0x1030, 0x0103}, {0x1060, 0x0115}};
    v.handsCell = 0;
    v.handsRecord = 0x1000;
    v.backCache = 0x1060;  // the gatling on its back
    CHECK(w.Observe(1, v) == gm::CopyActions{});  // the first look only learns
    CHECK(w.Observe(1, v) == gm::CopyActions{});
    // The partner's PC sent a magnum into cell 0, the one in the hands: the record made anew.
    auto now = v;
    now.records.erase(0x1000);
    now.records[0x1090] = 0x0111;
    now.handsRecord = 0x1090;
    CHECK(w.Observe(1, now).equipAgain);
    CHECK_FALSE(w.Observe(1, now).equipAgain);  // once
    // The hands moved to another cell (the game's stream does that itself): nothing.
    auto moved = now;
    moved.handsCell = 1;
    moved.handsRecord = 0x1030;
    CHECK(w.Observe(1, moved) == gm::CopyActions{});
    // The gatling's cell made anew as a rifle in the same place: the cache forgotten, once.
    auto again = moved;
    again.records[0x1060] = 0x0116;
    const auto a = w.Observe(1, again);
    CHECK(a.clearBackCache);
    CHECK_FALSE(a.equipAgain);
    again.backCache = 0;
    CHECK(w.Observe(1, again) == gm::CopyActions{});
    // A cache naming a record that is gone.
    auto gone = again;
    gone.backCache = 0x2000;
    CHECK(w.Observe(1, gone).clearBackCache);
    // The hands' cell empty, then a gun made there: to the hands.
    gm::CopyWatch e;
    gm::CopyView empty;
    empty.handsCell = 4;
    (void)e.Observe(7, empty);
    auto made = empty;
    made.records[0x1200] = 0x010B;
    made.handsRecord = 0x1200;
    CHECK(e.Observe(7, made).equipAgain);
    // A new match starts over (no action on its first look).
    CHECK(e.Observe(8, now) == gm::CopyActions{});
}

TEST_CASE("o-looks: each seat's named guns as a mask, and back to the guns and their base items", "[online][online-gun-looks]") {
    const rm::Content& content = Shipped();
    const auto& named = content.named_weapons();
    REQUIRE(named.size() >= 8);
    REQUIRE(named.size() <= gl::kMaxNamed);  // the mask has a bit for each
    const rm::NamedWeaponDef* red9 = content.FindNamedWeapon("red9");
    const rm::NamedWeaponDef* longshot = content.FindNamedWeapon("longshot");
    REQUIRE(red9 != nullptr);
    REQUIRE(longshot != nullptr);
    const std::vector<rm::WeaponInstance> host{Weapon(red9->base, "red9"), Weapon("ithaca_m37")};
    const std::vector<rm::WeaponInstance> guest{Weapon(longshot->base, "longshot")};
    int left = 0;
    const std::uint32_t hostMask = gl::Mask(content, host, &left);
    const std::uint32_t guestMask = gl::Mask(content, guest, &left);
    CHECK(left == 0);
    CHECK(hostMask == 1u << (red9 - named.data()));
    CHECK(guestMask == 1u << (longshot - named.data()));
    CHECK(gl::Mask(content, {Weapon("m92f")}) == 0);
    const auto held = gl::HeldOf(content, hostMask);
    REQUIRE(held.size() == 1);
    CHECK(held[0].named == red9);
    CHECK(static_cast<std::int64_t>(held[0].item) == content.FindWeapon(red9->base)->game_item);
    CHECK(gl::Names(content, hostMask | guestMask) == "red9, longshot");
    CHECK(gl::Names(content, 0) == "none");
    // A bit past the list names nothing; a named gun the list does not have is counted as left out.
    CHECK(gl::HeldOf(content, 1u << 31).empty());
    CHECK(gl::Mask(content, {Weapon("m92f", "no-such-gun")}, &left) == 0);
    CHECK(left == 1);
}

TEST_CASE("o-looks: both PCs: the heartbeat carries each seat's named guns to the guest", "[online][online-gun-looks]") {
    const rm::Content& content = Shipped();
    const rm::NamedWeaponDef* red9 = content.FindNamedWeapon("red9");
    const rm::NamedWeaponDef* thunderclap = content.FindNamedWeapon("thunderclap");
    REQUIRE(red9 != nullptr);
    REQUIRE(thunderclap != nullptr);
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 3;
    m.snapshot.epoch = 77;
    m.snapshot.target = 30;
    m.snapshot.remaining = 12;
    auto& hud = m.snapshot.hud.emplace();
    hud.named = {gl::Mask(content, {Weapon(red9->base, "red9")}), gl::Mask(content, {Weapon(thunderclap->base, "thunderclap")})};
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(aw::kPacketSize == 472);
    CHECK(aw::kGunsAt == 464);
    aw::Message got;
    REQUIRE(aw::Decode(packet.data(), packet.size(), got));
    REQUIRE(got.snapshot.hud);
    CHECK(got.snapshot.hud->named == hud.named);
    // The guest's view: its own seat (1) holds the Thunderclap, the host's the Red9, each on its base gun's record.
    const auto mine = gl::HeldOf(content, got.snapshot.hud->named[1]);
    const auto theirs = gl::HeldOf(content, got.snapshot.hud->named[0]);
    REQUIRE(mine.size() == 1);
    REQUIRE(theirs.size() == 1);
    CHECK(mine[0].named == thunderclap);
    CHECK(theirs[0].named == red9);
    // None held: the block is zero, and the packet reads as before.
    hud.named = {};
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kGunsAt; i < aw::kGunsAt + aw::kGunsSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), got));
    CHECK(got.snapshot.hud->named == std::array<std::uint32_t, 2>{});
    // A packet with no HUD (an arena not running) carries none: a stray byte there is refused.
    m.snapshot.hud.reset();
    REQUIRE(aw::Encode(m, packet));
    packet[aw::kGunsAt + 2] = 1;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), got));
}
