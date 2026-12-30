// Four players online (desk 4-player-online-coop, the workshop https://claude.ai/artifact/NWZbF5oDz3gNQxzg8LB9CL, answered
// 2026-12-29): a group of three or four in the host's run (HostSession), every seat's own Naira, votes, GIVE and results. A pair's
// run is the online tests' own.
#include <catch_amalgamated.hpp>

#include <array>
#include <memory>
#include <set>
#include <vector>

#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_stop_vote.h"
#include "../adapters/re5/src/online_stage_results_bridge.h"
#include "../adapters/re5/src/online_transport.h"
#include "test_support.h"

using namespace rm;
using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;
using rmre5::online_run::kGiveNaira;
using rmre5::online_run::Player;

TEST_CASE("A connection with a zero vtable cannot reach the native session update", "[online][transport]") {
    namespace transport = rmre5::online_transport;
    constexpr std::uintptr_t session = 0x2DE82F80;
    constexpr auto first = session + 0x508C4;
    std::array<std::uintptr_t, 16> connections{0x10000, 0x20000, 0x30000, 0x40000, 0x50000};
    connections.back() = 0x60000;
    int changing = 0;
    const auto read = [&](std::uintptr_t address, std::uintptr_t& value) {
        if (address >= first) {
            REQUIRE((address - first) % 0x2170 == 0);
            value = connections.at((address - first) / 0x2170);
            return true;
        }
        if (address == 0x30000) return false;  // failed read is not proof of a null table
        value = (address == 0x20000 || (address == 0x40000 && ++changing == 2)) ? 0x10A91D8 : 0;
        return true;
    };
    const auto detach = [&](std::uintptr_t entry, std::uintptr_t expected) {
        auto& current = connections.at((entry - first) / 0x2170);
        if (current == 0x50000) current = 0x70000;  // a replacement raced the final check
        if (current != expected) return false;
        current = 0;
        return true;
    };
    CHECK(transport::DetachDeadConnections(0, read, detach) == 0);
    CHECK(transport::DetachDeadConnections(session, read, detach) == 0x8001);
    CHECK(connections[0] == 0);
    CHECK(connections[1] == 0x20000);
    CHECK(connections[2] == 0x30000);
    CHECK(connections[3] == 0x40000);
    CHECK(connections[4] == 0x70000);
    CHECK(connections.back() == 0);
}

namespace {

// The shipped content, `players` in one run, their first arena won and everyone in the shop. `revision`: each seat's last command.
struct Group {
    std::shared_ptr<const Content> content;
    std::unique_ptr<HostSession> host;
    std::array<std::uint32_t, 4> revision{};

    explicit Group(int players, bool own = true) {
        const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
        REQUIRE(loaded.ok());
        content = loaded.content;
        host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
        REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host->SetOwnWallets(own).ok());
        // Any character more than once (the workshop's own decision): all of them Chris here, so their purses match.
        std::vector<Player> guests(static_cast<std::size_t>(players - 1), Player{"chris", "chris_bsaa"});
        const auto started = host->StartGroup({"chris", "chris_bsaa"}, guests, 1234, 0, 1);
        INFO(started.message);
        REQUIRE(started.ok());
        REQUIRE(host->Seats() == players);
    }
    rmre5::online_run::CommandOutcome Do(int seat, CommandKind kind, std::size_t choice = 0) {
        return host->ApplyCommand({seat, ++revision[static_cast<std::size_t>(seat)], kind, choice});
    }
    void ClearFirst(bool finish = true) {
        std::vector<PlayerSpot> spots;
        for (int s = 0; s < host->Seats(); ++s) spots.push_back({s, {100.0 * s, 0, 0}});
        for (double now = 2.0; now < 400.0 && host->remaining(); ++now) {
            for (const auto& spawn : host->Tick(now, spots)) {
                REQUIRE(host->Spawned(spawn.ticket));
                KillEvent kill;
                kill.now = now + 0.1;
                kill.by_player = true;
                kill.enemy_class = spawn.unit_class;
                REQUIRE(host->Killed(spawn.ticket, static_cast<int>(spawn.ticket % host->Seats()), kill).counted);
            }
        }
        REQUIRE(host->remaining() == 0);
        if (finish) REQUIRE(host->FinishArena(401.0).ok());
    }
    void ToShop() {
        ClearFirst();
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::ResultsReady).status.ok());
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::ChooseReward).status.ok());
        for (int s = 0; s < host->Seats(); ++s)
            if (const auto rewards = host->PendingGrantsForSeat(s)) REQUIRE(host->AcknowledgeGrants(s, rewards->revision));
        REQUIRE(host->phase() == Phase::Shop);
    }
};

}  // namespace

TEST_CASE("group transport finds the host from each guest's own connection table", "[online][coop][transport]") {
    namespace transport = rmre5::online_transport;
    // The three-player trial: host member 0, guests 1 and 2, each PC its own connection 0.
    rmre5::online_roster::Group group{3, 0, {0, 1, 2, 255}, {0, 1, 2, -1}};
    transport::Table host{0, {{{1, 0}, {1, 2}, {1, 1}}}};
    CHECK(transport::Destination(group, 0, 0, host) == 2);
    CHECK(transport::Destination(group, 1, 0, host) == 1);
    group.localRunSeat = 1;
    transport::Table first{0, {{{1, 1}, {1, 0}, {1, 2}}}};
    CHECK(transport::Destination(group, 0, 1, first) == 1); // valid even when slot equals local member ID
    group.localRunSeat = 2;
    transport::Table second{0, {{{1, 2}, {1, 1}, {1, 0}}}};
    CHECK(transport::Destination(group, 0, 2, second) == 2);
    CHECK(rmre5::online_roster::PeerFor(group, 0) == 0); // received packets retain the host member ID
}

TEST_CASE("group transport refuses missing, duplicated or stale routes without broadcasting", "[online][coop][transport]") {
    using rmre5::online_roster::kNowhere;
    namespace transport = rmre5::online_transport;
    rmre5::online_roster::Group group{4, 3, {7, 9, 2, 11}, {1, 0, 2, 3}};
    transport::Table table;
    table.local = 4;
    table.slots[4] = {1, 11};
    table.slots[15] = {1, 7};
    table.slots[7] = {0, 7}; // stale member byte in an inactive slot
    CHECK(transport::Destination(group, 0, 11, table) == 15);
    CHECK(transport::Destination(group, 1, 11, table) == kNowhere);
    CHECK(transport::Destination(group, 0, 7, table) == kNowhere);
    CHECK(transport::Destination(group, 0, 2, table) == kNowhere);
    table.slots[7].active = 1;
    CHECK(transport::Destination(group, 0, 11, table) == kNowhere);
    table.slots[7] = {1, 11};
    CHECK(transport::Destination(group, 0, 11, table) == kNowhere);
    table.slots[7] = {};
    table.slots[15] = {};
    CHECK(transport::Destination(group, 0, 11, table) == kNowhere);
    table.slots[3] = {1, 7};
    CHECK(transport::Destination(group, 0, 11, table) == 3);
    table.local = 3;
    CHECK(transport::Destination(group, 0, 11, table) == kNowhere);
    table.local = 255;
    CHECK(transport::Destination(group, 0, 11, table) == kNowhere);
    CHECK(transport::Destination({}, 0, 11, {}) == -2); // pair and pre-match lobby
    CHECK(transport::Destination({}, 1, 11, {}) == kNowhere);
}

TEST_CASE("four players: a group of three or four starts with a seat each, a fifth refused", "[online][online_run][coop]") {
    for (const int players : {3, 4}) {
        INFO(players);
        Group g(players);
        CHECK(g.host->controller()->SeatCount() == players);
        for (int s = 0; s < players; ++s) {
            const auto player = g.host->SeatPlayer(s);
            REQUIRE(player);
            CHECK(player->character == "chris");
        }
        // Equal shares, with any spare units going to the first seats.
        for (int s = 1; s < players; ++s) CHECK(std::abs(g.host->SeatSupplies(s) - g.host->SeatSupplies(0)) <= 1);
        // A seat past the group's is no seat.
        CHECK_FALSE(g.host->ApplyCommand({players, 1, CommandKind::ResultsReady, 0}).status.ok());
        CHECK(g.host->TeamBox().empty());
    }
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession five(loaded.content, Profile{}, Capabilities::All());
    REQUIRE(five.AllowOnlyClasses({"uEm10"}).ok());
    CHECK_FALSE(five.StartGroup({"chris", "chris_bsaa"}, std::vector<Player>(4, Player{"chris", "chris_bsaa"}), 1234, 0, 1).ok());
    CHECK_FALSE(five.StartGroup({"chris", "chris_bsaa"}, {}, 1234, 0, 1).ok());
    // A pair is a pair: two seats, as Start makes it.
    HostSession pair(loaded.content, Profile{}, Capabilities::All());
    REQUIRE(pair.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(pair.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 1234, 0, 1).ok());
    CHECK(pair.Seats() == 2);
}

TEST_CASE("four players: the starting Naira is split four ways, three ways for three", "[online][online_run][coop]") {
    Group two(2), three(3), four(4);
    // Each player's purse is the start's share less what their (identical) loadout spent: the shares fall with the group's size.
    const std::int64_t start = two.content->economy().run.starting_supplies;
    const std::int64_t spent = start / 2 - two.host->SeatSupplies(0);
    CHECK(three.host->SeatSupplies(0) == (start + 2) / 3 - spent);
    CHECK(three.host->SeatSupplies(0) + three.host->SeatSupplies(1) + three.host->SeatSupplies(2) + 3 * spent == start);
    CHECK(four.host->SeatSupplies(0) == start / 4 - spent);
}

TEST_CASE("four players: the run's results wait for everyone, then every seat shops and votes", "[online][online_run][coop]") {
    Group g(4);
    g.ToShop();
    for (int s = 0; s < 4; ++s) CHECK(g.host->ResultsReady(s));
    // GIVE to a chosen teammate (choice: the seat plus one); none to oneself, to no seat, or "the partner" in a group.
    const std::int64_t before2 = g.host->SeatSupplies(2), before3 = g.host->SeatSupplies(3);
    REQUIRE(before2 >= kGiveNaira);
    {
        REQUIRE(g.Do(2, CommandKind::GiveNaira, 4).status.ok());
        CHECK(g.host->SeatSupplies(2) == before2 - kGiveNaira);
        CHECK(g.host->SeatSupplies(3) == before3 + kGiveNaira);
        CHECK(g.host->Gifts(3) == 1);
    }
    // (An invalid command uses no revision.)
    const auto give = [&](std::size_t choice) { return g.host->ApplyCommand({1, g.revision[1] + 1, CommandKind::GiveNaira, choice}); };
    CHECK_FALSE(give(2).status.ok());  // its own seat
    CHECK_FALSE(give(5).status.ok());  // no fifth seat
    CHECK_FALSE(give(0).status.ok());  // "the partner": a pair's
    for (int s = 0; s < 4; ++s) {
        const auto left = g.Do(s, CommandKind::LeaveShop);
        INFO(s << ": " << left.status.message);
        REQUIRE(left.status.ok());
    }
    const auto choices = g.host->controller()->RouteChoices();
    REQUIRE(choices.size() >= 2);
    namespace im = rmre5::online_intermission;
    auto before = im::RunView(*g.host, 3, 402);
    REQUIRE(before);
    // Three for the first route, one for the second: the most votes win, never drawn.
    REQUIRE(g.Do(0, CommandKind::VoteRoute, 0).status.ok());
    auto after = im::RunView(*g.host, 3, 403);
    REQUIRE(after);
    REQUIRE(im::SameRouteChoices(*before, *after));
    CHECK(after->routeVotes[0] == 1);
    after->epoch = 55;
    after->revision = 9;
    im::Action vote{55, 8, 1, im::Kind::VoteRoute, 1};
    CHECK(im::AllowsAction(*after, vote, 8));
    CHECK_FALSE(im::AllowsAction(*after, vote, 9));
    after->rows[1].enabled = false;
    CHECK_FALSE(im::SameRouteChoices(*before, *after));
    CHECK_FALSE(im::AllowsAction(*after, vote, 8));
    REQUIRE(g.Do(3, CommandKind::VoteRoute, 1).status.ok());
    REQUIRE(g.Do(1, CommandKind::VoteRoute, 0).status.ok());
    CHECK_FALSE(g.host->ResolvedRouteVote());  // one still to vote
    REQUIRE(g.Do(2, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(g.host->ResolvedRouteVote());
    CHECK(*g.host->ResolvedRouteVote() == 0);
    CHECK(g.host->controller()->state().route_chosen);
}

TEST_CASE("P3 or P4 can reopen their own shop with every other vote preserved", "[online][coop][online_run]") {
    namespace im = rmre5::online_intermission;
    const auto [players, seat] = GENERATE(std::pair{3, 2}, std::pair{4, 2}, std::pair{4, 3});
    Group g(players);
    g.ToShop();
    for (int s = 0; s < players; ++s) REQUIRE(g.Do(s, CommandKind::LeaveShop).status.ok());
    for (int s = 0; s < players; ++s)
        if (s != seat) REQUIRE(g.Do(s, CommandKind::VoteRoute, 0).status.ok());
    const auto before = im::RouteVoteLine(*g.host);
    CHECK(before.find("P" + std::to_string(seat + 1) + " -") != std::string::npos);
    auto route = im::RunView(*g.host, seat, 402);
    REQUIRE(route);
    REQUIRE(route->phase == im::Phase::Route);
    route->epoch = 55;
    route->revision = 7;
    const im::Action back{55, 7, 1, im::Kind::ReturnToShop, 0, 0};
    REQUIRE(im::AllowsAction(*route, back));
    const auto member = static_cast<std::uint8_t>(seat);
    const rmre5::online_inventory::Binding host{0, member, 9, 17, 55}, owner{member, 0, 17, 9, 55};
    im::wire::Packet packet{};
    im::wire::ActionInbox actions;
    REQUIRE(im::wire::EncodeAction(owner, back, packet));
    REQUIRE(actions.Accept(host, packet));
    REQUIRE(actions.Latest() == back);
    REQUIRE(g.Do(seat, CommandKind::ReturnToShop).status.ok());
    CHECK(g.host->ApplyCommand({seat, g.revision[seat], CommandKind::ReturnToShop, 0}).duplicate);
    CHECK(im::RouteVoteLine(*g.host) == before);
    for (int s = 0; s < players; ++s) {
        const auto view = im::RunView(*g.host, s, 403);
        REQUIRE(view);
        CHECK(view->phase == (s == seat ? im::Phase::Shop : im::Phase::Waiting));
        if (s != seat) CHECK(g.host->RouteVoteForSeat(s) == 0);
    }
    REQUIRE(g.Do(seat, CommandKind::LeaveShop).status.ok());
    CHECK(im::RouteVoteLine(*g.host) == before);
    REQUIRE(g.Do(seat, CommandKind::VoteRoute, 0).status.ok());
    CHECK_FALSE(g.Do(seat, CommandKind::ReturnToShop).status.ok());
}

TEST_CASE("four players: a pair's GIVE still goes to the partner", "[online][online_run][coop]") {
    Group g(2);
    g.ToShop();
    const std::int64_t before = g.host->SeatSupplies(1);
    if (g.host->SeatSupplies(0) >= kGiveNaira) {
        REQUIRE(g.Do(0, CommandKind::GiveNaira).status.ok());
        CHECK(g.host->SeatSupplies(1) == before + kGiveNaira);
    }
    CHECK(g.host->GiveTarget(0, 0) == 1);
    CHECK(g.host->GiveTarget(1, 0) == 0);
    CHECK(g.host->GiveTarget(0, 2) == 1);
    CHECK(g.host->GiveTarget(0, 3) == -1);  // a pair has no third seat
}

TEST_CASE("four players: the heartbeat to each guest carries that guest's own numbers", "[online][online_run][coop]") {
    Group g(4);
    // Mid-fight, the guests' kills uneven: seat 1 one, seat 3 two, seat 2 none.
    std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}, {2, {200, 0, 0}}, {3, {300, 0, 0}}};
    const std::array<int, 3> killers{1, 3, 3};
    std::size_t killed = 0;
    double now = 2.0;
    for (; now < 200.0 && killed < killers.size(); ++now) {
        for (const auto& spawn : g.host->Tick(now, spots)) {
            REQUIRE(g.host->Spawned(spawn.ticket));
            if (killed >= killers.size()) continue;
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = spawn.unit_class;
            REQUIRE(g.host->Killed(spawn.ticket, killers[killed++], kill).counted);
        }
    }
    REQUIRE(killed == killers.size());
    REQUIRE(g.host->active());
    const auto& arena = g.host->controller()->state().arenas.back();
    REQUIRE(arena.seat_kills[1] == 1);
    REQUIRE(arena.seat_kills[2] == 0);
    REQUIRE(arena.seat_kills[3] == 2);
    for (int recipient = 1; recipient < 4; ++recipient) {
        INFO(recipient);
        const auto hud = g.host->CombatHud(now, recipient);
        REQUIRE(hud);
        CHECK(hud->guestSupplies == g.host->SeatSupplies(recipient));
        CHECK(hud->supplies == g.host->SeatSupplies(0));
        // The two wire seats: the host's, then the recipient's own.
        CHECK(hud->seats[0].creditedKills == static_cast<std::uint32_t>(arena.seat_kills[0]));
        CHECK(hud->seats[1].creditedKills == static_cast<std::uint32_t>(arena.seat_kills[static_cast<std::size_t>(recipient)]));
        CHECK(g.host->EarnedHealHp(recipient)[1] == 0u);
    }
    CHECK_FALSE(g.host->CombatHud(now, 0));  // the host's own is no heartbeat's
    CHECK_FALSE(g.host->CombatHud(now, 4));
}

TEST_CASE("four players: the team box has 24 places for three or four, a pair's 16", "[online][online_run][coop]") {
    Group pair(2), three(3), four(4);
    CHECK(pair.host->BoxSlots() == 16);
    CHECK(three.host->BoxSlots() == 24);
    CHECK(four.host->BoxSlots() == 24);
}

TEST_CASE("four players: a stop's vote waits for every seat, the most votes win", "[online][coop]") {
    rmre5::online_stops::StopVote vote;
    vote.SetSeats(4);
    vote.Open(1);
    CHECK(vote.Record(0, 1, 2, 3, true) == rmre5::online_stops::Refusal::None);
    CHECK(vote.Record(1, 1, 2, 3, true) == rmre5::online_stops::Refusal::None);
    CHECK(vote.Record(2, 1, 0, 3, true) == rmre5::online_stops::Refusal::None);
    CHECK_FALSE(vote.Resolved());
    CHECK(vote.Record(4, 1, 0, 3, true) == rmre5::online_stops::Refusal::NotOpen);  // no fifth seat
    CHECK(vote.Record(3, 1, 1, 3, true) == rmre5::online_stops::Refusal::None);
    REQUIRE(vote.Resolved());
    CHECK(*vote.Resolved() == 2);
    CHECK_FALSE(vote.Drawn());
    CHECK(vote.Votes() == std::array<int, 4>{2, 2, 0, 1});
    // Two against two: drawn between them.
    std::set<int> drawn;
    for (int i = 0; i < 100; ++i) {
        rmre5::online_stops::StopVote tie;
        tie.SetSeats(4);
        tie.Open(1);
        for (int s = 0; s < 4; ++s) REQUIRE(tie.Record(s, 1, s % 2, 3, true) == rmre5::online_stops::Refusal::None);
        REQUIRE(tie.Resolved());
        CHECK(tie.Drawn());
        drawn.insert(*tie.Resolved());
    }
    CHECK(drawn == std::set<int>{0, 1});
    // Who hands over the item: a seat that voted for the choice and holds it, the host's first.
    CHECK(rmre5::online_stops::Giver({1, 0, 1, 1}, 1, {false, true, false, true}) == 3);
    CHECK(rmre5::online_stops::Giver({1, 0, 1, 1}, 1, {false, true, false, false}) == -1);
    // A pair's: both in, as before.
    rmre5::online_stops::StopVote two;
    two.Open(2);
    CHECK(two.Record(0, 2, 1, 3, true) == rmre5::online_stops::Refusal::None);
    CHECK(two.Record(2, 2, 1, 3, true) == rmre5::online_stops::Refusal::NotOpen);
    CHECK(two.Record(1, 2, 1, 3, true) == rmre5::online_stops::Refusal::None);
    REQUIRE(two.Resolved());
    CHECK(*two.Resolved() == 1);
    CHECK_FALSE(two.Drawn());
}

TEST_CASE("group shop sends all 24 entries to one owner and verifies the GIVE recipient", "[online][coop]") {
    namespace im = rmre5::online_intermission;
    const int players = GENERATE(3, 4);
    Group g(players);
    g.ToShop();
    for (int i = 0; i < 24; ++i) REQUIRE(g.host->StoreInBox(i % players, 0x0201, i + 1));
    CHECK_FALSE(g.host->StoreInBox(0, 0x0201, 25));
    const auto seat = static_cast<std::uint8_t>(players - 1);
    auto view = im::RunView(*g.host, seat, 402);
    REQUIRE(view);
    view->epoch = 55;
    view->revision = 7;
    const rmre5::online_inventory::Binding host{0, seat, 9, 17, 55}, owner{seat, 0, 17, 9, 55}, other{1, 0, 18, 9, 55};
    im::wire::ViewPackets packets{};
    REQUIRE(im::wire::EncodeView(host, *view, packets));
    auto inbox = std::make_unique<im::wire::ViewInbox>();
    CHECK_FALSE(inbox->Accept(other, packets.front()));
    for (auto it = packets.rbegin(); it != packets.rend(); ++it) REQUIRE(inbox->Accept(owner, *it));
    REQUIRE(inbox->Latest());
    const auto& received = *inbox->Latest();
    CHECK(received == *view);
    CHECK(received.players == players);
    CHECK(received.recipient == seat);
    for (int i = 0; i < players; ++i) CHECK(received.balances[i] == static_cast<std::uint64_t>(g.host->SeatSupplies(i)));
    auto ballot = received;
    ballot.routeVotes[players - 1] = 3;
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(ballot, body));
    CHECK(body[im::wire::kGroupOffset + 5 + players - 1] == 3);
    ballot.routeVotes[players - 1] = 255;
    CHECK_FALSE(im::wire::EncodeBody(ballot, body));
    ballot = received;
    ballot.busy |= static_cast<std::uint8_t>(1u << players);
    CHECK_FALSE(im::wire::EncodeBody(ballot, body));
    REQUIRE(received.boxCount == 24);
    CHECK(received.box.back().count == 24);
    REQUIRE(inbox->Accept(owner, packets.front()));
    view->revision = 6;
    REQUIRE(im::wire::EncodeView(host, *view, packets));
    CHECK_FALSE(inbox->Accept(owner, packets.back()));

    im::Action give{55, 7, 1, im::Kind::Give, 2};
    REQUIRE(im::AllowsAction(received, give));
    im::wire::Packet packet{};
    im::wire::ActionInbox actions;
    REQUIRE(im::wire::EncodeAction(owner, give, packet));
    REQUIRE(actions.Accept(host, packet));
    REQUIRE(actions.Accept(host, packet));
    CHECK(actions.Latest() == give);
    give.choice = 1;
    REQUIRE(im::wire::EncodeAction(owner, give, packet));
    CHECK_FALSE(actions.Accept(host, packet));
    give.choice = 0;
    CHECK_FALSE(im::AllowsAction(received, give));
    give.choice = static_cast<std::uint8_t>(seat + 1);
    CHECK_FALSE(im::AllowsAction(received, give));
    give.choice = static_cast<std::uint8_t>(players + 1);
    CHECK_FALSE(im::AllowsAction(received, give));
}

TEST_CASE("group rewards wait for every independent receipt, even with repeated intent IDs", "[online][online_results_bridge][coop]") {
    namespace stage = rmre5::online_stage;
    namespace net = rmre5::netprobe;
    namespace reward = rmre5::online_reward;
    struct Transport final : stage::ResultsTransport {
        std::array<std::uint8_t, 4> members{7, 1, 13, 4};
        std::array<int, 3> offered{}, paid{};
        int waiting = 0;
        bool Live(std::uint64_t epoch, std::uint8_t host, std::uint8_t guest) override {
            return epoch == 312 && host == members[0] && guest == members[net::CurrentPeer() + 1];
        }
        bool Arm(std::uint64_t) override { return true; }
        bool Supports(const reward::Offer&) override { return true; }
        bool AckResults(std::uint64_t id) override { return id == 42; }
        bool Offer(std::uint64_t, const std::array<reward::Offer, reward::kMaxChoices>&, std::uint8_t count, std::uint32_t) override {
            ++offered[net::CurrentPeer()];
            return count > 0;
        }
        bool BeginDelivery(int seat, const reward::Offer&, const RunSnapshot&, const std::optional<rmre5::online_run::GrantBatch>&,
                           std::uint32_t& rev) override {
            rev = 2;
            return !seat || net::CurrentPeer() == seat - 1;
        }
        stage::Delivery PollDelivery(int seat, std::uint32_t) override {
            return seat == waiting ? stage::Delivery::Pending : stage::Delivery::Confirmed;
        }
        bool AckChoice(std::uint64_t offer, std::uint64_t id) override {
            ++paid[net::CurrentPeer()];
            return offer == 990 && id == 72;
        }
    } wire;
    const int players = GENERATE(3, 4);
    Group g(players);
    g.ClearFirst(false);
    stage::Coordinator gate(312, wire.members, players);
    for (int s = 0; s < players; ++s)
        REQUIRE(gate.Peer({312, 1, stage::PeerKind::Ready, s}, wire.members[s]) == stage::Result::Applied);
    REQUIRE(gate.Control({312, 1, stage::ControlKind::RunCreated}, 7) == stage::Result::Applied);
    for (int s = 0; s < players; ++s) {
        REQUIRE(gate.Control({312, gate.NextControl(), stage::ControlKind::LoadoutIssued, s, 1}, 7) == stage::Result::Applied);
        REQUIRE(gate.Peer({312, 2, stage::PeerKind::LoadoutResult, s, 1}, wire.members[s]) == stage::Result::Applied);
    }
    rmre5::online_stage_ui::HostCoordinator ui;
    auto bridge = std::make_unique<stage::ResultsBridge>(312, 7, 1, 990, *g.host, gate, ui, wire);
    REQUIRE(bridge->Begin(401, "Arena cleared"));
    CHECK_FALSE(bridge->Ready(players, 42));
    ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
    REQUIRE(bridge->Ready(0));
    for (int s = players - 1; s >= 1; --s) {
        REQUIRE(bridge->Ready(s, 42));
        REQUIRE(bridge->Ready(s, 42));
        CHECK_FALSE(bridge->Ready(s, 43));
    }
    REQUIRE(bridge->PublishOffers(402));
    ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
    REQUIRE(bridge->Choose(0, 0, 0, 403));
    for (int s = 1; s < players; ++s) {
        CHECK(wire.offered[s - 1] == 1);
        REQUIRE(bridge->Choose(s, 0, 72, 403));
        REQUIRE(bridge->Choose(s, 0, 72, 403));
        CHECK_FALSE(bridge->Choose(s, 0, 73, 403));
    }
    wire.waiting = players - 1;
    REQUIRE(bridge->ServiceDelivery());
    CHECK(gate.phase() == stage::Phase::RewardDelivery);
    CHECK(gate.GrantPending(wire.waiting));
    CHECK(wire.paid[wire.waiting - 1] == 0);
    wire.waiting = -1;
    REQUIRE(bridge->ServiceDelivery());
    REQUIRE(bridge->ServiceDelivery());
    CHECK(gate.phase() == stage::Phase::Complete);
    CHECK(net::CurrentPeer() == 0);
    for (int s = 1; s < players; ++s) CHECK(wire.paid[s - 1] == 1);
}

TEST_CASE("Each final report carries its own recipient's shopping and curses", "[online][coop]") {
    struct Shopping {
        bool SeatBought(int seat) const { return seat == 3; }
        int SeatCurses(int seat) const { return seat + 1; }
    } shopping;
    for (int seat = 1; seat <= 3; ++seat) {
        rmre5::online_screens::RunEnd report;
        report.known = true;
        rmre5::online_screens::AddSeats(report, shopping, seat);
        CHECK(report.curses[0] == 1);
        CHECK(report.curses[1] == seat + 1);
        CHECK(report.bought == (seat == 3 ? 2 : 0));
    }
}

TEST_CASE("group contract preview follows the charged shares with a short wallet", "[online][coop][own_wallets]") {
    const int players = GENERATE(3, 4);
    RunState st;
    st.own_wallets = true;
    st.active_seat = 0;
    st.supplies = Ledger(5000);
    st.seats.resize(players);
    for (int i = 1; i < players; ++i) st.seats[i].supplies = Ledger(i == 1 ? 50 : 2000);
    StopChoice c;
    c.cost_naira = players * 1000 + 1;
    c.odds = "No hits";
    const auto shares = TeamCostShares(st, players, c.cost_naira);
    REQUIRE(shares.size() == static_cast<std::size_t>(players));
    CHECK(shares[0] == 1951);
    CHECK(shares[1] == 50);
    CHECK(shares.back() == 1000);
    CHECK(rmre5::online_intermission::StopChoiceDetail(c, true, false, shares[1]) ==
          "Team " + std::to_string(c.cost_naira) + " / You 50 Naira, No hits");
}

TEST_CASE("group startup reports one loading guest in seat order, even when P4 is polled first", "[online][coop]") {
    rmre5::netprobe::ArenaExchangeStatus status;
    status.CheckLoadingGuest(2, false);
    status.CheckLoadingGuest(0, true);
    CHECK(status.loadingGuest == 3);
    status.CheckLoadingGuest(1, false);
    CHECK(status.loadingGuest == 2);
    status = {};
    status.CheckLoadingGuest(0, true);
    status.CheckLoadingGuest(1, true);
    CHECK(status.loadingGuest == -1);
}

TEST_CASE("a missing native player is identified before any ready packets arrive", "[online][coop]") {
    rmre5::online_roster::Group group;
    group.players = 4;
    CHECK(group.MissingPlayer(0x7) == 3);
    CHECK(group.MissingPlayer(0x9) == 1);
    CHECK(group.MissingPlayer(0xe) == 0);
    group.players = 3;
    CHECK(group.MissingPlayer(0x7) == -1);
    CHECK(group.MissingPlayer(0x3) == 2);
    group.players = 2;
    CHECK(group.MissingPlayer(0x1) == -1);
}

#include "../adapters/re5/src/online_squad.h"

TEST_CASE("group kit messages bind identity, arena and increasing serial", "[online][squad]") {
    using namespace rmre5::squad;
    Row host, other;
    host.seq = 1;
    host.skill = "RDY"; host.curses = "A|B";
    host.rewards[3] = "PENDING  Herbs";
    host.taken[23] = 4;
    auto msg = host.Encode(9,0);
    CHECK_FALSE(other.Read(msg,8,0,4));
    CHECK_FALSE(other.Read(msg,9,1,4));
    CHECK_FALSE(other.Read(msg,9,0,3));
    CHECK_FALSE(other.Read(msg+"x",9,0,4));
    CHECK_FALSE(other.Read(msg.substr(0,msg.size()-1),9,0,4));
    CHECK(other.Read(msg,9,0,4));
    CHECK(other.taken[23] == 4);
    CHECK(other.curses == "A B");
    CHECK(other.rewards[3] == host.rewards[3]);
    CHECK_FALSE(other.Read(msg,9,0,4));
}
TEST_CASE("group ammo needs a reservation and one debit per successful delivery", "[online][squad]") {
    using namespace rmre5::squad;
    Hands sender, recipient;
    Row a,b;
    int bagA=3,bagB=0;
    auto yes=[](int){return true;};
    auto put=[&](int){++bagB;return true;};
    auto send=[&] { return sender.Send(a,2,b,[&](int){--bagA;return true;},[&](int){++bagA;return true;}); };
    CHECK_FALSE(sender.Offer(a,2,2,0x201,4));
    CHECK_FALSE(sender.Offer(a,2,3,0x205,4));
    REQUIRE(sender.Offer(a,2,3,0x201,4));
    auto forged=a.gift; forged.debited=1;
    recipient.Receive(b,3,2,forged,4,yes,put);
    CHECK(bagB==0);
    send();
    CHECK(bagA==3);
    recipient.Receive(b,3,2,a.gift,4,yes,put);
    send(); send();
    CHECK(bagA==2);
    auto committed=a.gift;
    recipient.Receive(b,3,2,committed,4,yes,put);
    recipient.Receive(b,3,2,committed,4,yes,put);
    CHECK(bagB==1);
    CHECK(send()=="AMMO DELIVERED");
    REQUIRE(sender.Offer(a,2,3,0x203,4));
    recipient.Receive(b,3,2,a.gift,4,yes,put);
    send();
    CHECK(bagA==1);
    recipient.Receive(b,3,2,a.gift,4,[](int){return false;},put);
    recipient.Receive(b,3,2,a.gift,4,yes,put);
    send(); send();
    CHECK(bagA==2);
    CHECK(bagB==1);
}
TEST_CASE("group help interrupts a taunt and resumes queued calls", "[online][squad]") {
    rmre5::squad::Calls calls;
    calls.Push(1,false,1); calls.Tick(1);
    calls.Push(3,true,1.3); calls.Tick(1.3);
    CHECK(calls.active.seat==3);
    calls.Tick(3.4);
    CHECK(calls.active.seat==1);
}
