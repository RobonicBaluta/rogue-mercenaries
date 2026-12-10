// The four safety nets that catch a stuck run (safety_nets.h; the Smaller Improvements workshop, 2026-12-09: "move into code
// the tests can run"), the rescues' log line and event, and the offline director giving up on spawns that keep failing.
#include <catch_amalgamated.hpp>

#include <array>
#include <iterator>
#include <set>
#include <string>
#include <variant>
#include <vector>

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
