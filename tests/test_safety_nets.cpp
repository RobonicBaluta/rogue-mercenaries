// The four safety nets that catch a stuck run (safety_nets.h; the Smaller Improvements workshop, 2026-12-09: "move into code
// the tests can run"), the rescues' log line and event, and the offline director giving up on spawns that keep failing.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "../adapters/re5/src/resource_heap_plan.h"
#include "../adapters/re5/src/safety_nets.h"
#include "rm/run_controller.h"
#include "test_support.h"

using namespace rmre5;
using namespace rmre5::safetynets;

namespace {

StageChangeSeen Seen(int generation, double waited, int timerState = 0, int mercPhase = 1, bool fromMatch = true) {
    StageChangeSeen s;
    s.generation = generation;
    s.waited = waited;
    s.sameMatch = true;
    s.fromMatch = fromMatch;
    s.timerRecent = true;
    s.timerState = timerState;
    s.mercPhase = mercPhase;
    return s;
}

std::string Text(const rm::Event& e, std::string_view key) {
    const rm::FieldValue* v = e.Find(key);
    return v != nullptr && std::holds_alternative<std::string>(*v) ? std::get<std::string>(*v) : std::string();
}

std::int64_t Int(const rm::Event& e, std::string_view key) {
    const rm::FieldValue* v = e.Find(key);
    return v != nullptr && std::holds_alternative<std::int64_t>(*v) ? std::get<std::int64_t>(*v) : -1;
}

const rm::Event* Last(const rm::MemorySink& sink, rm::EventType type) {
    for (auto it = sink.events.rbegin(); it != sink.events.rend(); ++it) {
        if (it->type == type) return &*it;
    }
    return nullptr;
}

constexpr const char* kWaveMap = R"({"schema_version": 1, "maps": [
  {"id": "fail_map", "name": "Fail Map", "stage": 4, "max_alive": 4, "min_player_distance": 500,
   "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm10", "weight": 1}]}]})";

constexpr const char* kBossMap = R"({"schema_version": 1, "maps": [
  {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";

std::shared_ptr<const rm::Content> WithMaps(const char* maps) {
    rm::ContentSources src = rm::test::FixtureSources();
    src.maps = maps;
    return rm::test::Load(src);
}

rm::KillOutcome KillUnit(rm::RunController& rc, const std::string& id, double now) {
    rm::KillEvent k;
    k.now = now;
    k.by_player = true;
    k.enemy_id = id;
    return rc.OnEnemyKilled(k);
}

// The first `make` spawns the director asks for are made, every later one refused: as DriveDirector's NoteSpawnFailure, the
// director gives up once the setbacks say so (and writes off a failure after that too). Returns what was written off.
int FailSpawns(rm::RunController& rc, std::vector<std::string>& made, std::size_t make, double& now) {
    SpawnSetbacks setbacks;
    bool gaveUp = false;
    int off = 0;
    for (; now < 120.0 && !gaveUp; now += 1.0) {
        for (const rm::SpawnRequest& r : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
            if (made.size() < make) {
                made.push_back("u" + std::to_string(r.ticket));
                rc.DirectorSpawned(r.ticket, made.back());
                continue;
            }
            rc.DirectorSpawnFailed(r.ticket);
            if (!setbacks.Fail(now) && !gaveUp) continue;
            off += rc.DirectorGiveUp(now, "6 spawns failed within 30 s");
            gaveUp = true;
        }
    }
    return off;
}

}  // namespace

// ---- The rescues' names and line --------------------------------------------------------------------------------------

TEST_CASE("Every rescue has its own name and one log line: rescue: <net>: <why>", "[safety-nets]") {
    std::set<std::string_view> names;
    for (const Net net : kNets) {
        const std::string_view name = NetName(net);
        CHECK(name != "unknown");
        CHECK(names.insert(name).second);
    }
    CHECK(names.size() == std::size(kNets));
    CHECK(RescueLine(Net::StageChange, "still the old match after 30 s") == "rescue: stage_change: still the old match after 30 s");
    CHECK(RescueLine(Net::SpawnGiveUp, "") == "rescue: spawn_give_up: no reason given");
    CHECK(RescueLine(Net::FellOut, "uEm30 fell out of the map") == "rescue: fell_out: uEm30 fell out of the map");
    // The reasons a rescue that leaves the match gives SuspendRun are none of a pause quit's.
    CHECK(kStageChangeStuck != kMatchLeft);
    CHECK(kSaveAndLeave != kMatchLeft);
    CHECK(kMatchRestarted != kMatchLeft);
}

// ---- 1. The stage change (4a7210d asked again, 3f9d1c3 the time-up sent again, 159142a the leave at 30 s) ---------------

TEST_CASE("A stage change the game does not take is asked again from 6 s, every 5 s, three times", "[safety-nets]") {
    StageChangeWatch w;
    CHECK_FALSE(StepStageChange(w, Seen(1, 5.9)).askAgain);
    CHECK(StepStageChange(w, Seen(1, 6.0)).askAgain);
    CHECK_FALSE(StepStageChange(w, Seen(1, 6.5)).askAgain);
    CHECK_FALSE(StepStageChange(w, Seen(1, 10.9)).askAgain);
    CHECK(StepStageChange(w, Seen(1, 11.0)).askAgain);
    CHECK(StepStageChange(w, Seen(1, 16.0)).askAgain);
    CHECK_FALSE(StepStageChange(w, Seen(1, 21.0)).askAgain);  // three times only
    CHECK(w.asked == kAsks);
    // A new match came: nothing is asked.
    StageChangeSeen gone = Seen(1, 25.0);
    gone.sameMatch = false;
    const StageChangeStep none = StepStageChange(w, gone);
    CHECK_FALSE(none.askAgain);
    CHECK_FALSE(none.sendAgain);
    CHECK_FALSE(none.leave);
}

TEST_CASE("A time-up the game dropped (state 1, phase not 2 or 3) is sent again, not asked again", "[safety-nets]") {
    CHECK(ResendTimeUp(true, 1, 1));
    CHECK_FALSE(ResendTimeUp(true, 1, 2));  // taken
    CHECK_FALSE(ResendTimeUp(true, 1, 3));
    CHECK_FALSE(ResendTimeUp(true, 0, 1));  // still counting down: asked again instead
    CHECK_FALSE(ResendTimeUp(false, 1, 1));
    StageChangeWatch w;
    const StageChangeStep step = StepStageChange(w, Seen(1, 6.0, 1, 1));
    CHECK(step.sendAgain);
    CHECK_FALSE(step.askAgain);
    CHECK_FALSE(StepStageChange(w, Seen(1, 7.0, 1, 2)).sendAgain);
}

TEST_CASE("Still the old match 30 s after a stage change: the run is suspended and the match left, once", "[safety-nets]") {
    StageChangeWatch w;
    CHECK_FALSE(StepStageChange(w, Seen(1, 29.9)).leave);
    CHECK(StepStageChange(w, Seen(1, 30.0)).leave);
    CHECK_FALSE(StepStageChange(w, Seen(1, 31.0)).leave);
    CHECK_FALSE(StepStageChange(w, Seen(1, 60.0)).leave);
}

TEST_CASE("A second stuck stage change in the same session is rescued as the first was", "[safety-nets]") {
    // Before 2026-12-09 the leave stayed spent until a new match came during a stage change.
    StageChangeWatch w;
    CHECK(StepStageChange(w, Seen(1, 30.0)).leave);
    CHECK(StepStageChange(w, Seen(2, 6.0)).askAgain);  // the next transition's own asks
    CHECK(StepStageChange(w, Seen(2, 30.0)).leave);
}

TEST_CASE("CONTINUE RUN's wait at the menus (a co-op lobby) is never left by the stage change's net", "[safety-nets]") {
    StageChangeWatch w;
    CHECK_FALSE(StepStageChange(w, Seen(1, 30.0, 0, 1, false)).leave);
    CHECK_FALSE(StepStageChange(w, Seen(1, 300.0, 0, 1, false)).leave);
}

// ---- 2. The run's end (37dc9f7) ------------------------------------------------------------------------------------------

namespace {
// The mod's own match flag, the generation, and the game's match object (updating, its countdown's state, the phase).
RunOverSeen RunSeen(bool inMatch, int generation, bool timerRecent = false, int timerState = -1, int mercPhase = -1) {
    RunOverSeen s;
    s.inMatch = inMatch;
    s.generation = generation;
    s.timerRecent = timerRecent;
    s.timerState = timerState;
    s.mercPhase = mercPhase;
    return s;
}
}  // namespace

TEST_CASE("A run's end the game does not take is asked again three times, then the match leaves at 25 s", "[safety-nets]") {
    RunOverWatch w = WatchRunOver(7, 100.0);
    CHECK_FALSE(StepRunOver(w, RunSeen(true, 7), 105.0).askAgain);
    CHECK(StepRunOver(w, RunSeen(true, 7), 106.0).askAgain);
    CHECK(StepRunOver(w, RunSeen(true, 7), 111.0).askAgain);
    CHECK(StepRunOver(w, RunSeen(true, 7), 116.0).askAgain);
    CHECK_FALSE(StepRunOver(w, RunSeen(true, 7), 121.0).askAgain);
    CHECK_FALSE(StepRunOver(w, RunSeen(true, 7), 124.9).leave);
    const RunOverStep leave = StepRunOver(w, RunSeen(true, 7), 125.0);
    CHECK(leave.leave);
    CHECK(leave.waited == Catch::Approx(25.0));
    CHECK_FALSE(StepRunOver(w, RunSeen(true, 7), 130.0).leave);
    const RunOverStep ended = StepRunOver(w, RunSeen(false, 7), 131.0);
    CHECK(ended.ended);
    CHECK(ended.lateEnd);
    CHECK_FALSE(w.active);
}

TEST_CASE("A run's end the game takes at once needs no rescue", "[safety-nets]") {
    RunOverWatch w = WatchRunOver(3, 0.0);
    const RunOverStep step = StepRunOver(w, RunSeen(true, 4), 1.0);  // another match: over
    CHECK(step.ended);
    CHECK_FALSE(step.lateEnd);
    CHECK_FALSE(StepRunOver(w, RunSeen(true, 4), 30.0).leave);  // not watching any more
}

TEST_CASE("A run's end whose countdown is at 0 is watched while the game's match object still runs (the boulder, 2026-12-09)",
          "[safety-nets]") {
    // The tester's Uroboros Wesker: FINISH, the countdown forced to 0 (the mod's "match ended" at once), the time-up sent and
    // dropped for a player "in death" (state 1, phase 1); the match ran on behind the Volcano's boulder camera until Alt+F4.
    RunOverWatch w = WatchRunOver(5, 0.0);
    CHECK_FALSE(StepRunOver(w, RunSeen(false, 5, true, 1, 1), 0.1).ended);
    CHECK(w.active);
    CHECK_FALSE(StepRunOver(w, RunSeen(false, 5, true, 1, 1), 5.9).askAgain);
    CHECK(StepRunOver(w, RunSeen(false, 5, true, 1, 1), 6.0).askAgain);
    CHECK(StepRunOver(w, RunSeen(false, 5, true, 1, 1), 11.0).askAgain);
    CHECK(StepRunOver(w, RunSeen(false, 5, true, 1, 1), 16.0).askAgain);
    CHECK(StepRunOver(w, RunSeen(false, 5, true, 1, 1), 25.0).leave);
    const RunOverStep ended = StepRunOver(w, RunSeen(false, 5), 27.0);  // the match object gone: at the menus
    CHECK(ended.ended);
    CHECK(ended.lateEnd);
}

TEST_CASE("A run's end the game took (phase 2) is not asked again while its results come", "[safety-nets]") {
    RunOverWatch w = WatchRunOver(9, 0.0);
    CHECK_FALSE(StepRunOver(w, RunSeen(false, 9, true, 1, 2), 6.0).askAgain);
    CHECK_FALSE(StepRunOver(w, RunSeen(false, 9, true, 1, 3), 6.5).askAgain);
    const RunOverStep ended = StepRunOver(w, RunSeen(false, 9), 6.8);
    CHECK(ended.ended);
    CHECK_FALSE(ended.lateEnd);
    CHECK(TimeUpTaken(true, 1, 2));
    CHECK_FALSE(TimeUpTaken(true, 1, 1));
    CHECK_FALSE(TimeUpTaken(false, 1, 2));
}

// ---- 3. A match left mid-arena (e8a36e3, 1101a18) ---------------------------------------------------------------------------

TEST_CASE("An arena's match gone 1 s suspends the run as a quit; started over, as a restart", "[safety-nets]") {
    ArenaMatchWatch w;
    w.Watch(5);
    ArenaMatchSeen s;
    s.watched = s.fighting = true;
    s.inMatch = false;
    s.matchGeneration = 5;
    CHECK(StepArenaMatch(w, s, 10.0).step == ArenaMatchStep::Watching);
    CHECK(StepArenaMatch(w, s, 11.0).step == ArenaMatchStep::Watching);
    const ArenaMatchOutcome left = StepArenaMatch(w, s, 11.1);
    CHECK(left.step == ArenaMatchStep::Left);
    CHECK(left.reason == kMatchLeft);
    CHECK_FALSE(left.byMod);

    w.Watch(5);
    s.inMatch = true;
    s.matchGeneration = 6;  // its retry
    const ArenaMatchOutcome restarted = StepArenaMatch(w, s, 20.0);
    CHECK(restarted.step == ArenaMatchStep::Restarted);
    CHECK(restarted.reason == kMatchRestarted);
}

TEST_CASE("Between arenas the match is given 3 s, and an open Organize screen is put back first", "[safety-nets]") {
    ArenaMatchWatch w;
    ArenaMatchSeen s;
    s.watched = true;
    s.inMatch = true;
    s.matchGeneration = 2;
    CHECK(StepArenaMatch(w, s, 0.0).step == ArenaMatchStep::Watching);  // watched from the match the run is in
    CHECK(w.generation == 2);
    s.inMatch = false;
    CHECK(StepArenaMatch(w, s, 1.0).step == ArenaMatchStep::Watching);
    CHECK(StepArenaMatch(w, s, 3.9).step == ArenaMatchStep::Watching);
    s.itemBoxOpen = true;
    CHECK(StepArenaMatch(w, s, 4.1).step == ArenaMatchStep::Watching);
    s.itemBoxOpen = false;
    CHECK(StepArenaMatch(w, s, 4.2).step == ArenaMatchStep::Left);
}

TEST_CASE("A leave the mod asked for carries its own reason, not a pause quit's", "[safety-nets]") {
    ArenaMatchWatch w;
    w.Watch(9);
    w.Ask(9, kSaveAndLeave);
    ArenaMatchSeen s;
    s.watched = s.fighting = true;
    s.matchGeneration = 9;
    CHECK(StepArenaMatch(w, s, 0.0).step == ArenaMatchStep::Watching);
    const ArenaMatchOutcome out = StepArenaMatch(w, s, 1.5);
    CHECK(out.step == ArenaMatchStep::Left);
    CHECK(out.byMod);
    CHECK(out.reason == kSaveAndLeave);
    CHECK(w.asked.empty());

    // An ask for an older match is not this one's: a quit after it is a quit.
    w.Watch(10);
    w.Ask(9, kStageChangeStuck);
    s.matchGeneration = 10;
    CHECK(StepArenaMatch(w, s, 5.0).step == ArenaMatchStep::Watching);
    const ArenaMatchOutcome quit = StepArenaMatch(w, s, 6.5);
    CHECK_FALSE(quit.byMod);
    CHECK(quit.reason == kMatchLeft);
}

TEST_CASE("No enemy is placed once the match has ended or the mod asked it to leave (Discord 1583125406830305380)", "[safety-nets]") {
    CHECK(DirectorPlaces(true, 7, -1, 0.0));       // an arena under way
    CHECK(DirectorPlaces(true, 7, 6, 0.1));        // a leave asked of an earlier match is not this one's
    CHECK_FALSE(DirectorPlaces(true, 7, 7, 0.06)); // SAVE AND LEAVE asked, the match not gone yet
    CHECK_FALSE(DirectorPlaces(true, 7, 7, kLeaveTakesSeconds));
    CHECK_FALSE(DirectorPlaces(false, 7, 7, 0.6));
    CHECK_FALSE(DirectorPlaces(false, 7, -1, 0.0));  // the pause menu's QUIT: the match gone, the run still in its arena
    // A leave the game ignored: the arena goes on as before the request.
    CHECK(DirectorPlaces(true, 7, 7, kLeaveTakesSeconds + 0.1));
    CHECK_FALSE(DirectorPlaces(false, 7, 7, kLeaveTakesSeconds + 0.1));
}

TEST_CASE("A match the mod ends itself after a clear is no quit", "[safety-nets]") {
    ArenaMatchWatch w;
    w.Watch(4);
    ArenaMatchSeen s;
    s.watched = s.fighting = s.modEnded = true;
    s.matchGeneration = 4;
    CHECK(StepArenaMatch(w, s, 0.0).step == ArenaMatchStep::Watching);
    CHECK(StepArenaMatch(w, s, 10.0).step == ArenaMatchStep::Watching);
}

// ---- 4. ORGANIZE stops answering (d3e9fc7) ----------------------------------------------------------------------------------

TEST_CASE("The Organize screen with no answer for 90 s is closed; one that answered or the mod did not open is left", "[safety-nets]") {
    CHECK_FALSE(OrganizeGivesUp(true, 90.0, false));
    CHECK(OrganizeGivesUp(true, 90.1, false));
    CHECK_FALSE(OrganizeGivesUp(true, 200.0, true));   // its done byte set: it closes itself
    CHECK_FALSE(OrganizeGivesUp(false, 200.0, false)); // not opened by the shop
}

// ---- The online arena stopped (a189ce0) -----------------------------------------------------------------------------------

TEST_CASE("A stopped online arena ends its match 6 s on and opens ONLINE CO-OP; a wipe or another match cancels it", "[safety-nets]") {
    CHECK(OnlineStopReturns(true, true, false, false, false));
    CHECK_FALSE(OnlineStopReturns(false, true, false, false, false));  // not the mod's match
    CHECK_FALSE(OnlineStopReturns(true, false, false, false, false));
    CHECK_FALSE(OnlineStopReturns(true, true, true, false, false));    // queued already
    CHECK_FALSE(OnlineStopReturns(true, true, false, true, false));    // a team wipe keeps the native defeat
    CHECK_FALSE(OnlineStopReturns(true, true, false, false, true));
    OnlineStopReturn r{10.0 + kOnlineStopReturnSeconds, 3, true, false};
    CHECK(StepOnlineStopReturn(r, 3, true, 15.9) == OnlineReturnStep::Wait);
    CHECK(StepOnlineStopReturn(r, 3, true, 16.0) == OnlineReturnStep::End);
    CHECK(StepOnlineStopReturn(r, 3, true, 17.0) == OnlineReturnStep::Wait);  // once
    OnlineStopReturn other{16.0, 3, false, false};
    CHECK(StepOnlineStopReturn(other, 4, true, 20.0) == OnlineReturnStep::Cancel);
    CHECK(StepOnlineStopReturn(other, 3, false, 20.0) == OnlineReturnStep::Cancel);
}

// ---- Spawns that keep failing (4fbc2ba online; offline 2026-12-09) ---------------------------------------------------------

TEST_CASE("Six spawn failures within 30 s are a fault; fewer, or spread out, are not", "[safety-nets][director]") {
    SpawnSetbacks s;
    for (int i = 0; i < 5; ++i) CHECK_FALSE(s.Fail(i * 1.0));
    CHECK(s.Fail(5.0));
    SpawnSetbacks spread;
    for (int i = 0; i < 12; ++i) CHECK_FALSE(spread.Fail(i * 10.0));  // a new window every 30 s
}

TEST_CASE("Director::GiveUp: nothing more is asked for, and what was never made is returned", "[safety-nets][director]") {
    rm::MapDef map;
    map.id = "m";
    map.name = "M";
    map.stage = 4;
    map.max_alive = 2;
    map.min_player_distance = 0.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    map.roster = {rm::MapEnemy{"uEm10", {}, {}, 1, 1.0}};
    rm::Director d(map, 6, 1, 7);
    const auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 2);
    d.Spawned(first[0].ticket, "a");
    d.SpawnFailed(first[1].ticket);
    CHECK(d.GiveUp() == 5);
    CHECK(d.given_up());
    CHECK(d.budget() == 1);
    for (double t = 1.0; t < 30.0; t += 1.0) CHECK(d.Tick(t, std::nullopt).empty());
}

TEST_CASE("Offline spawns that keep failing: the director gives up and the enemies it could not make count as killed",
          "[safety-nets][director]") {
    rm::test::Harness h(WithMaps(kWaveMap));
    h.rc.SetMapStage(4);
    REQUIRE(h.rc.StartRun("alpha", 9).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.director() != nullptr);
    const int budget = h.rc.RemainingEnemies();
    REQUIRE(budget > 2);
    std::vector<std::string> made;
    double now = 1.0;
    const int off = FailSpawns(h.rc, made, 2, now);
    REQUIRE(made.size() == 2);
    CHECK(off == budget - 2);
    CHECK(h.rc.RemainingEnemies() == 2);  // the two standing
    CHECK_FALSE(h.rc.IsArenaComplete());
    for (double t = now + 1.0; t < now + 40.0; t += 1.0) CHECK(h.rc.DirectorTick(t, std::array<double, 3>{0, 0, 0}).empty());
    const rm::Event* rescue = Last(h.sink, rm::EventType::Rescue);
    REQUIRE(rescue != nullptr);
    CHECK(Text(*rescue, "net") == "spawn_give_up");
    CHECK(Int(*rescue, "written_off") == budget - 2);
    // The arena ends once those standing fall.
    KillUnit(h.rc, made[0], now + 50.0);
    CHECK_FALSE(h.rc.IsArenaComplete());
    KillUnit(h.rc, made[1], now + 51.0);
    CHECK(h.rc.IsArenaComplete());
    REQUIRE(h.rc.CompleteArena(now + 52.0).ok());
    const rm::Event* done = Last(h.sink, rm::EventType::ArenaCompleted);
    REQUIRE(done != nullptr);
    CHECK(Int(*done, "written_off") == budget - 2);
}

TEST_CASE("A boss the director could never make is no boss beaten; one killed is", "[safety-nets][director]") {
    {
        rm::test::Harness h(WithMaps(kBossMap));
        h.rc.SetMapStage(200);
        REQUIRE(h.rc.StartRun("alpha", 3).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.RemainingEnemies() == 1);
        std::vector<std::string> made;
        double now = 1.0;
        CHECK(FailSpawns(h.rc, made, 0, now) == 1);
        CHECK(h.rc.IsArenaComplete());
        REQUIRE(h.rc.CompleteArena(now + 1.0).ok());
        CHECK(h.rc.profile().stats.bosses_beaten.count("boss:uEm40") == 0);
    }
    {
        rm::test::Harness h(WithMaps(kBossMap));
        h.rc.SetMapStage(200);
        REQUIRE(h.rc.StartRun("alpha", 3).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        const auto spawns = h.rc.DirectorTick(1.0, std::array<double, 3>{0, 0, 0});
        REQUIRE(spawns.size() == 1);
        h.rc.DirectorSpawned(spawns[0].ticket, "boss");
        KillUnit(h.rc, "boss", 2.0);
        REQUIRE(h.rc.IsArenaComplete());
        REQUIRE(h.rc.CompleteArena(3.0).ok());
        CHECK(h.rc.profile().stats.bosses_beaten.count("boss:uEm40") == 1);
    }
}

TEST_CASE("The director gives up only in an arena under way", "[safety-nets][director]") {
    rm::test::Harness h(WithMaps(kWaveMap));
    h.rc.SetMapStage(4);
    CHECK(h.rc.DirectorGiveUp(0.0, "no run") == 0);
    REQUIRE(h.rc.StartRun("alpha", 9).ok());
    CHECK(h.rc.DirectorGiveUp(0.0, "before the arena") == 0);
    CHECK(h.sink.Count(rm::EventType::Rescue) == 0);
}

// ---- The run's history: a rescue event, and a leave's own reason ----------------------------------------------------------

TEST_CASE("A rescue is written to the run's history with its net and why", "[safety-nets]") {
    rm::test::Harness h(rm::test::LoadFixture());
    REQUIRE(h.rc.StartRun("alpha", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.RecordRescue(NetName(Net::StageChange), "still the old match after 30 s", 42.0);
    const rm::Event* e = Last(h.sink, rm::EventType::Rescue);
    REQUIRE(e != nullptr);
    CHECK(rm::EventTypeName(e->type) == "rescue");
    CHECK(e->run_id == h.rc.state().run_id);
    CHECK(Text(*e, "net") == "stage_change");
    CHECK(Text(*e, "why") == "still the old match after 30 s");
    CHECK(Text(*e, "phase") == "arena_active");
}

TEST_CASE("A stuck stage change suspends the run with its own reason", "[safety-nets]") {
    rm::test::Harness h(rm::test::LoadFixture());
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    rm::test::KillN(h.rc, h.rc.RemainingEnemies(), 2.0);
    REQUIRE(h.rc.CompleteArena(3.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    REQUIRE(h.rc.SuspendRun(40.0, kStageChangeStuck).ok());
    const rm::Event* e = Last(h.sink, rm::EventType::RunSuspended);
    REQUIRE(e != nullptr);
    CHECK(Text(*e, "reason") == "stage_change_stuck");
}

// ---- The game's resource heap (resource_heap_plan.h; Discord "Random crash with inflate error when loading next arena") ----

namespace {

// A heap as the game's constructor (0x006DA960) leaves it: 18 bucket nodes from +0x3C, 0x20 apart, chained through +0x0C
// with size 0, the whole region one free block between the 17th and the 18th; the 18th ends the chain.
struct FakeHeap {
    std::map<std::uint32_t, std::uint32_t> words;
    std::uint32_t heap = 0x10000000;
    std::uint32_t Node(int k) const { return heap + 0x3C + static_cast<std::uint32_t>(k) * 0x20; }
    void Link(std::uint32_t from, std::uint32_t to) { words[from + resourceheap::kNodeNext] = to; }
    void Size(std::uint32_t block, std::uint32_t units) { words[block + resourceheap::kNodeUnits] = units; }
    explicit FakeHeap(std::uint32_t region, std::uint32_t regionBytes) {
        for (int k = 0; k < 18; ++k) Size(Node(k), 0);
        for (int k = 0; k < 16; ++k) Link(Node(k), Node(k + 1));
        Link(Node(16), region);
        Size(region, (regionBytes - 0x20) >> 4);
        Link(region, Node(17));
        Link(Node(17), 0);
    }
    bool Read(std::uint32_t at, std::uint32_t& value) const {
        const auto it = words.find(at);
        if (it == words.end()) return false;
        value = it->second;
        return true;
    }
    resourceheap::FreeSummary Walk(std::uint32_t maxSteps = 1000) const {
        return resourceheap::WalkFree(Node(0), [this](std::uint32_t at, std::uint32_t& v) { return Read(at, v); }, maxSteps);
    }
};

}  // namespace

TEST_CASE("The resource heap gets 360 MB instead of 210 only with the game's own settings and more than 2 GB", "[safety-nets]") {
    using resourceheap::Plan;
    std::uint32_t game[10];
    std::copy(std::begin(resourceheap::kGameSettings), std::end(resourceheap::kGameSettings), game);
    CHECK(game[resourceheap::kResourceIndex] == resourceheap::kGameResourceMb);
    CHECK(resourceheap::ScaledMb(resourceheap::kGameResourceMb) == Catch::Approx(210.0));
    CHECK(resourceheap::ScaledMb(resourceheap::kModResourceMb) == Catch::Approx(360.0));
    // Large address aware (the 4GB Patch; Proton runs every game so): the tester's Deck said "the game may use 4096 MB".
    CHECK(resourceheap::PlanFor(game, 0xFFFEFFFFull) == Plan::Grow);
    CHECK(resourceheap::PlanFor(game, 0xBFFEFFFFull) == Plan::Grow);
    // 2 GB: that room is Direct3D's ("ERR08 : Memory overrun").
    CHECK(resourceheap::PlanFor(game, 0x7FFEFFFFull) == Plan::LeaveTwoGigabytes);
    // Another mod's sizes, or the bytes still packed (the exe on disk holds these there): never touched.
    std::uint32_t other[10];
    std::copy(std::begin(game), std::end(game), other);
    other[resourceheap::kResourceIndex] = 200;
    CHECK(resourceheap::PlanFor(other, 0xFFFEFFFFull) == Plan::LeaveChanged);
    const std::uint32_t packed[10] = {4263577581u, 1603176757u, 933138286u, 3045008193u, 1049217978u,
                                      3015784903u, 88191716u,   2702288861u, 3536305933u, 2672939076u};
    CHECK(resourceheap::PlanFor(packed, 0xFFFEFFFFull) == Plan::LeaveChanged);
    const std::uint32_t zero[10] = {};
    CHECK(resourceheap::PlanFor(zero, 0xFFFEFFFFull) == Plan::LeaveChanged);
}

TEST_CASE("The start-up watch raises the resource heap once the packer is done and before the heaps", "[safety-nets]") {
    // Discord "wesker midnight" (2026-12-14): 59 sessions with the 4GB Patch or Proton, all "made its heaps before the mod
    // could change them": the hooks' looks came while the game was packed, the mod's start after the heaps were made.
    using resourceheap::Step;
    using resourceheap::StepFor;
    constexpr std::uint64_t kLarge = 0xFFFEFFFFull;
    constexpr std::uint64_t kTwoGb = 0x7FFEFFFFull;
    std::uint32_t game[10];
    std::copy(std::begin(resourceheap::kGameSettings), std::end(resourceheap::kGameSettings), game);
    const std::uint32_t zero[10] = {};
    const std::uint32_t packed[10] = {4263577581u, 1603176757u, 933138286u, 3045008193u, 1049217978u,
                                      3015784903u, 88191716u,   2702288861u, 3536305933u, 2672939076u};
    // While the packer works: the set-up's code not there, or its settings packed or not yet written: look again, even with
    // the import slot looking filled (its packed bytes can be anything).
    CHECK(StepFor(false, nullptr, false, true, kLarge, false) == Step::Wait);
    CHECK(StepFor(false, &game, false, true, kLarge, false) == Step::Wait);
    CHECK(StepFor(true, nullptr, false, true, kLarge, false) == Step::Wait);
    CHECK(StepFor(true, &zero, false, true, kLarge, false) == Step::Wait);
    CHECK(StepFor(true, &packed, false, true, kLarge, false) == Step::Wait);
    // Unpacked, but the imports not filled yet: the packer still at work (it could check or copy its data again): wait.
    CHECK(StepFor(true, &game, false, false, kLarge, false) == Step::Wait);
    // The window: unpacked, imports filled, the game's own settings, no heap yet: write (the watch's look, or a hook's).
    CHECK(StepFor(true, &game, false, true, kLarge, false) == Step::Grow);
    // After it: the heap made with 210 MB. The tester's every session ended here.
    CHECK(StepFor(true, &game, true, true, kLarge, false) == Step::TooLate);
    CHECK(StepFor(true, &game, true, false, kLarge, true) == Step::TooLate);
    // 2 GB: never written; answered at the same moment as the write would be, so the log shows the watch's timing.
    CHECK(StepFor(true, &game, false, false, kTwoGb, false) == Step::Wait);
    CHECK(StepFor(true, &game, false, true, kTwoGb, false) == Step::LeftTwoGb);
    CHECK(StepFor(true, &game, true, false, kTwoGb, true) == Step::LeftTwoGb);
    // Another mod's sizes: left, but only for good once surely unpacked or the heaps made (they may still be unpacking).
    std::uint32_t other[10];
    std::copy(std::begin(game), std::end(game), other);
    other[resourceheap::kResourceIndex] = 200;
    CHECK(StepFor(true, &other, false, true, kLarge, false) == Step::Wait);
    CHECK(StepFor(true, &other, false, true, kLarge, true) == Step::LeftChanged);
    CHECK(StepFor(true, &other, true, false, kLarge, false) == Step::LeftChanged);
    // The set-up's code still not there once surely unpacked: another build or another mod's change there.
    CHECK(StepFor(false, nullptr, false, true, kLarge, true) == Step::NoSetup);
    CHECK(StepFor(true, nullptr, false, true, kLarge, true) == Step::NoSetup);
}

TEST_CASE("The resource heap's pointer holds the game's default allocator until the heap is made: that is no heap", "[safety-nets]") {
    // Discord "El Gigante is not Big Enough" (1582728186758963300, MrPatriot's 0.3.9c with the 4GB Patch): "the game made its
    // heaps before the mod could change them" in every session, the heap 210 MB, no room for him. The pointer at 0x011AF2C0
    // is 0x011AF930 from the unpack on (the game's shutdown, 0x0077E1ED, puts it back), never null.
    using resourceheap::IsMadeHeap;
    using resourceheap::Step;
    using resourceheap::StepFor;
    constexpr std::uint64_t kLarge = 0xFFFEFFFFull;
    constexpr std::uint32_t kDefault = 0x011AF930u, kDefaultClass = 0x010BADA8u;
    constexpr std::uint32_t kHeap = 0x09A20010u, kHeapClass = 0x010BADD0u;  // a running game's (the dump's 0x011AF2C0)
    CHECK_FALSE(IsMadeHeap(0, 0));
    CHECK_FALSE(IsMadeHeap(kDefault, kDefaultClass));
    CHECK_FALSE(IsMadeHeap(kDefault, 0));  // before its constructor ran
    CHECK_FALSE(IsMadeHeap(0x0000F930u, 0));  // half written by the packer: nothing readable there
    CHECK(IsMadeHeap(kHeap, kHeapClass));
    std::uint32_t game[10];
    std::copy(std::begin(resourceheap::kGameSettings), std::end(resourceheap::kGameSettings), game);
    // The watch's looks at the unpacked game: the packer's imports still to come, then filled: the write, in time.
    CHECK(StepFor(true, &game, IsMadeHeap(kDefault, kDefaultClass), false, kLarge, false) == Step::Wait);
    CHECK(StepFor(true, &game, IsMadeHeap(kDefault, kDefaultClass), true, kLarge, false) == Step::Grow);
    CHECK(StepFor(true, &game, IsMadeHeap(kHeap, kHeapClass), true, kLarge, false) == Step::TooLate);
}

TEST_CASE("The game's import slot is filled when it holds GetProcAddress's address or one inside another module", "[safety-nets]") {
    using resourceheap::ImportResolved;
    constexpr std::uint32_t kKernel = 0x76C04EF0;  // GetSystemTimeAsFileTime in a dump of the game (0x00F4A1EC)
    // On disk, and in memory until the packer writes it: packed bytes (0x94DA793B for this slot in build 11465250).
    CHECK_FALSE(ImportResolved(0x94DA793Bu, kKernel, false));
    CHECK_FALSE(ImportResolved(0, kKernel, false));
    // Unpacked but not yet filled: the import's name entry inside the exe.
    CHECK_FALSE(ImportResolved(0x00B5A2C4u, kKernel, false));
    // Filled: what GetProcAddress gives, or another DLL's address (a forwarder followed elsewhere, Wine's kernelbase).
    CHECK(ImportResolved(kKernel, kKernel, false));
    CHECK(ImportResolved(0x77D11680u, kKernel, true));
    // GetProcAddress not known (kernel32 not found): only another module's address counts; zero never does.
    CHECK(ImportResolved(0x77D11680u, 0, true));
    CHECK_FALSE(ImportResolved(0, 0, true));
}

TEST_CASE("A new resource heap is one free block: its size less the block's header", "[safety-nets]") {
    const FakeHeap h(0x20000000, 360u << 20);
    const resourceheap::FreeSummary free = h.Walk();
    CHECK(free.complete);
    CHECK(free.blocks == 1);
    CHECK(free.largest == (360ull << 20) - 0x20);
    CHECK(free.total == free.largest);
}

TEST_CASE("The resource heap's free blocks: every bucket walked, the largest and the total", "[safety-nets]") {
    FakeHeap h(0x20000000, 210u << 20);
    // A small block in bucket 3 and a 16 MB one after the region's remainder (made 40 MB).
    const std::uint32_t small = 0x21000000;
    h.Link(h.Node(3), small);
    h.Size(small, 10);
    h.Link(small, h.Node(4));
    const std::uint32_t big = 0x22000000;
    h.Size(0x20000000, (40u << 20) >> 4);
    h.Link(0x20000000, big);
    h.Size(big, (16u << 20) >> 4);
    h.Link(big, h.Node(17));
    const resourceheap::FreeSummary free = h.Walk();
    CHECK(free.complete);
    CHECK(free.blocks == 3);
    CHECK(free.largest == (40ull << 20));
    CHECK(free.total == (40ull << 20) + (16ull << 20) + 160);
    CHECK(resourceheap::UsageText(200u << 20, 210u << 20, free) ==
          "200.0 of 210.0 MB used, 56.0 MB free in 3 blocks, the largest 40.0 MB");
}

TEST_CASE("A free chain that loops or cannot be read stops and says so", "[safety-nets]") {
    FakeHeap loop(0x20000000, 210u << 20);
    loop.Link(0x20000000, loop.Node(2));  // back into the buckets
    const resourceheap::FreeSummary looped = loop.Walk(500);
    CHECK_FALSE(looped.complete);
    FakeHeap cut(0x20000000, 210u << 20);
    cut.Link(cut.Node(5), 0x30000000);  // a block that is not there
    const resourceheap::FreeSummary broken = cut.Walk();
    CHECK_FALSE(broken.complete);
    CHECK(broken.blocks == 0);
    CHECK(resourceheap::UsageText(1u << 20, 210u << 20, broken).find("(the free list not read to its end)") != std::string::npos);
}

TEST_CASE("\"inflate: ??? : -2\" is a full resource heap; a damaged file's inflate error is not", "[safety-nets]") {
    CHECK(resourceheap::IsOutOfRoomInflate("inflate: ??? : -2\n"));
    CHECK_FALSE(resourceheap::IsOutOfRoomInflate("inflate: incorrect data check : -3\n"));
    CHECK_FALSE(resourceheap::IsOutOfRoomInflate("Failed open file. D:\\x.mod 183"));
    CHECK_FALSE(resourceheap::IsOutOfRoomInflate("ERR08 : Memory overrun."));
}

// ---- More room when the resource heap is full (resource_heap_plan.h AddRegion; Discord "Game crashed after loading the second
// stage" 1583199976970911914) ----

namespace {

// The game's own heap code, ported instruction by instruction from build 11465250 (research/resource-heap.md): the constructor's
// buckets and first region (0x006DA960), the alloc (0x006DABF0), the free (0x006DADD0) and the free chain's insert
// (0x006DAE90). A word never written reads as a fault (`bad`), as garbage would in the game.
struct GameHeap {
    std::map<std::uint32_t, std::uint32_t> words;
    std::uint32_t heap = 0x10000000;
    std::uint32_t used = 0;  // the heap's +0x04
    bool bad = false;

    std::uint32_t Get(std::uint32_t at) {
        const auto it = words.find(at);
        if (it == words.end()) {
            bad = true;
            return 0;
        }
        return it->second;
    }
    void Set(std::uint32_t at, std::uint32_t value) { words[at] = value; }
    std::uint32_t Get16(std::uint32_t at) { return (at & 2) != 0 ? Get(at & ~3u) >> 16 : Get(at & ~3u) & 0xFFFFu; }
    void Set16(std::uint32_t at, std::uint32_t value) {
        const auto it = words.find(at & ~3u);
        std::uint32_t w = it == words.end() ? 0 : it->second;
        w = (at & 2) != 0 ? (w & 0xFFFFu) | ((value & 0xFFFFu) << 16) : (w & 0xFFFF0000u) | (value & 0xFFFFu);
        words[at & ~3u] = w;
    }
    std::uint32_t Node(int k) const { return heap + 0x3C + static_cast<std::uint32_t>(k) * 0x20; }
    auto Reader() {
        return [this](std::uint32_t at, std::uint32_t& value) {
            const auto it = words.find(at);
            if (it == words.end()) return false;
            value = it->second;
            return true;
        };
    }
    auto Writer() {
        return [this](std::uint32_t at, std::uint32_t value) {
            words[at] = value;
            return true;
        };
    }

    // The bucket as the game reads it: a float's exponent (fild, fstp, shr 0x17, sub 0x7F), 16 from 0x10000 units on.
    static std::uint32_t GameBucket(std::uint32_t units) {
        if (units >= 0x10000) return 0x10;
        const float f = static_cast<float>(units);
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof(bits));
        return (bits >> 23) - 0x7F;
    }

    GameHeap(std::uint32_t region, std::uint32_t bytes) {
        for (std::uint32_t at = heap + 0x3C; at < heap + 0x3C + 0x240; at += 4) Set(at, 0);
        for (int k = 0; k < 16; ++k) {
            Set(Node(k + 1) + 8, Node(k));
            Set(Node(k) + 0xC, Node(k + 1));
        }
        Set(region + 4, 0);
        Set(region, 0);
        Set(region + 0xC, 0);
        Set(region + 8, 0);
        Set16(region + 0x18, 0);
        Set(region + 0x1C, 0);
        Set16(region + 0x1A, 0);
        Set(region + 0x10, 2);
        Set(region + 0x14, (bytes - 0x20) >> 4);
        Set(region + 8, Node(16));
        Set(Node(17) + 8, region);
        Set(Node(16) + 0xC, region);
        Set(region + 0xC, Node(17));
    }

    void Insert(std::uint32_t esi) {
        const std::uint32_t k = GameBucket(Get(esi + 0x14));
        std::uint32_t edx = heap + k * 0x20;
        std::uint32_t ecx = edx + 0x5C;
        edx += 0x3C;
        if (k > 4) {
            std::uint32_t eax = Get(ecx + 8);
            while (eax != edx) {
                if (esi > eax) break;
                ecx = eax;
                eax = Get(eax + 8);
            }
        }
        Set(esi + 0xC, ecx);
        Set(esi + 8, Get(ecx + 8));
        Set(Get(ecx + 8) + 0xC, esi);
        Set(ecx + 8, esi);
    }

    std::uint32_t Alloc(std::uint32_t size, std::uint32_t align) {
        const std::uint32_t edi = (size + align + 0x2F) >> 4;
        std::uint32_t ebx = heap + GameBucket(edi) * 0x20 + 0x3C;
        std::uint32_t eax = Get(ebx + 0xC);
        for (;;) {
            if (eax == 0) return 0;
            if (Get(eax + 0x14) >= edi) break;
            ebx = eax;
            eax = Get(eax + 0xC);
        }
        const std::uint32_t pad = Get16(eax + 0x18);
        const std::uint32_t units = Get(eax + 0x10) << 4;
        const std::uint32_t ebp = 0u - align;
        std::uint32_t esi = ~ebp;
        esi -= pad;
        esi += units;
        esi = (esi + eax + 0x20) & ebp;
        esi -= 0x20;
        const std::uint32_t gap = esi - units - eax;
        const std::uint32_t child = Get(eax + 4);
        Set(esi + 4, child);
        if (child != 0) Set(child, esi);
        Set16(esi + 0x18, pad + gap);
        Set(esi, eax);
        Set(esi + 0x10, edi);
        Set(esi + 0x14, Get(eax + 0x14) - edi);
        Set16(esi + 0x1A, (edi << 4) - size);
        const std::uint32_t next = Get(eax + 0xC);
        Set(eax + 4, esi);
        Set(eax + 0x14, 0);
        Set(eax + 8, 0);
        Set(ebx + 0xC, next);
        Set(next + 8, ebx);
        if (Get(esi + 0x14) != 0) {
            Insert(esi);
        } else {
            Set(esi + 8, 0);
        }
        used += edi << 4;
        return esi + 0x20;
    }

    void Free(std::uint32_t edi) {
        if (edi == 0) return;
        const std::uint32_t child = Get(edi - 0x1C);
        const std::uint32_t esi = Get(edi - 0x20);
        used -= Get(edi - 0x10) << 4;
        if (esi == 0) return;
        Set(esi + 0x14, Get(esi + 0x14) + Get(edi - 0xC) + Get(edi - 0x10));
        const std::uint32_t after = Get(edi - 0x1C);
        Set(edi - 0x20, 0);
        if (after == 0) {
            Set(esi + 4, 0);
        } else {
            Set(esi + 4, after);
            Set(child, esi);
        }
        const std::uint32_t prev = Get(edi - 0x18);
        const std::uint32_t next = Get(edi - 0x14);
        if (prev != 0) {
            Set(prev + 0xC, next);
            Set(next + 8, prev);
        }
        if (Get(esi + 8) != 0) {
            Set(Get(esi + 8) + 0xC, Get(esi + 0xC));
            Set(Get(esi + 0xC) + 8, Get(esi + 8));
        }
        Insert(esi);
    }

    // The free chain: both ways linked, every bucket node in order, each block between its own bucket's node and the next
    // one's, by address in the buckets above 4; it ends at the 18th node.
    bool ChainConsistent() {
        std::uint32_t at = Node(0);
        int bucket = 0;
        std::uint32_t last = 0;
        for (int steps = 0; steps < 200000; ++steps) {
            const std::uint32_t next = Get(at + 0xC);
            if (at == Node(17)) return next == 0 && !bad;
            if (next == 0 || Get(next + 8) != at) return false;
            if (next == Node(bucket + 1)) {
                ++bucket;
                last = 0;
            } else {
                const std::uint32_t units = Get(next + 0x14);
                if (units == 0 || resourceheap::BucketOf(units) != static_cast<std::uint32_t>(bucket)) return false;
                if (bucket > 4 && next < last) return false;
                last = next;
            }
            at = next;
        }
        return false;
    }

    // A region's blocks from its own header on (+0x04 each): each begins where the last one's free room ends (its pad before it),
    // the last one's free room ends at the region's end.
    bool RegionTiles(std::uint32_t region, std::uint32_t bytes) {
        std::uint32_t at = region;
        std::uint32_t end = region + 0x20;  // the region's own header: 2 units, no pad
        if (Get(region) != 0 || Get(region + 0x10) != 2) return false;
        for (int steps = 0; steps < 200000; ++steps) {
            const std::uint32_t after = end + (Get(at + 0x14) << 4);
            const std::uint32_t child = Get(at + 4);
            if (child == 0) return after == region + bytes && !bad;
            if (Get(child) != at || child - Get16(child + 0x18) != after) return false;
            end = child - Get16(child + 0x18) + (Get(child + 0x10) << 4);
            at = child;
        }
        return false;
    }
};

}  // namespace

TEST_CASE("The free chain's bucket is the game's: a float's exponent below 0x10000 units, 16 above", "[safety-nets]") {
    for (std::uint32_t units = 1; units < 0x10000; ++units) {
        if (resourceheap::BucketOf(units) != GameHeap::GameBucket(units)) FAIL("units " << units);
    }
    CHECK(resourceheap::BucketOf(0x10000) == 16);
    CHECK(resourceheap::BucketOf(0xFFFFFFFFu) == 16);
    CHECK(resourceheap::UnitsFor(100u << 10, 0x10) == 6403);
}

TEST_CASE("The mod's insert into the free chain writes what the game's own does", "[safety-nets]") {
    // Two heaps alike; blocks of every size class put back by the game's insert in one and by InsertFree in the other, at
    // addresses out of order (the buckets above 4 keep theirs sorted).
    GameHeap game(0x20000000, 210u << 20);
    GameHeap mod(0x20000000, 210u << 20);
    const std::uint32_t blocks[][2] = {{0x21000000, 3},       {0x20800000, 3},      {0x23000000, 40},     {0x22000000, 40},
                                       {0x22800000, 40},      {0x24000000, 0x8000}, {0x23800000, 0xFFFF}, {0x25000000, 0x10000},
                                       {0x1F000000, 0x40000}, {0x26000000, 17}};
    for (const auto& b : blocks) {
        game.Set(b[0] + 0x14, b[1]);
        mod.Set(b[0] + 0x14, b[1]);
        game.Insert(b[0]);
        REQUIRE(resourceheap::InsertFree(mod.heap, b[0], mod.Reader(), mod.Writer()));
    }
    CHECK(game.words == mod.words);
    CHECK(mod.ChainConsistent());
    CHECK_FALSE(game.bad);
    // A read that fails changes nothing.
    GameHeap cut(0x20000000, 210u << 20);
    cut.Set(0x30000000 + 0x14, 0x20000);
    cut.words.erase(cut.Node(17) + 8);
    const auto before = cut.words;
    CHECK_FALSE(resourceheap::InsertFree(cut.heap, 0x30000000, cut.Reader(), cut.Writer()));
    CHECK(cut.words == before);
}

TEST_CASE("A full resource heap given a region takes the request there, and all comes back to its region when freed "
          "(Discord 1583199976970911914)",
          "[safety-nets]") {
    constexpr std::uint32_t kFirst = 0x20000000;
    constexpr std::uint32_t kFirstBytes = 1u << 20;
    GameHeap g(kFirst, kFirstBytes);
    std::vector<std::uint32_t> blocks;
    // Filled with 100 KB files (a sound bank asks with 16-byte alignment) until the game's alloc has nothing: the tester's
    // "inflate: ??? : -2".
    constexpr std::uint32_t kFile = 100u << 10;
    for (std::uint32_t p = g.Alloc(kFile, 0x10); p != 0; p = g.Alloc(kFile, 0x10)) blocks.push_back(p);
    REQUIRE(blocks.size() == 10);
    CHECK(g.Alloc(kFile, 0x10) == 0);

    // The mod's region, 16 MB: the same request is then met inside it.
    const std::uint32_t bytes = resourceheap::RegionBytesFor(kFile, 0x10);
    CHECK(bytes == resourceheap::kGrowStepBytes);
    constexpr std::uint32_t kSecond = 0x30000000;
    REQUIRE(resourceheap::AddRegion(g.heap, kSecond, bytes, g.Reader(), g.Writer()));
    const std::uint32_t there = g.Alloc(kFile, 0x10);
    REQUIRE(there != 0);
    CHECK(there >= kSecond + 0x40);
    CHECK(there + kFile <= kSecond + bytes);
    blocks.push_back(there);

    // A file bigger than a region gets one as big as it; this one lies below the others and joins the chain by address.
    constexpr std::uint32_t kBig = 40u << 20;
    CHECK(g.Alloc(kBig, 0x10) == 0);
    const std::uint32_t bigBytes = resourceheap::RegionBytesFor(kBig, 0x10);
    constexpr std::uint32_t kThird = 0x28000000;
    REQUIRE(resourceheap::AddRegion(g.heap, kThird, bigBytes, g.Reader(), g.Writer()));
    const std::uint32_t big = g.Alloc(kBig, 0x10);
    REQUIRE(big != 0);
    CHECK(big >= kThird);
    CHECK(big + kBig <= kThird + bigBytes);
    blocks.push_back(big);

    // Many more of all sizes and alignments, wherever the game puts them.
    for (std::uint32_t i = 0; i < 300; ++i) {
        const std::uint32_t align = (i % 3 == 0) ? 0x10 : (i % 3 == 1) ? 0x20 : 0x80;
        if (const std::uint32_t p = g.Alloc(64 + i * 211, align)) blocks.push_back(p);
    }
    CHECK(blocks.size() > 250);
    CHECK(g.ChainConsistent());
    CHECK(g.RegionTiles(kFirst, kFirstBytes));
    CHECK(g.RegionTiles(kSecond, bytes));
    CHECK(g.RegionTiles(kThird, bigBytes));
    CHECK_FALSE(g.bad);

    // Freed in a shuffled order, half first and some given out again: every region whole and free once more.
    std::mt19937 rng(1583199976u);
    std::shuffle(blocks.begin(), blocks.end(), rng);
    const std::size_t half = blocks.size() / 2;
    for (std::size_t i = 0; i < half; ++i) g.Free(blocks[i]);
    blocks.erase(blocks.begin(), blocks.begin() + static_cast<std::ptrdiff_t>(half));
    for (std::uint32_t i = 0; i < 60; ++i) {
        if (const std::uint32_t p = g.Alloc(5000 + i * 1009, 0x10)) blocks.push_back(p);
    }
    CHECK(g.ChainConsistent());
    std::shuffle(blocks.begin(), blocks.end(), rng);
    for (const std::uint32_t p : blocks) g.Free(p);
    CHECK(g.used == 0);
    CHECK(g.ChainConsistent());
    CHECK(g.RegionTiles(kFirst, kFirstBytes));
    CHECK(g.RegionTiles(kSecond, bytes));
    CHECK(g.RegionTiles(kThird, bigBytes));
    const resourceheap::FreeSummary free = resourceheap::WalkFree(g.Node(0), g.Reader(), 100000);
    CHECK(free.complete);
    CHECK(free.blocks == 3);
    CHECK(free.total == (kFirstBytes - 0x20ull) + (bytes - 0x20ull) + (bigBytes - 0x20ull));
    CHECK(free.largest == bigBytes - 0x20ull);
    CHECK_FALSE(g.bad);
}

TEST_CASE("A region the heap cannot take is refused before the chain is touched", "[safety-nets]") {
    GameHeap g(0x20000000, 1u << 20);
    const auto before = g.words;
    CHECK_FALSE(resourceheap::AddRegion(g.heap, 0x30000008, 16u << 20, g.Reader(), g.Writer()));  // not 16-byte aligned
    CHECK_FALSE(resourceheap::AddRegion(g.heap, 0x30000000, 0x30, g.Reader(), g.Writer()));       // no room after its header
    CHECK_FALSE(resourceheap::AddRegion(g.heap, 0, 16u << 20, g.Reader(), g.Writer()));
    CHECK(g.words == before);
}

TEST_CASE("The mod adds 16 MB at a time, more for a bigger file, at most 128 MB in 2 GB and 256 MB with more", "[safety-nets]") {
    using namespace resourceheap;
    CHECK(RegionBytesFor(100, 0x10) == 16u << 20);
    CHECK(RegionBytesFor(100u << 10, 0x10) == 16u << 20);
    // A region's header and the file's own push a 16 MB file just over: the next 64 KB step.
    CHECK(RegionBytesFor(16u << 20, 0x10) == (16u << 20) + (64u << 10));
    CHECK(RegionBytesFor(40u << 20, 0x10) == (40u << 20) + (64u << 10));
    CHECK(RegionBytesFor(100, 0) == 0);
    CHECK(RegionBytesFor(100, 24) == 0);
    CHECK(RegionBytesFor(0x7FFFFFFFu, 0x10) == 0);
    CHECK(GrowCapFor(0x7FFEFFFFull) == 128ull << 20);
    CHECK(GrowCapFor(0xFFFEFFFFull) == 256ull << 20);
    CHECK(MayGrow(0, 16u << 20, 128ull << 20));
    CHECK(MayGrow(112ull << 20, 16u << 20, 128ull << 20));
    CHECK_FALSE(MayGrow(120ull << 20, 16u << 20, 128ull << 20));
    CHECK_FALSE(MayGrow(0, 0, 128ull << 20));
    CHECK(GrowText(16u << 20, 32ull << 20, 2, 128ull << 20) ==
          "the mod added a 16 MB region (32 MB added this session, in 2 regions; the most it adds is 128 MB)");
    CHECK(GrowText(16u << 20, 16ull << 20, 1, 256ull << 20) ==
          "the mod added a 16 MB region (16 MB added this session, in 1 region; the most it adds is 256 MB)");
}

TEST_CASE("The heap's test switch takes a whole number of MB from 1 to 300, nothing else", "[safety-nets]") {
    using resourceheap::TestBallastMb;
    CHECK(TestBallastMb("100") == 100);
    CHECK(TestBallastMb("80\r") == 80);
    CHECK(TestBallastMb(" 230 MB") == 230);
    CHECK(TestBallastMb("\xEF\xBB\xBF" "120") == 120);  // Notepad's UTF-8 mark
    CHECK(TestBallastMb("300") == 300);
    CHECK(TestBallastMb("") == 0);
    CHECK(TestBallastMb("0") == 0);
    CHECK(TestBallastMb("301") == 0);
    CHECK(TestBallastMb("99999") == 0);
    CHECK(TestBallastMb("-50") == 0);
    CHECK(TestBallastMb("lots") == 0);
}

TEST_CASE("The start-up watch waits out a page held for a moment, and stops after 3 s of faults or 20000 in a row (MrPatriot's "
          "0.3.9 crash)", "[safety-nets]") {
    using resourceheap::WatchGoesOn;
    CHECK(WatchGoesOn(1, 0));         // the first fault: waited out, the looks go on
    CHECK(WatchGoesOn(500, 2999));    // a hold of nearly 3 s
    CHECK_FALSE(WatchGoesOn(500, 3000));
    CHECK(WatchGoesOn(19999, 0));     // a clock that never moves: the count decides
    CHECK_FALSE(WatchGoesOn(20000, 0));
}
