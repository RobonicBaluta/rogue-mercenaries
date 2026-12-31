// Bonus Time's hourglasses in online co-op (the user's Hourglasses online answers, 2026-12-17;
// adapters/re5/src/online_bonus.h): the two messages and what they refuse, and both PCs of a match played through them: who
// was first, the card that waits, the answer told once however often it is asked, a taunt counted once, a guest's kill by its
// own gun and a grenade's, what both screens show and what a missed card does to the next arena.
#include <cstring>
#include <deque>
#include <limits>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/ground_item.h"
#include "../adapters/re5/src/online_bonus.h"
#include "../adapters/re5/src/online_run_session.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;
namespace bonus = rmre5::online_bonus;
using bonus::Outcome;

namespace {

const bonus::Binding kHost{4, 9, 345, 678, 12}, kGuest{9, 4, 678, 345, 12};

bonus::State SomeState() {
    bonus::State s;
    s.epoch = 12;
    s.revision = 3;
    s.acknowledged = 1;
    s.outcome = Outcome::Waits;
    s.next = 2;
    s.nextOwner = 1;
    s.siteCount = 2;
    s.sites[0] = {{100.0f, 5.0f, -250.0f}, true, true};
    s.sites[1] = {{-4000.0f, 12.5f, 90.0f}, false, false};
    s.card = {2, bonus::CardPhase::Open, 1, 3, 1, 4, 2, 400, 255, 0};
    return s;
}

json Card(const char* id, const char* kind, int count, double seconds = 40, const char* ask = "{n} kills") {
    return {{"id", id}, {"name", id}, {"kind", kind}, {"ask", ask}, {"count", count}, {"seconds", seconds}};
}
std::shared_ptr<const Content> With(const json& list, double pair_share = 0.0) {
    ContentSources src = test::EditFixture([](json&, json&, json&, json&, json& economy) {
        economy["coop"]["max_players"] = 4;
    });
    src.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,
        "points":[[1000,0,0],[0,0,1000]],"roster":[{"class":"uEm10","weight":1}]}]})";
    src.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", list},
                        {"bonus_time", {{"enabled", true}, {"game_item", "0x0608"}, {"par_share", 0.1}, {"naira_chest_mult", 2.0},
                                        {"reward_tier_up", 1.0}, {"miss_enemy_mult", 1.15}, {"campaign_per_arena", 2}, {"online_per_arena", 3},
                                        {"boss_per_arena", 1}, {"pair_share", pair_share}, {"step_seconds", 3}, {"high_five_meters", 5},
                                        {"high_five_seconds", 3}, {"next_delay", 2.5}}}}
                       .dump();
    return test::Load(src);
}

/// Both PCs of a match in one arena: the host's run and its side, the guest's side, and a wire that can lose messages.
struct Match {
    std::shared_ptr<const Content> content;
    rmre5::online_run::HostSession session;
    bonus::HostSide host;
    bonus::GuestSide guest;
    bonus::GuestTaunts taunts;
    bonus::Inbox fromHost, fromGuest;
    bonus::State heard{};
    double heardAt = 0.0;
    std::optional<Outcome> told;  // the host's answer as the guest read it, the last one
    int answers = 0;              // how many it read
    bool losesReports = false, losesStates = false;
    double now = 1.0;
    std::deque<std::uint64_t> enemies;

    explicit Match(std::shared_ptr<const Content> c, int players = 2) : content(std::move(c)), session(content, {}, Capabilities::All()) {
        if (players > 2) REQUIRE(session.SetOwnWallets(true).ok());
        using rmre5::online_run::Player;
        const std::vector<Player> guests(static_cast<std::size_t>(players - 1), Player{"beta", ""});
        REQUIRE(session.StartGroup({"alpha", ""}, guests, 42, 0, now).ok());
        host.Begin(kHost.epoch);
        guest.Begin(kHost.epoch);
    }
    const ArenaMetrics& arena() const { return session.controller()->state().arenas.back(); }

    MissionContext Facts() const { return {}; }
    Outcome HostTakes(const bonus::Position& at) {
        Outcome out = Outcome::Over;
        session.WithSeatRun(0, [&](RunController& run) { out = host.PickUp(run, at, Facts(), now); });
        return out;
    }
    /// One tick of both PCs at `t`, as online_arena_bonus.inc runs them.
    void Tick(double t) {
        now = t;
        if (const auto report = guest.Next(now); report && !losesReports) {
            bonus::Packet p{};
            bonus::Report got;
            REQUIRE(bonus::Encode(kGuest, *report, p));
            REQUIRE(bonus::Decode(kHost, p, got));
            REQUIRE(got == *report);
            REQUIRE(fromGuest.Accept(got));
        }
        if (const auto& r = fromGuest.report; r && host.Waiting(*r)) {
            Outcome out = Outcome::Over;
            const bool ran = session.WithSeatRun(1, [&](RunController& run) { out = host.PickUp(run, r->at, Facts(), now); });
            if (!ran && !host.Claim(r->at)) out = Outcome::Taken;
            host.Answered(*r, out);
        }
        if (const auto& r = fromGuest.report; r && taunts.Told(r->taunts, now)) GuestTaunts();
        session.WithSeatRun(0, [&](RunController& run) { run.BonusTick(now, {}); });
        if (session.active()) host.Read(*session.controller(), content->missions(), now);
        if (losesStates) {
            (void)host.Next();
            return;
        }
        bonus::Packet p{};
        bonus::State got;
        REQUIRE(bonus::Encode(kHost, host.Next(), p));
        REQUIRE(bonus::Decode(kGuest, p, got));
        REQUIRE(got == host.state());
        REQUIRE(fromHost.Accept(got));
        heardAt = bonus::HeardAt(heard, heardAt, got, now);
        heard = got;
        if (const auto out = guest.Heard(heard)) {
            told = out;
            ++answers;
        }
    }
    void GuestTaunts() {
        session.WithSeatRun(1, [&](RunController& run) { run.NoteTaunt(now, -1.0, 2.0); });
    }
    std::uint64_t Enemy() {
        const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
        for (double t = now; enemies.empty() && t < now + 120.0; t += 1.0) {
            for (const auto& spawn : session.Tick(t, spots)) {
                REQUIRE(session.Spawned(spawn.ticket));
                enemies.push_back(spawn.ticket);
            }
        }
        REQUIRE_FALSE(enemies.empty());
        const auto ticket = enemies.front();
        enemies.pop_front();
        return ticket;
    }
    KillOutcome Kill(int seat, KillEvent kill = {}) {
        kill.now = now;
        kill.target_hp_max = 600.0;
        kill.by_player = kill.grant_seat_effects = seat >= 0;
        const auto out = session.Killed(Enemy(), seat, kill);
        REQUIRE(out.counted);
        return out;
    }
    std::optional<RunController::MissionView> GuestSees() const { return bonus::ViewOf(heard, content->missions(), heardAt, now); }
};

/// A unit in memory as the game lays a ground item out (ground_item.h): its place at +0x30, its ground part at +0x1A80, which
/// is what the game's item lookup answers. A player's place is at +0x30 too.
struct FakeUnit {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x1B50, 0);
    [[nodiscard]] std::uintptr_t unit() const { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
    [[nodiscard]] std::uintptr_t part() const { return unit() + rmre5::ground_item::kPart; }
    template <class T>
    void Put(std::size_t offset, T v) { std::memcpy(bytes.data() + offset, &v, sizeof v); }
    void At(const bonus::Position& p, std::size_t offset = rmre5::ground_item::kPlace) {
        for (std::size_t k = 0; k < 3; ++k) Put(offset + k * 4, p[k]);
    }
};
/// Reads the fakes' memory as the hook's SafeRead does: false outside them.
auto Reader(std::vector<const FakeUnit*> units) {
    return [units = std::move(units)](std::uintptr_t a, auto& v) {
        for (const FakeUnit* u : units) {
            if (a >= u->unit() && a + sizeof v <= u->unit() + u->bytes.size()) {
                std::memcpy(&v, u->bytes.data() + (a - u->unit()), sizeof v);
                return true;
            }
        }
        return false;
    };
}

}  // namespace

TEST_CASE("the hourglass label compares real seats on every screen", "[online][online_bonus]") {
    const auto content = With(json::array({Card("m_a", "kills", 2)}));
    for (std::uint8_t owner = 0; owner < 4; ++owner) {
        auto sent = SomeState();
        sent.card.mission = 1;
        sent.card.owner = owner;
        sent.next = sent.nextOwner = 0;
        bonus::Packet packet{};
        REQUIRE(bonus::Encode(kHost, sent, packet));
        bonus::State received;
        REQUIRE(bonus::Decode(kGuest, packet, received));
        for (int viewer = 0; viewer < 4; ++viewer) {
            const auto card = bonus::ViewOf(viewer ? received : sent, content->missions(), 1.0, 1.0);
            REQUIRE(card);
            const std::string title = bonus::CardTitle(card->owner, viewer);
            CHECK(title == (owner == viewer ? "BONUS TIME   YOURS" : "BONUS TIME   YOUR PARTNER'S"));
        }
    }
}

TEST_CASE("online hourglasses: both messages cross the wire whole and nothing else is taken", "[online][online_bonus]") {
    const bonus::State state = SomeState();
    bonus::Packet packet{};
    REQUIRE(bonus::Encode(kHost, state, packet));
    bonus::State gotState;
    REQUIRE(bonus::Decode(kGuest, packet, gotState));
    CHECK(gotState == state);
    bonus::Report nobody;
    CHECK_FALSE(bonus::Decode(kGuest, packet, nobody));  // the host's is no guest's
    CHECK_FALSE(bonus::Decode(kHost, packet, gotState));  // nor its own
    auto other = kGuest;
    ++other.epoch;
    CHECK_FALSE(bonus::Decode(other, packet, gotState));  // nor another arena's
    for (std::size_t i = 0; i < packet.size(); ++i) {  // a byte that is no field's is refused; a field's changes the message
        bonus::Packet bent = packet;
        bent[i] ^= 0x80;
        bonus::State got;
        if (bonus::Decode(kGuest, bent, got)) CHECK_FALSE(got == state);
    }
    const bonus::Report report{12, 7, 2, {10.0f, -3.5f, 800.0f}, 5, true, 0x0106};
    REQUIRE(bonus::Encode(kGuest, report, packet));
    bonus::Report gotReport;
    REQUIRE(bonus::Decode(kHost, packet, gotReport));
    CHECK(gotReport == report);
    CHECK_FALSE(bonus::Decode(kGuest, packet, gotReport));
    packet[100] = 1;
    CHECK_FALSE(bonus::Decode(kHost, packet, gotReport));

    // What no side may say.
    auto wrong = state;
    wrong.card.progress = 5;  // of 4
    CHECK_FALSE(bonus::Encode(kHost, wrong, packet));
    wrong = state;
    wrong.card.naira = 1600;  // paid with its card still open
    CHECK_FALSE(bonus::Encode(kHost, wrong, packet));
    wrong = state;
    wrong.outcome = Outcome::None;  // an answer that says nothing
    CHECK_FALSE(bonus::Encode(kHost, wrong, packet));
    wrong = state;
    wrong.sites[5].taken = true;  // a site past the count
    CHECK_FALSE(bonus::Encode(kHost, wrong, packet));
    wrong = state;
    wrong.sites[1].at[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(bonus::Encode(kHost, wrong, packet));
    auto early = report;
    early.pickup = 0;  // a place without a pickup
    CHECK_FALSE(bonus::Encode(kGuest, early, packet));
}

TEST_CASE("online hourglasses: an older message never takes anything back", "[online][online_bonus]") {
    bonus::Inbox in;
    bonus::State s = SomeState();
    REQUIRE(in.Accept(s));
    CHECK_FALSE(in.Accept(s));  // again
    s.revision = 9;
    s.sites[0].taken = false;  // a taken one back on the ground
    CHECK_FALSE(in.Accept(s));
    s.sites[0].taken = true;
    s.sites[1].at[0] += 50.0f;  // one that moved
    CHECK_FALSE(in.Accept(s));
    s = SomeState();
    s.revision = 9;
    s.sites[1].taken = true;
    REQUIRE(in.Accept(s));
    s.revision = 8;
    CHECK_FALSE(in.Accept(s));
    s = SomeState();
    s.epoch = 13;  // the next arena starts over
    s.revision = 1;
    CHECK(in.Accept(s));
    bonus::Report r{12, 4, 2, {1, 2, 3}};
    REQUIRE(in.Accept(r));
    r.revision = 5;
    r.pickup = 1;
    CHECK_FALSE(in.Accept(r));
}

TEST_CASE("online hourglasses: the first to take one has it, and both screens show the same card", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_a", "kills", 2), Card("m_b", "kills", 2, 50)})));
    const bonus::Position one{1000, 9, 0}, two{5000, 9, 0}, three{9000, 9, 0};
    m.host.Place({one, two, three});
    m.Tick(1.0);
    REQUIRE(m.heard.siteCount == 3);
    CHECK(m.heard.sites[0].placed);
    CHECK_FALSE(m.GuestSees());

    // Both take the first in the same moment (the guest's copy stands a little lower): the host's player has it.
    m.guest.PickedUp({1004, 3, -2});
    REQUIRE(m.HostTakes(one) == Outcome::Started);
    m.Tick(2.0);
    CHECK(m.told == Outcome::Taken);
    CHECK(m.heard.sites[0].taken);
    CHECK_FALSE(m.heard.sites[1].taken);
    CHECK(m.arena().bonus_given == 1);
    const auto mine = m.session.controller()->BonusMission(2.0);
    auto theirs = m.GuestSees();
    REQUIRE((mine && theirs));
    CHECK(theirs->state.name == mine->state.name);
    CHECK(theirs->state.text == mine->state.text);
    CHECK(theirs->state.target == 2);
    CHECK(theirs->state.progress == 0);
    CHECK(theirs->owner == 0);
    CHECK(theirs->state.Open(2.0));
    CHECK(theirs->state.ends == Catch::Approx(mine->state.ends).margin(0.06));
    CHECK(theirs->length == Catch::Approx(mine->length).margin(0.06));

    // The guest takes another while it runs: it waits, named on both, and starts as the guest's with its full time.
    m.guest.PickedUp(two);
    m.Tick(5.0);
    CHECK(m.told == Outcome::Waits);
    CHECK(m.heard.nextOwner == 1);
    REQUIRE(m.GuestSees());
    const std::string next = m.GuestSees()->next;
    CHECK(next == m.session.controller()->BonusMission(5.0)->next);
    CHECK(next == (theirs->state.id == "m_a" ? "m_b" : "m_a"));
    m.Kill(0);
    m.Tick(6.0);
    CHECK(m.GuestSees()->state.progress == 1);
    m.Kill(1);  // both players' kills fill the same marks
    m.Tick(7.0);
    CHECK(m.GuestSees()->state.done);
    CHECK(m.heard.card.naira > 0);
    CHECK(m.heard.card.naira == static_cast<std::uint32_t>(m.arena().bonus_last_naira));
    m.Tick(9.6);
    theirs = m.GuestSees();
    REQUIRE(theirs);
    CHECK(theirs->state.id == next);
    CHECK(theirs->owner == 1);
    CHECK(theirs->state.Open(9.6));
    CHECK(theirs->state.ends - 9.6 == Catch::Approx(theirs->length).margin(0.11));
    CHECK(m.heard.next == 0);
    // Done, the better reward is both players'.
    CHECK(m.arena().bonus_tier[0]);
    CHECK(m.arena().bonus_tier[1]);
    // The map's own hourglass, which nobody placed, is written down as it is taken, and is gone for both too.
    REQUIRE(m.HostTakes({-3000, 0, 400}) == Outcome::Waits);
    m.Tick(10.0);
    REQUIRE(m.heard.siteCount == 4);
    CHECK_FALSE(m.heard.sites[3].placed);
    CHECK(m.heard.sites[3].taken);
    CHECK_FALSE(m.heard.sites[2].taken);
}

TEST_CASE("online hourglasses: a lost message costs nothing and no pickup counts twice", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_a", "kills", 3)})));
    m.host.Place({{1000, 9, 0}, {5000, 9, 0}});
    m.Tick(1.0);
    m.losesReports = true;
    m.guest.PickedUp({1000, 9, 0});
    m.Tick(2.0);
    CHECK(m.arena().bonus_given == 0);
    CHECK(m.guest.Waiting());
    m.losesReports = false;
    m.losesStates = true;
    for (double t = 2.5; t < 5.0; t += 0.5) m.Tick(t);  // asked again and again, answered once
    CHECK(m.arena().bonus_given == 1);
    CHECK(m.answers == 0);
    m.losesStates = false;
    m.Tick(5.0);
    CHECK(m.told == Outcome::Started);
    CHECK(m.answers == 1);
    CHECK_FALSE(m.guest.Waiting());
    for (double t = 5.5; t < 9.0; t += 0.5) m.Tick(t);
    CHECK(m.answers == 1);
    CHECK(m.arena().bonus_given == 1);
    CHECK(m.arena().bonus_next.empty());
    // Two picked up in a hurry are told one after the other.
    m.guest.PickedUp({5000, 9, 0});
    m.guest.PickedUp({1000, 9, 0});
    for (double t = 9.0; t < 11.0; t += 0.5) m.Tick(t);
    CHECK(m.answers == 3);
    CHECK(m.told == Outcome::Taken);  // its own, taken already
    CHECK(m.arena().bonus_next.size() == 1);
}

// Discord 1587964476085375047, Night Terror Town. Five live uIt0608 units, one sign at their shared local origin.
TEST_CASE("hourglass signs wait for pickup and use the same world location as an online take", "[hourglass-signs][online_bonus]") {
    namespace gi = rmre5::ground_item;
    FakeUnit glass, container, trigger;
    const auto read = Reader({&glass, &container, &trigger});
    glass.Put(0x18, container.unit());
    const bonus::Position world{-1146.9f, 130.0f, -1526.5f};
    glass.At(world, 0xD0);  // the local offset at +0x30 is still 0 0 0
    CHECK_FALSE(gi::PickupEnabled(glass.unit(), read));  // not set up yet
    glass.Put(0x1B20, trigger.unit());
    CHECK_FALSE(gi::PickupEnabled(glass.unit(), read));  // closed
    trigger.Put(0x0C, std::uint8_t{1});
    CHECK(gi::PickupEnabled(glass.unit(), read));
    CHECK(gi::PlaceOf(glass.unit(), read) == world);
    CHECK(gi::PickedFrom(glass.part(), 0, read) == world);
    CHECK_FALSE(gi::PickupEnabled(glass.unit(), Reader({&glass})));  // trigger disappeared

    // A loose pickup at the origin is valid, even with an old transform. The per-player range mask stays zero.
    glass.Put(0x18, std::uintptr_t{0});
    CHECK(gi::PickupEnabled(glass.unit(), read));
    CHECK(gi::PlaceOf(glass.unit(), read) == bonus::Position{});
    trigger.Put(0x0C, std::uint8_t{0});
    CHECK_FALSE(gi::PickupEnabled(glass.unit(), read));
}

// The user, 2026-12-23 (desk mission-hourglass-online): "if one of us takes 1 mission hourglass, all other ones say 'your partner
// already took this one'". The pickup hook read the place from the item's ground part, not its unit: every pickup came "at 0 0 0",
// so the first one taken was written down at 0 0 0, each later one matched it, and no copy on the partner's PC ever went.
TEST_CASE("online hourglasses: one taken is known by its own place: its copy goes for the partner, the others stay to be taken",
          "[online][online_bonus]") {
    namespace gi = rmre5::ground_item;
    FakeUnit first, second, third, hostPlayer, guestPlayer;
    first.At({1000, 9, 0});
    second.At({5000, 9, 0});
    third.At({9000, 9, 0});
    hostPlayer.At({1080, 0, 60});
    guestPlayer.At({4920, 0, -90});
    const auto read = Reader({&first, &second, &third, &hostPlayer, &guestPlayer});
    bool own = false;
    CHECK(gi::Unit(first.part()) == first.unit());
    CHECK(gi::PickedFrom(first.part(), hostPlayer.unit(), read, &own) == bonus::Position{1000, 9, 0});
    CHECK(own);

    Match m(With(json::array({Card("m_a", "kills", 2), Card("m_b", "kills", 2, 50)})));
    m.host.Place({{1000, 9, 0}, {5000, 9, 0}, {9000, 9, 0}});
    m.Tick(1.0);
    // The host's player takes the first, the guest's the second a moment later: its card waits, nobody had it first.
    REQUIRE(m.HostTakes(gi::PickedFrom(first.part(), hostPlayer.unit(), read)) == Outcome::Started);
    m.guest.PickedUp(gi::PickedFrom(second.part(), guestPlayer.unit(), read));
    m.Tick(2.0);
    CHECK(m.told == Outcome::Waits);
    CHECK(m.arena().bonus_next.size() == 1);
    CHECK(m.heard.siteCount == 3);       // each matched its own place: nothing new written down
    CHECK(m.heard.sites[0].taken);       // the guest's PC takes its copy of the first away (online_arena_bonus.inc Glasses)
    CHECK(m.heard.sites[1].taken);       // and the host's PC its copy of the second
    CHECK_FALSE(m.heard.sites[2].taken);  // the third still stands on both
    // The guest's copy of the first, taken before the host's word came: that one only is the partner's.
    m.guest.PickedUp(gi::PickedFrom(first.part(), guestPlayer.unit(), read));
    m.Tick(3.0);
    CHECK(m.told == Outcome::Taken);
    CHECK(m.arena().bonus_next.size() == 1);  // no card more for it

    // An item whose place can't be read is where its player stands: always a place the messages carry, never another's.
    FakeUnit broken;
    broken.Put(gi::kPlace + 4, std::numeric_limits<float>::quiet_NaN());
    CHECK(gi::PickedFrom(broken.part(), guestPlayer.unit(), Reader({&broken, &guestPlayer}), &own) == bonus::Position{4920, 0, -90});
    CHECK_FALSE(own);
    broken.At({-2.9e36f, 0, 1000});  // as the old reads came out now and then
    CHECK(gi::PickedFrom(broken.part(), guestPlayer.unit(), Reader({&broken, &guestPlayer}), &own) == bonus::Position{4920, 0, -90});
    CHECK_FALSE(own);
    CHECK(gi::PickedFrom(broken.part(), 0, Reader({}), &own) == bonus::Position{});
    CHECK(gi::Unit(0x10) == 0);
}

TEST_CASE("online hourglasses: a guest's taunt counts once, seen by the host or told by the guest", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_five", "pair_taunt", 1, 60, "Taunt together")}), 1.0));
    m.host.Place({{1000, 9, 0}});
    m.Tick(1.0);
    REQUIRE(m.HostTakes({1000, 9, 0}) == Outcome::Started);
    // The host sees the guest's copy taunt, and the guest's own word of the same one comes a moment later.
    m.now = 3.0;
    REQUIRE(m.taunts.Seen(3.0));
    m.guest.Taunted();
    REQUIRE_FALSE(m.taunts.Told(1, 3.3));
    CHECK_FALSE(m.taunts.Told(1, 8.0));  // the same count again is no new taunt
    CHECK(m.taunts.Told(2, 8.5));        // one the host's copy never played
    CHECK_FALSE(m.taunts.Seen(8.9));
    CHECK(m.taunts.Seen(12.0));
    // Both within three seconds, two metres apart: the card is done on both screens.
    Match n(With(json::array({Card("m_five", "pair_taunt", 1, 60, "Taunt together")}), 1.0));
    n.host.Place({{1000, 9, 0}});
    n.Tick(1.0);
    REQUIRE(n.HostTakes({1000, 9, 0}) == Outcome::Started);
    n.now = 4.0;
    n.session.WithSeatRun(0, [&](RunController& run) { run.NoteTaunt(4.0, -1.0, 2.0); });
    n.guest.Taunted();
    n.Tick(5.0);
    REQUIRE(n.GuestSees());
    CHECK(n.GuestSees()->state.done);
}

TEST_CASE("online hourglasses: a thrown grenade's kill is its thrower's to the card and nobody's to the rest", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_nade", "grenade", 1, 60)})));
    m.host.Place({{1000, 9, 0}});
    REQUIRE(m.HostTakes({1000, 9, 0}) == Outcome::Started);
    KillEvent grenade;
    grenade.card.emplace();
    grenade.card->seat = 1;
    grenade.card->grenade = true;
    m.now = 2.0;
    m.Kill(-1);  // a barrel's, nobody's at all
    m.Kill(-1);
    CHECK_FALSE(m.arena().bonus.done);
    m.Kill(-1, grenade);
    CHECK_FALSE(m.arena().bonus.done);
    m.Kill(-1, grenade);  // two at once
    CHECK(m.arena().bonus.done);
    // The same four kills in an arena without a card: the score and the kills credited are the same.
    Match plain(With(json::array({Card("m_nade", "grenade", 1, 60)})));
    plain.now = 2.0;
    for (int n = 0; n < 4; ++n) plain.Kill(-1);
    CHECK(m.arena().player_kills == plain.arena().player_kills);
    CHECK(m.session.controller()->Snapshot(2.0).score == plain.session.controller()->Snapshot(2.0).score);
}

TEST_CASE("online hourglasses: a guest's kill is of the gun its own PC says it holds", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_cat", "category", 2, 60, "{n} kills with a {category}")})));
    m.host.Place({{1000, 9, 0}});
    REQUIRE(m.HostTakes({1000, 9, 0}) == Outcome::Started);
    const std::string wanted = m.arena().bonus.category;
    REQUIRE_FALSE(wanted.empty());
    const WeaponBaseDef *right = nullptr, *other = nullptr;
    for (const WeaponBaseDef& w : m.content->weapons()) (std::string(WeaponCategoryName(w.category)) == wanted ? right : other) = &w;
    REQUIRE((right && other));
    m.now = 2.0;
    m.Kill(1);  // the host's copy shows no gun: none of the card's
    CHECK(m.arena().bonus.progress == 0);
    KillEvent shot;
    shot.card.emplace();
    shot.card->seat = 1;
    shot.card->weapon_id = other->id;
    m.Kill(1, shot);
    CHECK(m.arena().bonus.progress == 0);
    shot.card->weapon_id = right->id;
    m.Kill(1, shot);
    CHECK(m.arena().bonus.progress == 1);
    shot.card->melee = true;  // and his fists are no gun
    m.Kill(1, shot);
    CHECK(m.arena().bonus.progress == 1);
}

TEST_CASE("online hourglasses: a missed card makes the next arena bigger, a finished one doesn't", "[online][online_bonus]") {
    const bool misses = GENERATE(true, false);
    Match m(With(json::array({Card("m_a", "kills", 1, 20)})));
    m.host.Place({{1000, 9, 0}});
    REQUIRE(m.HostTakes({1000, 9, 0}) == Outcome::Started);
    if (!misses) {
        m.now = 2.0;
        m.Kill(1);
    }
    m.Tick(30.0);
    REQUIRE(m.GuestSees());
    CHECK(m.GuestSees()->state.failed == misses);
    CHECK(m.GuestSees()->state.done != misses);
    CHECK(m.session.controller()->state().stop_next.enemy_mult == Catch::Approx(misses ? 1.15 : 1.0));
    CHECK(m.heard.card.naira == (misses ? 0u : static_cast<std::uint32_t>(m.arena().bonus_last_naira)));
}

TEST_CASE("online hourglasses: one taken as the fight ends says so, and the partner leaving ends the card for free", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_a", "kills", 3)})));
    m.host.Place({{1000, 9, 0}, {5000, 9, 0}});
    REQUIRE(m.HostTakes({1000, 9, 0}) == Outcome::Started);
    REQUIRE(m.HostTakes({5000, 9, 0}) == Outcome::Waits);
    m.Tick(2.0);
    m.session.WithSeatRun(0, [&](RunController& run) { run.EndBonusCards(3.0, "left"); });
    m.Tick(3.0);
    CHECK_FALSE(m.GuestSees());
    CHECK(m.heard.next == 0);
    CHECK(m.arena().bonus_missed == 0);
    CHECK(m.session.controller()->state().stop_next.enemy_mult == 1.0);

    Match n(With(json::array({Card("m_a", "kills", 3)})));
    n.host.Place({{1000, 9, 0}});
    n.now = 2.0;
    while (n.session.remaining() > 0) n.Kill(0);
    n.guest.PickedUp({1000, 9, 0});
    n.Tick(3.0);
    CHECK(n.told == Outcome::Over);
    CHECK(n.arena().bonus_given == 0);
    REQUIRE(n.session.FinishArena(4.0).ok());  // and with the arena's run over too
    Match late(With(json::array({Card("m_a", "kills", 3)})));
    late.host.Place({{1000, 9, 0}});
    late.now = 2.0;
    while (late.session.remaining() > 0) late.Kill(0);
    REQUIRE(late.session.FinishArena(3.0).ok());
    late.guest.PickedUp({1000, 9, 0});
    late.Tick(4.0);
    CHECK(late.told == Outcome::Over);
    CHECK(late.heard.sites[0].taken);
}

TEST_CASE("online hourglasses: the card's clock runs evenly on the guest", "[online][online_bonus]") {
    bonus::State a = SomeState(), b = a;
    b.card.clock = 250;  // half a second on, heard a little late
    CHECK(bonus::HeardAt(a, 10.0, b, 10.62) + 25.0 == Catch::Approx(10.0 + 25.5));
    CHECK(bonus::HeardAt(a, 10.0, b, 11.5) == 11.5);  // too far off: the host's clock
    b.card.serial = 3;
    CHECK(bonus::HeardAt(a, 10.0, b, 10.62) == 10.62);  // another card
    a.card.phase = b.card.phase = bonus::CardPhase::Done;
    b.card.serial = a.card.serial;
    a.card.clock = 10, b.card.clock = 15;
    CHECK(bonus::HeardAt(a, 10.0, b, 10.4) - 1.5 == Catch::Approx(10.0 - 1.0));
}

TEST_CASE("online: Mixed Arsenal counts the guest's gun as its own PC says it", "[online][online_bonus]") {
    ContentSources src = test::FixtureSources();
    src.maps = R"({"schema_version": 1, "maps": [{"id": "lair", "name": "Lair", "stage": 301, "start": [0, 0, 0], "points": [[0, 0, 0]],
        "chests": [[200, 0, 0], [900, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";
    src.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", json::array({Card("m_mixed", "boss_mixed", 2, 60)})},
                        {"bonus_time", {{"enabled", true}, {"game_item", "0x0608"}, {"par_share", 0.1}, {"naira_chest_mult", 2.0}}}}.dump();
    test::Harness h(test::Load(src));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    h.rc.SetMapStage(301);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    MissionContext ctx;
    ctx.boss_here = true;
    ctx.grenades = true;
    REQUIRE(h.rc.OnBonusTime(1.0, ctx) == 1.0);
    const auto& weapons = h.rc.content().weapons();
    const WeaponBaseDef &costume = weapons.front(), *held = nullptr;
    for (const WeaponBaseDef& w : weapons) {
        if (w.category != costume.category) held = &w;
    }
    REQUIRE(held);
    HitContext hit;
    hit.now = 2.0;
    hit.base_damage = 100.0;
    hit.is_melee = false;
    hit.target_is_boss_for_perks = true;
    hit.weapon_id = costume.id;
    const double plain = h.rc.ComputeOutgoingMultiplier(hit).multiplier;
    CHECK(h.rc.state().arenas.back().bonus.kinds == std::vector<std::string>{std::string(WeaponCategoryName(costume.category))});
    hit.card_weapon_id = held->id;
    CHECK(h.rc.ComputeOutgoingMultiplier(hit).multiplier == plain);  // the damage goes on by the gun the host knows
    CHECK(h.rc.state().arenas.back().bonus.kinds.size() == 2);
}

TEST_CASE("online: the arena after a missed card has 15% more enemies, once, for both PCs", "[online][online_bonus]") {
    using rmre5::online_run::CommandKind;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    // The second and the third arena's enemies, with a card missed in the first (by the guest) or none taken.
    const auto play = [&](bool misses) {
        rmre5::online_run::HostSession host(loaded.content, {}, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1).ok());
        if (misses) {
            host.WithSeatRun(1, [&](RunController& run) { REQUIRE(run.OnBonusTime(2.0, {}) == 1.0); });
            host.WithSeatRun(0, [&](RunController& run) { run.BonusTick(99.0, {}); });
            CHECK(host.controller()->state().arenas.back().bonus_missed == 1);
        }
        std::array<int, 2> sizes{};
        double now = 100.0;
        const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
        for (int arena = 0; arena < 2; ++arena) {
            for (const double until = now + 900.0; now < until && host.remaining() > 0; now += 1.0) {
                for (const auto& spawn : host.Tick(now, players)) {
                    REQUIRE(host.Spawned(spawn.ticket));
                    KillEvent kill;
                    kill.now = now + 0.1;
                    kill.enemy_class = spawn.unit_class;
                    kill.by_player = true;
                    REQUIRE(host.Killed(spawn.ticket, 0, kill).counted);
                }
            }
            REQUIRE(host.FinishArena(now).ok());
            for (const auto kind : {CommandKind::ResultsReady, CommandKind::ChooseReward, CommandKind::LeaveShop, CommandKind::VoteRoute}) {
                for (int seat = 0; seat < 2; ++seat) {
                    if (kind == CommandKind::LeaveShop) {
                        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
                    }
                    const auto revision = host.NextCommandRevision(seat);
                    REQUIRE(revision);
                    REQUIRE(host.ApplyCommand({seat, *revision, kind, 0}).status.ok());
                }
            }
            now += 10.0;
            REQUIRE(host.ResolvedRouteVote());
            REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), now).ok());
            sizes[static_cast<std::size_t>(arena)] = host.remaining();
        }
        return sizes;
    };
    const auto plain = play(false), missed = play(true);
    INFO(plain[0] << " -> " << missed[0] << ", then " << plain[1] << " -> " << missed[1]);
    CHECK(std::abs(missed[0] - plain[0] * 1.15) <= 1.0);
    CHECK(missed[0] > plain[0]);
    CHECK(missed[1] == plain[1]);
}

TEST_CASE("a trio's Bonus Time receipt follows the wallet credited on each finishing kill", "[online][online_bonus]") {
    Match m(With(json::array({Card("m_a", "kills", 1), Card("m_b", "kills", 1)})), 3);
    const bonus::Position one{1000, 9, 0}, two{5000, 9, 0};
    m.host.Place({one, two});
    m.Tick(1.0);
    REQUIRE(m.HostTakes(one) == Outcome::Started);
    REQUIRE(m.HostTakes(two) == Outcome::Waits);
    m.Tick(2.0);
    std::array<std::int64_t, 3> prior{};
    for (int finisher : {0, 2}) {
        m.Kill(finisher);
        m.Tick(m.now + 0.1);
        const auto& card = m.heard.card;
        REQUIRE(card.phase == bonus::CardPhase::Done);
        REQUIRE(card.naira > 0);
        if (card.naira % 3) CHECK(card.remainderSeat == finisher);
        for (int seat = 0; seat < 3; ++seat) {
            std::int64_t credited = 0;
            REQUIRE(m.session.WithSeatRun(seat, [&](RunController& run) {
                for (const auto& [id, delta] : run.state().supplies.transactions())
                    if (id.find(":bonus_time") != std::string::npos) credited += delta;
            }));
            CHECK(card.Payment(seat, 3) == credited - prior[seat]);
            CHECK(m.arena().bonus_credits[seat] == credited);
            prior[seat] = credited;
        }
        if (!finisher) m.Tick(m.now + 3.0);
    }
}

TEST_CASE("group bonus credit reaches the other PCs with the queued picker and actual change", "[online][online_bonus]") {
    auto state = SomeState();
    state.nextOwner = 3;
    state.card.helper = 3;
    state.card.contributor = 4;
    bonus::Packet packet;
    REQUIRE(bonus::Encode(kHost, state, packet));
    bonus::State seen;
    REQUIRE(bonus::Decode(kGuest, packet, seen));
    CHECK(seen == state);
    packet[bonus::wire::kSitesAt + 13] = 3;  // can't assist yourself
    CHECK_FALSE(bonus::Decode(kGuest, packet, seen));
    state.card.phase = bonus::CardPhase::Done;
    state.card.naira = 1600;
    state.card.remainderSeat = 2;
    REQUIRE(bonus::Encode(kHost, state, packet));
    REQUIRE(bonus::Decode(kGuest, packet, seen));
    CHECK(seen.card.Payment(2, 3) == 534);
    CHECK(seen.card.Payment(0, 3) == 533);
    CHECK(seen.card.Payment(3, 4) == 400);
}
