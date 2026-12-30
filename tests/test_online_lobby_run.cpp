// The Online view (the workshop answered 2026-12-24): the run's settings in the Rogue lobby's strip and the guest's watch on
// them (a change settles, flashes and takes READY back), ABOVE YOUR HIGHEST, STARTING IN 5, the host's REMOVE, the partner's
// record, Quick Join by level, AGAIN TOGETHER's id, landing and card, and ONLINE CO-OP's doors (their boxes and the D-pad).
#include <array>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/doors_layout.h"
#include "../adapters/re5/src/intermission_layout.h"
#include "../adapters/re5/src/lobby_layout.h"
#include "../adapters/re5/src/online_lobby_browser.h"
#include "../adapters/re5/src/online_lobby_roster.h"
#include "../adapters/re5/src/online_lobby_run.h"
#include "../adapters/re5/src/online_rejoin.h"

using namespace rmre5;
namespace lr = rmre5::online_lobby_run;

namespace {

lr::Settings Run(int stage, int arenas, int ascension, bool unranked = false, int startAt = 1) {
    return lr::Settings{stage, arenas, ascension, unranked, startAt};
}

}  // namespace

TEST_CASE("An open trial keeps the four cards from the first invite and leaves holes in seat order", "[online][online_view]") {
    using online_sessions::lobby_roster::Describe;
    std::array<online_sessions::LobbySeat, 4> peers{};
    const auto alone = Describe(4, true, -1, false, {}, -1, peers);
    CHECK(alone.mine == 0);
    CHECK(alone.Players() == 1);
    CHECK(alone.present == 1u);
    CHECK(alone.ready == 0u);
    const auto pair = Describe(4, true, 0, true, {}, 2, peers);
    CHECK(pair.Players() == 2);
    CHECK(pair.ready == 3u);
    // P3 left. Their cached Steam claim must not fill the hole or move P4.
    peers[2].present = peers[2].ready = true;
    const auto sparse = Describe(4, true, 0, true, {11, 10}, 2, peers);
    CHECK(sparse.Players() == 3);
    CHECK_FALSE(sparse.Occupied(2));
    CHECK_FALSE(sparse.IsReady(2));
    CHECK(sparse.IsReady(3));
    const auto noSecond = Describe(4, true, 0, false, {5, 4}, 1, peers);
    CHECK_FALSE(noSecond.Occupied(1));
    CHECK(noSecond.IsReady(2));
}

TEST_CASE("Each guest sees their own seat and current READY independently of the host", "[online][online_view]") {
    using online_sessions::lobby_roster::Describe;
    std::array<online_sessions::LobbySeat, 4> members{};
    members[0].present = members[0].ready = true;
    for (int mine = 1; mine <= 3; ++mine) {
        const auto row = Describe(4, false, mine, false, {15, 14}, 2, members);
        CHECK(row.mine == mine);
        CHECK(row.Players() == 4);
        CHECK(row.IsReady(0));
        CHECK_FALSE(row.IsReady(mine));
        CHECK(row.ready == (15u ^ (1u << mine)));
    }
    members[0].ready = false;
    const auto joining = Describe(4, false, 3, true, {3, 0}, 2, members);
    CHECK(joining.present == 11u);
    CHECK(joining.ready == 8u);
    const auto trio = Describe(3, false, -1, false, {15, 14}, 2, members);
    CHECK(trio.mine == 1);
    CHECK(trio.Players() == 3);
    CHECK(trio.ready == 4u);
}

TEST_CASE("Group cards share one row without moving the strip or action bar", "[online][online_view]") {
    for (bool compact : {false, true}) for (int size = 0; size <= 2; ++size) {
        const auto panel = intermissionlayout::Make(compact, size, false);
        const auto pair = lobbylayout::Make(panel, 5, compact, 5);
        for (int n : {2, 3, 4}) {
            const auto layout = lobbylayout::Make(panel, 5, compact, 5, n);
            CHECK(layout.cards[0].left == pair.cards[0].left);
            CHECK(layout.cards[n - 1].right == pair.cards[1].right);
            CHECK(layout.bar.top == pair.bar.top);
            CHECK(layout.strip.bottom == pair.strip.bottom);
            for (int i = 0; i < n; ++i) {
                const auto& card = layout.cards[i];
                CHECK(card.top > layout.stripLine.bottom);
                CHECK(card.bottom < layout.bar.top);
                CHECK(card.Width() == Catch::Approx(layout.cards[0].Width()).margin(0.001));
                CHECK(card.Height() > 0);
                if (i) CHECK(card.left > layout.cards[i - 1].right);
            }
        }
    }
}

TEST_CASE("The guest's watch takes the first read as it is and a change only once it settles", "[online][online_view]") {
    lr::Watch w;
    CHECK_FALSE(w.See(Run(3, 8, 2), 10.0));  // the first read: shown, no change
    CHECK(w.shown == Run(3, 8, 2));
    CHECK_FALSE(w.See(Run(3, 8, 2), 10.5));
    // A different read waits kSettleSeconds before it counts.
    CHECK_FALSE(w.See(Run(3, 8, 5), 11.0));
    CHECK_FALSE(w.See(Run(3, 8, 5), 11.2));
    const auto change = w.See(Run(3, 8, 5), 11.0 + lr::kSettleSeconds);
    REQUIRE(change);
    CHECK(change->tile == lr::Tile::Ascension);
    CHECK(change->from.ascension == 2);
    CHECK(change->to.ascension == 5);
    CHECK(change->at == Catch::Approx(11.0 + lr::kSettleSeconds));
    CHECK(w.shown == Run(3, 8, 5));
    CHECK_FALSE(w.See(Run(3, 8, 5), 12.0));  // once
}

TEST_CASE("A read that flickers back before it settles is no change", "[online][online_view]") {
    lr::Watch w;
    w.See(Run(3, 8, 2), 0.0);
    // Ascension read once as missing (0), which Changed() would flag: it waits, and comes back before it settles.
    REQUIRE(lr::Changed(Run(3, 8, 2), Run(3, 8, 0)));
    CHECK_FALSE(w.See(Run(3, 8, 0), 1.0));
    CHECK_FALSE(w.See(Run(3, 8, 0), 1.0 + lr::kSettleSeconds * 0.5));
    CHECK_FALSE(w.See(Run(3, 8, 2), 1.3));  // back: the wait is over
    CHECK_FALSE(w.See(Run(3, 8, 2), 5.0));
    CHECK(w.shown == Run(3, 8, 2));
    // A different read that keeps changing restarts its wait.
    CHECK_FALSE(w.See(Run(3, 8, 3), 6.0));
    CHECK_FALSE(w.See(Run(3, 8, 4), 6.3));
    CHECK_FALSE(w.See(Run(3, 8, 4), 6.5));
    CHECK(w.See(Run(3, 8, 4), 6.3 + lr::kSettleSeconds));
}

TEST_CASE("A value known on one side only is no change; the first tile that differs is the one named", "[online][online_view]") {
    CHECK_FALSE(lr::Changed(Run(-1, 8, 0), Run(5, 8, 0)));  // the arena came in: no flash
    CHECK_FALSE(lr::Changed(Run(5, -1, 0), Run(5, 12, 0)));
    CHECK(lr::Changed(Run(5, 8, 0), Run(6, 8, 0)) == lr::Tile::Arena);
    CHECK(lr::Changed(Run(5, 8, 0), Run(5, 0, 0)) == lr::Tile::Length);  // ENDLESS
    CHECK(lr::Changed(Run(5, 8, 0, false), Run(5, 8, 0, true)) == lr::Tile::Ranking);
    CHECK(lr::Changed(Run(5, 8, 0, false, 1), Run(5, 8, 0, false, 4)) == lr::Tile::StartAt);
    CHECK(lr::Changed(Run(5, 8, 1), Run(6, 12, 3)) == lr::Tile::Arena);  // several at once: the strip's first
    // The settled read becomes the shown one even when only an unknown value came in (no flash for it).
    lr::Watch w;
    w.See(Run(-1, 8, 0), 0.0);
    w.See(Run(5, 8, 0), 1.0);
    CHECK_FALSE(w.See(Run(5, 8, 0), 2.0));
    CHECK(w.shown == Run(5, 8, 0));
}

TEST_CASE("READY goes back on a change only while it can", "[online][online_view]") {
    CHECK(lr::GuestUnreadies(true, false));
    CHECK_FALSE(lr::GuestUnreadies(false, false));
    CHECK_FALSE(lr::GuestUnreadies(true, true));  // RE5 is starting the arena
    CHECK(lr::FlashText("2", "5") == "CHANGED 2 \xC2\xBB 5");
}

TEST_CASE("ABOVE YOUR HIGHEST only when the host's level is over the guest's own", "[online][online_view]") {
    CHECK(lr::AboveHighest(5, 3) == "ABOVE YOUR HIGHEST (3)");
    CHECK(lr::AboveHighest(3, 3).empty());
    CHECK(lr::AboveHighest(2, 5).empty());
    CHECK(lr::AboveHighest(0, 0).empty());
    CHECK(lr::AboveHighest(1, 0) == "ABOVE YOUR HIGHEST (0)");
}

TEST_CASE("The strip's cursor goes round its tiles", "[online][online_view]") {
    CHECK(lr::StepTile(0, 4, 1) == 1);
    CHECK(lr::StepTile(3, 4, 1) == 0);
    CHECK(lr::StepTile(0, 4, -1) == 3);
    CHECK(lr::StepTile(9, 4, 1) == 0);  // past the end: from the last
    CHECK(lr::StepTile(0, 0, 1) == 0);
}

TEST_CASE("STARTING IN 5 counts down from 5 and holds the start while it does", "[online][online_view]") {
    CHECK(lr::CountdownLeft(-1.0, 3.0) == 0);
    CHECK_FALSE(lr::CountdownHolds(-1.0, 3.0));
    CHECK(lr::CountdownLeft(10.0, 10.0) == 5);
    CHECK(lr::CountdownLeft(10.0, 10.2) == 5);
    CHECK(lr::CountdownLeft(10.0, 11.0) == 4);
    CHECK(lr::CountdownLeft(10.0, 14.5) == 1);
    CHECK(lr::CountdownLeft(10.0, 15.0) == 0);
    CHECK(lr::CountdownHolds(10.0, 14.99));
    CHECK_FALSE(lr::CountdownHolds(10.0, 15.0));
    CHECK(lr::CountdownValue(3) == "3");
    CHECK(lr::CountdownValue(-2) == "0");
}

TEST_CASE("REMOVE names the guest by its Steam id; only that guest leaves", "[online][online_view]") {
    const std::uint64_t me = 76561198000000001ull;
    CHECK(lr::RemovedMe(lr::RemovedValue(me), me));
    CHECK_FALSE(lr::RemovedMe(lr::RemovedValue(me + 1), me));
    CHECK_FALSE(lr::RemovedMe("0", me));
    CHECK_FALSE(lr::RemovedMe("", me));
    CHECK_FALSE(lr::RemovedMe("7656x", me));
    CHECK_FALSE(lr::RemovedMe("99999999999999999999", me));  // past 64 bits
    CHECK_FALSE(lr::RemovedMe(lr::RemovedValue(me), 0));
}

TEST_CASE("The partner's record goes through the lobby's member data and back", "[online][online_view]") {
    const lr::Record r{7, 31, 12};
    CHECK(lr::RecordValue(r) == "7,31,12");
    CHECK(lr::ParseRecord(lr::RecordValue(r)) == r);
    CHECK(lr::RecordLine(r) == "HIGHEST ASC 7   RUNS 31   BEST ARENA 12");
    CHECK(lr::RecordLine(lr::Record{0, 2, 0}) == "HIGHEST ASC 0   RUNS 2");  // no best arena yet
    // Anything else is refused (nothing shown).
    CHECK_FALSE(lr::ParseRecord("").Known());
    CHECK_FALSE(lr::ParseRecord("7,31").Known());
    CHECK_FALSE(lr::ParseRecord("7,31,12,4").Known());
    CHECK_FALSE(lr::ParseRecord("7,-1,12").Known());
    CHECK_FALSE(lr::ParseRecord("100,1,1").Known());
    CHECK_FALSE(lr::ParseRecord("7,31,12 ").Known());
    CHECK(lr::RecordLine(lr::ParseRecord("junk")).empty());
}

TEST_CASE("Quick Join skips hosts above this player's highest Ascension", "[online][online_view][online_lobby]") {
    using namespace online_lobby;
    std::array<Row, kMaxRows> rows{};
    rows[0].ping = 20;
    rows[0].ascension = 6;
    rows[1].ping = 80;
    rows[1].ascension = 2;
    rows[2].ping = 40;
    rows[2].ascension = 0;
    CHECK(QuickJoinRow(rows, 3, false) == 0);      // no level given: the lowest ping, as before
    CHECK(QuickJoinRow(rows, 3, false, 2) == 2);   // the host at 6 is skipped
    CHECK(QuickJoinRow(rows, 3, false, 6) == 0);
    CHECK(QuickJoinRow(rows, 1, false, 2) == -1);  // the only host is above: nobody to join
    CHECK(AboveLevel(rows[0], 5));
    CHECK_FALSE(AboveLevel(rows[0], 6));
    CHECK_FALSE(AboveLevel(rows[0], -1));
}

TEST_CASE("AGAIN TOGETHER's lobby id is never the run's own rejoin id", "[online][online_view][online_rejoin]") {
    namespace rj = online_rejoin;
    CHECK(rj::AgainId(0) == 0);
    const std::uint64_t run = 0x0123456789ABCDEFull;
    CHECK(rj::AgainId(run) != run);
    CHECK(rj::AgainId(run) != 0);
    CHECK(rj::AgainId(rj::AgainId(run)) == run);
    CHECK(rj::AgainId(run) == rj::AgainId(run));  // both PCs work it out alone
    // An AGAIN TOGETHER lobby takes RB's invites; a saved run's rejoin lobby (the run's own id) does not.
    CHECK(rj::IsAgainId(rj::AgainId(run)));
    CHECK_FALSE(rj::IsAgainId(run));
    CHECK_FALSE(rj::IsAgainId(0));
}

TEST_CASE("AGAIN TOGETHER starts once ONLINE CO-OP is up, the run's host hosting", "[online][online_view][online_rejoin]") {
    namespace rj = online_rejoin;
    rj::Again a{true, 100.0, 77, true};
    rj::LandingView v;
    v.menuShown = true;
    v.entryIdle = true;
    v.flowAvailable = true;
    v.shownFor = 0.2;
    CHECK(rj::OnAgainLanding(a, v, 101.0) == rj::Landing::Wait);  // only just up
    v.shownFor = 2.0;
    CHECK(rj::OnAgainLanding(a, v, 101.0) == rj::Landing::Host);
    a.host = false;
    CHECK(rj::OnAgainLanding(a, v, 101.0) == rj::Landing::Search);
    CHECK(rj::OnAgainLanding(a, v, 100.0 + rj::kAgainWindowSeconds + 1.0) == rj::Landing::Forget);  // too late
    v.flowAvailable = false;
    CHECK(rj::OnAgainLanding(a, v, 101.0) == rj::Landing::Forget);
    v.flowAvailable = true;
    v.menuShown = false;
    CHECK(rj::OnAgainLanding(a, v, 101.0) == rj::Landing::Wait);
    CHECK(rj::OnAgainLanding(rj::Again{}, v, 101.0) == rj::Landing::Forget);  // nobody asked
    // Its card: the host's, and the partner's while it waits and once it found the lobby.
    rj::Card card;
    card.again = true;
    card.host = true;
    card.name = "GRINDIN";
    CHECK(rj::Title(card, false) == "AGAIN TOGETHER");
    CHECK(rj::HostingHelp(card).find("for GRINDIN alone") != std::string::npos);
    card.host = false;
    card.name = "SUPER HOT";
    CHECK(rj::Title(card, false) == "WAITING FOR SUPER HOT");
    CHECK(rj::Title(card, true) == "AGAIN WITH SUPER HOT");
    CHECK(rj::WaitingHelp(card).find("opens a lobby for the two of you") != std::string::npos);
}

TEST_CASE("The lobby's strip sits under the title line, its tiles across it", "[online][online_view]") {
    const auto panel = intermissionlayout::Make(false, 0, false);
    const auto plain = lobbylayout::Make(panel, 5, false);
    CHECK(plain.tiles.empty());
    const auto l = lobbylayout::Make(panel, 5, false, 4);
    REQUIRE(l.tiles.size() == 4);
    CHECK(l.strip.top >= l.banner.bottom);
    CHECK(l.stripLine.top >= l.strip.bottom);
    CHECK(l.cards[0].top > l.stripLine.bottom);
    CHECK(l.cards[0].bottom < l.bar.top);
    CHECK(l.bar.bottom == plain.bar.bottom);  // the action bar stays where it was
    CHECK(l.tiles[0].Width() > l.tiles[1].Width());  // ARENA the widest
    for (std::size_t i = 1; i < l.tiles.size(); ++i) CHECK(l.tiles[i].left > l.tiles[i - 1].right);
    CHECK(l.tiles.back().right == Catch::Approx(l.strip.right).margin(0.5));
    // The mouse: a tile, its arrows' fifths.
    const auto& t = l.tiles[2];
    const float mid = (t.top + t.bottom) * 0.5f;
    CHECK(lobbylayout::TileAt(l, (t.left + t.right) * 0.5f, mid) == 2);
    CHECK(lobbylayout::TileAt(l, t.left - 1.0f, l.cards[0].top + 5.0f) == -1);
    CHECK(lobbylayout::TileArrowAt(t, t.left + 2.0f) == -1);
    CHECK(lobbylayout::TileArrowAt(t, t.right - 2.0f) == 1);
    CHECK(lobbylayout::TileArrowAt(t, (t.left + t.right) * 0.5f) == 0);
    // Every MENU TEXT size and the split screen keep the cards a card's height.
    for (int size = 0; size <= 2; ++size) {
        for (const bool compact : {false, true}) {
            const auto s = lobbylayout::Make(intermissionlayout::Make(compact, size, false), 5, compact, 5);
            CHECK(s.cards[0].Height() > (compact ? 100.0f : 250.0f));
        }
    }
}

TEST_CASE("ONLINE CO-OP's doors: the banner, three big doors, two small, the test rows; the D-pad between them", "[online][online_view]") {
    namespace dl = doorslayout;
    const std::vector<std::string> keys = {"online:continue", "online:abandon", "online:quick", "online:browse", "online:host",
                                           "online:daily",    "online:invite",  "testbuild/online", "testbuild/tests", "online:back"};
    const auto panel = intermissionlayout::Make(false, 0, false);
    const auto l = dl::Make(panel, keys, false);
    REQUIRE(l.boxes.size() == keys.size());
    CHECK(l.kinds[0] == dl::Kind::Banner);
    CHECK(l.kinds[1] == dl::Kind::Abandon);
    CHECK(l.kinds[7] == dl::Kind::Extra);
    CHECK(l.kinds[9] == dl::Kind::Hidden);
    // Laid out top to bottom, inside the panel above its footer.
    CHECK(l.boxes[2].top > l.boxes[0].bottom);
    CHECK(l.boxes[5].top > l.boxes[2].bottom);
    CHECK(l.boxes[7].top > l.boxes[5].bottom);
    CHECK(l.boxes[7].bottom <= panel.footer.top);
    CHECK(l.boxes[1].top >= l.boxes[0].top);  // Y's ABANDON on the banner
    CHECK(l.boxes[1].bottom <= l.boxes[0].bottom);
    // The D-pad.
    CHECK(dl::Step(l, 0, 0, 1) == 3);   // the banner down: the big door under its middle (BROWSE HOSTS)
    CHECK(dl::Step(l, 2, 1, 0) == 3);
    CHECK(dl::Step(l, 4, 1, 0) == 4);   // HOST is the last: it stays
    CHECK(dl::Step(l, 2, -1, 0) == 2);
    CHECK(dl::Step(l, 2, 0, -1) == 0);  // up to the banner
    CHECK(dl::Step(l, 2, 0, 1) == 5);   // QUICK JOIN down: DAILY FOR TWO under it
    CHECK(dl::Step(l, 4, 0, 1) == 6);   // HOST down: A FRIEND'S INVITE
    CHECK(dl::Step(l, 6, 0, 1) == 8);   // to the test rows
    CHECK(dl::Step(l, 8, 0, 1) == 8);   // nothing under them
    CHECK(dl::Step(l, 9, 0, 1) == 0);   // from BACK (no door): the first door
    CHECK(dl::Step(l, 1, 1, 0) == 0);   // from Y's: the first door
    // The mouse: Y's button before the banner under it; BACK is nowhere.
    const auto& y = l.boxes[1];
    CHECK(dl::At(l, (y.left + y.right) * 0.5f, (y.top + y.bottom) * 0.5f) == 1);
    CHECK(dl::At(l, l.boxes[0].left + 40.0f, l.boxes[0].top + 10.0f) == 0);
    CHECK(dl::At(l, (l.boxes[4].left + l.boxes[4].right) * 0.5f, l.boxes[4].top + 5.0f) == 4);
    CHECK(dl::At(l, 2.0f, 2.0f) == -1);
    // No saved run, no test rows: the big doors at the top.
    const auto plain = dl::Make(panel, {"online:quick", "online:browse", "online:host", "online:daily", "online:invite", "online:back"}, false);
    CHECK(plain.boxes[0].top == Catch::Approx(panel.list.top));
    CHECK(dl::Step(plain, 0, 0, -1) == 0);
    CHECK(dl::Step(plain, 1, 0, 1) == 3);  // BROWSE HOSTS down: both small doors as near, the left one (DAILY FOR TWO)
    CHECK(dl::Step(plain, 0, 0, 1) == 3);  // QUICK JOIN down: DAILY FOR TWO, nearer
    CHECK(dl::Step(plain, 2, 0, 1) == 4);  // HOST down: A FRIEND'S INVITE, nearer
    // Every MENU TEXT size fits above the footer.
    for (int size = 0; size <= 2; ++size) {
        const auto p = intermissionlayout::Make(false, size, false);
        const auto s = dl::Make(p, keys, false);
        CHECK(s.boxes[8].bottom <= p.footer.top);
        CHECK(s.boxes[2].Height() > 150.0f);
    }
    // LEADERBOARDS (the Online leaderboards workshop's quick pick, 2026-12-24): a third small door, between DAILY FOR TWO and
    // A FRIEND'S INVITE; BROWSE HOSTS down lands on it.
    CHECK(dl::KindOf("online:boards") == dl::Kind::Small);
    const auto three = dl::Make(panel, {"online:quick", "online:browse", "online:host", "online:daily", "online:boards", "online:invite", "online:back"}, false);
    CHECK(three.boxes[4].top == Catch::Approx(three.boxes[3].top));
    CHECK(three.boxes[4].left > three.boxes[3].right);
    CHECK(three.boxes[5].left > three.boxes[4].right);
    CHECK(three.boxes[5].right <= panel.help.right + 0.5f);
    CHECK(dl::Step(three, 1, 0, 1) == 4);
    CHECK(dl::Step(three, 3, 1, 0) == 4);
    CHECK(dl::Step(three, 4, 0, -1) == 1);
}

TEST_CASE("A host's row name is told by its shape only: bytes, those outside printable ASCII, whole UTF-8 or not",
          "[online][online_lobby]") {
    using online_lobby::NameShape;
    using online_lobby::ShapeOf;
    // Plain ASCII: nothing outside.
    CHECK(ShapeOf("Doro") == NameShape{4, 0, true});
    CHECK(ShapeOf("") == NameShape{0, 0, true});
    // Four Hebrew letters: all outside, whole UTF-8.
    CHECK(ShapeOf("\xD7\x9E\xD7\x99\xD7\xA7\xD7\x99") == NameShape{8, 8, true});
    // Mixed, with a three-byte and a four-byte character.
    CHECK(ShapeOf("A\xE2\x98\x85" "B\xF0\x9F\x98\x80") == NameShape{9, 7, true});
    // Cut in the middle of a character (a fixed-size row), a stray continuation byte, a Latin-1 byte, an overlong lead.
    CHECK(ShapeOf("ab\xD7") == NameShape{3, 1, false});
    CHECK(ShapeOf("a\x80" "b") == NameShape{3, 1, false});
    CHECK(ShapeOf("caf\xE9") == NameShape{4, 1, false});
    CHECK(ShapeOf("\xC0\xAF") == NameShape{2, 2, false});
    // A lead followed by ASCII instead of its continuation.
    CHECK(ShapeOf("\xD7" "a") == NameShape{2, 1, false});
    // A control character counts as outside but is still valid UTF-8.
    CHECK(ShapeOf("a\tb") == NameShape{3, 1, true});
    // The second byte's narrower ranges (RFC 3629): the first and last characters of each are whole...
    CHECK(ShapeOf("\xE0\xA0\x80") == NameShape{3, 3, true});      // U+0800
    CHECK(ShapeOf("\xED\x9F\xBF") == NameShape{3, 3, true});      // U+D7FF
    CHECK(ShapeOf("\xF0\x90\x80\x80") == NameShape{4, 4, true});  // U+10000
    CHECK(ShapeOf("\xF4\x8F\xBF\xBF") == NameShape{4, 4, true});  // U+10FFFF
    // ...and past them not: an overlong three-byte form, an emoji as two UTF-16 halves (CESU-8), an overlong four-byte
    // form, past U+10FFFF.
    CHECK(ShapeOf("\xE0\x80\x80") == NameShape{3, 3, false});
    CHECK(ShapeOf("\xED\xA0\xBD\xED\xB8\x80") == NameShape{6, 6, false});
    CHECK(ShapeOf("\xF0\x8F\xBF\xBF") == NameShape{4, 4, false});
    CHECK(ShapeOf("\xF4\x90\x80\x80") == NameShape{4, 4, false});
}
