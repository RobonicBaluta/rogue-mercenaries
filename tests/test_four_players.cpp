// Four players online (desk 4-player-online-coop, the workshop https://claude.ai/artifact/NWZbF5oDz3gNQxzg8LB9CL, answered
// 2026-12-29): a group of three or four in the host's run (HostSession), every seat's own Naira, votes, GIVE and results. A pair's
// run is the online tests' own.
#include <catch_amalgamated.hpp>

#include <array>
#include <memory>
#include <set>
#include <vector>

#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stop_vote.h"
#include "test_support.h"

using namespace rm;
using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;
using rmre5::online_run::kGiveNaira;
using rmre5::online_run::Player;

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
    void ClearFirst() {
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
        REQUIRE(host->FinishArena(401.0).ok());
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
        // Every seat's purse the same share of the start (own wallets): the start split between everyone.
        for (int s = 1; s < players; ++s) CHECK(g.host->SeatSupplies(s) == g.host->SeatSupplies(0));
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
    CHECK(three.host->SeatSupplies(0) == start / 3 - spent);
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
    // Three for the first route, one for the second: the most votes win, never drawn.
    REQUIRE(g.Do(0, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(g.Do(3, CommandKind::VoteRoute, 1).status.ok());
    REQUIRE(g.Do(1, CommandKind::VoteRoute, 0).status.ok());
    CHECK_FALSE(g.host->ResolvedRouteVote());  // one still to vote
    REQUIRE(g.Do(2, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(g.host->ResolvedRouteVote());
    CHECK(*g.host->ResolvedRouteVote() == 0);
    CHECK(g.host->controller()->state().route_chosen);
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
