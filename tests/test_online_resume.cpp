// Continuing an online run together after a drop (M11b B9; 2026-11-30, the user: "maybe a way to continue playing the same
// run together after someone dropped instead of playing alone"): the host's session saves the run between arenas and a new
// session goes on from it.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;

namespace {
std::unique_ptr<HostSession> NewSession(const std::shared_ptr<const Content>& content) {
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    return host;
}

void Order(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

// The arena played to its end, both players through results, rewards and the shop, the vote resolved: between arenas.
void PlayToVote(HostSession& host, double& now) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host.ResolvedRouteVote());
}
}  // namespace

TEST_CASE("An online run saved between arenas goes on from there in a new session, both players and the team box with it",
          "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    CHECK_FALSE(host->SaveResume());  // in the arena: no save point
    double now = 2.0;
    PlayToVote(*host, now);
    // The team box holds something (the vote ended the shop; it was stored while shopping in play, here directly).
    const auto& before = host->controller()->state();
    const int nextStage = host->controller()->PlannedMapKey();
    const auto supplies = before.supplies.balance();
    const auto runId = before.run_id;
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    CHECK(saved->find("\"run\"") != std::string::npos);

    // The partner dropped; later both choose CONTINUE: a new session from the save, at arena 2 on the voted map.
    auto again = NewSession(loaded.content);
    REQUIRE(again->Resume(*saved, 500.0).ok());
    REQUIRE(again->active());
    const auto& after = again->controller()->state();
    CHECK(after.run_id == runId);
    CHECK(after.arena_index == 2);
    CHECK(again->controller()->SeatCount() == 2);
    CHECK(again->controller()->PlannedMapKey() == nextStage);
    CHECK(after.supplies.balance() == supplies);
    CHECK(after.character_id == "chris");
    REQUIRE(after.seats.size() >= 2);
    CHECK(after.seats[1].character_id == "sheva");
    CHECK(after.seats[1].skin_id == "sheva_bsaa");
    CHECK(again->remaining() > 0);
    // The arena plays as any other.
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    std::vector<SpawnRequest> spawns;
    for (double t = 501.0; t < 540.0 && spawns.empty(); t += 1.0) spawns = again->Tick(t, players);
    CHECK_FALSE(spawns.empty());
    // A second Resume on a running session, and a save that cannot be read, are refused.
    CHECK_FALSE(again->Resume(*saved, 600.0).ok());
    auto broken = NewSession(loaded.content);
    CHECK_FALSE(broken->Resume("{\"run\": 3}", 1.0).ok());
}

TEST_CASE("The team box comes back with a resumed online run", "[online][online_resume][online_box]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    // To the shop: results and rewards, then two things in the box, then the vote.
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host->remaining(); now += 1.0) {
        for (const auto& request : host->Tick(now, players)) {
            REQUIRE(host->Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host->Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    REQUIRE(host->StoreInBox(0, 0x0201, 30));
    REQUIRE(host->StoreInBox(1, 0x0301, 1));
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::VoteRoute, 0);
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    auto again = NewSession(loaded.content);
    REQUIRE(again->Resume(*saved, 500.0).ok());
    REQUIRE(again->TeamBox().size() == 2);
    CHECK(again->TeamBox()[0].item == 0x0201);
    CHECK(again->TeamBox()[0].count == 30);
    CHECK(again->TeamBox()[1].item == 0x0301);
    CHECK(again->TeamBox()[0].id != again->TeamBox()[1].id);
}

TEST_CASE("A resumed online run goes on only on the arena it was saved before", "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    PlayToVote(*host, now);
    const int next = host->controller()->PlannedMapKey();
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    auto elsewhere = NewSession(loaded.content);
    CHECK_FALSE(elsewhere->Resume(*saved, 500.0, next == 0 ? 1 : 0).ok());
    auto there = NewSession(loaded.content);
    REQUIRE(there->Resume(*saved, 500.0, next).ok());
    // The budget helper agrees with the session it stands for.
    const auto budget = ResumedArenaBudget(loaded.content, Profile{}, Capabilities::All(), rmre5::online_maps::ArenaPool(*loaded.content),
                                           {"uEm10"}, false, *saved, next, 500.0);
    REQUIRE(budget);
    CHECK(static_cast<int>(*budget) == there->remaining());
}

// The online run's profile carries the host's bosses beaten: Uroboros Wesker beaten opens elites from arena 2. A session
// makes them only when its arena plays them (HostSession::SetElites, M11b B6 2026-11-30: the adapter's online_elites);
// without it none, as before.
TEST_CASE("Online runs have elites only when the session plays them", "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& el = loaded.content->economy().elites;
    REQUIRE(el.chance > 0.0);
    Profile beaten;
    beaten.stats.bosses_beaten.insert(el.unlock);
    HostSession host(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(host.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    PlayToVote(host, now);
    const auto saved = host.SaveResume();
    REQUIRE(saved);
    const int next = host.controller()->PlannedMapKey();
    REQUIRE(host.BeginNextArena(next, now + 1.0).ok());
    REQUIRE(host.controller()->state().arena_index >= el.from_arena);
    REQUIRE(host.controller()->director());
    CHECK(host.controller()->director()->elite_chance() == 0.0);
    // A resumed one neither.
    HostSession again(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(again.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(again.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(again.Resume(*saved, 600.0).ok());
    REQUIRE(again.controller()->director());
    CHECK(again.controller()->director()->elite_chance() == 0.0);
    // With them on: the same profile, the same arena, elites by its chance; resumed too, and the budget's scratch session.
    HostSession on(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(on.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(on.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(on.SetElites(true).ok());
    REQUIRE(on.Resume(*saved, 600.0).ok());
    REQUIRE(on.controller()->director());
    CHECK(on.controller()->director()->elite_chance() > 0.0);
    CHECK_FALSE(on.SetElites(false).ok());  // not once started
    CHECK(ResumedArenaBudget(loaded.content, OnlineRunProfile(beaten), Capabilities::All(),
                             rmre5::online_maps::ArenaPool(*loaded.content), {"uEm10"}, false, *saved, -1, 600.0, true)
              .has_value());
    HostSession fresh(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(fresh.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(fresh.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(fresh.SetElites(true).ok());
    REQUIRE(fresh.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double later = 2.0;
    PlayToVote(fresh, later);
    REQUIRE(fresh.BeginNextArena(fresh.controller()->PlannedMapKey(), later + 1.0).ok());
    REQUIRE(fresh.controller()->director());
    CHECK(fresh.controller()->director()->elite_chance() > 0.0);
    // The same profile offline: elites at that arena.
    test::Harness offline(loaded.content, beaten);
    REQUIRE(offline.rc.StartRun("chris", 5).ok());
    double t = 0.0;
    for (int arena = 1; arena < el.from_arena; ++arena) {
        offline.rc.SetMapStage(-1);  // a plain arena to get through (no director)
        test::ClearArena(offline.rc, t);
        REQUIRE(offline.rc.ContinueToRewards().ok());
        REQUIRE(offline.rc.ChooseReward(0).ok());
        REQUIRE(offline.rc.LeaveShop().ok());
        REQUIRE(offline.rc.ChooseRoute(0).ok());
        t += 100.0;
    }
    offline.rc.SetMapStage(loaded.content->maps().front().stage);  // a Mercenaries map: its director
    REQUIRE(offline.rc.BeginArena(t).ok());
    REQUIRE(offline.rc.director());
    CHECK(offline.rc.director()->elite_chance() > 0.0);
}
