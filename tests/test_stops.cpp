// "?" stops (rm/stops.h; research/run-stops-design.md, the user's Run Events Workshop answers of 2026-12-02): their place on
// the run map, a stop's choice and its outcome in the layer's place, a pick without the shop after it, a fight on the
// stop's own map with its prize, the next arena's changes, the run-only perks' gate, and the resume point.
#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;

namespace {

// One stop, "gift", with three choices: Naira and a run-only perk; a cost nobody has; a Legendary pick. "brawl" turns the
// stop into a 30-second ambush with a 1,000 Naira prize; "nest" changes the next arena.
constexpr const char* kStops = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "curses": ["curse_test"],
  "stops": [
    {"id": "gift", "kind": "GIFT", "title": "A Gift", "scene": "A crate.", "weight": 1,
     "choices": [
       {"label": "Take it", "win": {"naira": 500, "perk": "stop_tough", "text": "Yours."}},
       {"label": "Buy the moon", "cost_naira": 999999, "win": {"text": "Never."}},
       {"label": "A Legendary pick", "win": {"reward": "legendary", "text": "Pick one."}}]}
  ]})";

constexpr const char* kFightStops = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "curses": ["curse_test"],
  "stops": [
    {"id": "brawl", "kind": "FIGHT", "title": "Brawl", "scene": "Them.",
     "choices": [
       {"label": "Fight", "win": {"next": {"fight": "ambush", "time_limit": 30}, "text": "Hold out."},
        "fight_win": {"naira": 1000, "text": "Done."}},
       {"label": "Hatch", "win": {"next": {"enemy_mult": 2.0, "kill_naira_mult": 3.0, "contract": "melee", "contract_target": 2,
                                           "contract_naira": 700}, "text": "More."}},
       {"label": "Curse me", "win": {"curse": "random", "text": "Cursed."}}]}
  ]})";

ContentSources StopSources(const char* stops) {
    ContentSources src = test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        perks["perks"].push_back({{"id", "stop_tough"}, {"name", "Tough"}, {"category", "support"}, {"rarity", "epic"}, {"run_only", true},
                                  {"effects", {{{"kind", "incoming_damage_mult"}, {"value", -0.1}}}}});
        perks["perks"].push_back({{"id", "curse_test"}, {"name", "Shaky"}, {"category", "curse"}, {"rarity", "common"},
                                  {"effects", {{{"kind", "no_crits"}}}}});
        eco["run"]["arena_count"] = 6;
    });
    src.stops = stops;
    return src;
}

// Clears the current arena and goes through its reward and shop to the route choice.
void ToRouteChoice(test::Harness& h, double& t) {
    test::ClearArena(h.rc, t);
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
}

// The route choice that leads to the next layer's "?" node (-1: none).
int StopChoiceIndex(const RunController& rc) {
    const auto& layers = rc.state().run_map.layers;
    const auto& next = layers[static_cast<std::size_t>(rc.state().map_layer + 1)];
    const auto& choices = rc.RouteChoices();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node >= 0 && next[static_cast<std::size_t>(choices[i].node)].stop) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace

TEST_CASE("stops: one a layer from the second, min_gap apart, never a boss's layer, the same for a seed", "[stops]") {
    const auto content = test::Load(StopSources(kStops));
    test::Harness a(content), b(content);
    REQUIRE(a.rc.StartRun("alpha", 7).ok());
    REQUIRE(b.rc.StartRun("alpha", 7).ok());
    const auto& layers = a.rc.state().run_map.layers;
    REQUIRE(layers.size() == 6);
    for (std::size_t d = 0; d < layers.size(); ++d) {
        const auto stops = std::count_if(layers[d].begin(), layers[d].end(), [](const RunMapNode& n) { return n.stop; });
        INFO("layer " << d);
        // At chance 1 and a gap of 2: layers 1, 3 and 5; never the first.
        CHECK(stops == (d % 2 == 1 ? 1 : 0));
        for (std::size_t n = 0; n < layers[d].size(); ++n) CHECK(layers[d][n].stop == b.rc.state().run_map.layers[d][n].stop);
    }

    // A boss's layer keeps its arenas.
    ContentSources withMaps = StopSources(kStops);
    withMaps.maps = R"({"schema_version": 1, "maps": [
      {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
      {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";
    const auto mapped = test::Load(withMaps);
    RunMap map;
    map.layers = {{RunMapNode{}}, {RunMapNode{}, RunMapNode{}}, {RunMapNode{}, RunMapNode{}}};
    map.layers[1][0].map_key = 0;
    map.layers[1][1].map_key = 200;  // a boss in layer 1
    map.layers[2][0].map_key = 0;
    map.layers[2][1].map_key = 0;
    map.layers[2][1].champion = true;
    MarkStops(*mapped, mapped->stops(), 3, map);
    CHECK_FALSE(map.layers[1][0].stop);
    CHECK_FALSE(map.layers[1][1].stop);
    CHECK(map.layers[2][0].stop);        // the champion's node is never the stop
    CHECK_FALSE(map.layers[2][1].stop);
    // Off: none.
    StopsConfig off = mapped->stops();
    off.enabled = false;
    RunMap none;
    none.layers = {{RunMapNode{}}, {RunMapNode{}, RunMapNode{}}};
    MarkStops(*mapped, off, 3, none);
    CHECK_FALSE(none.layers[1][0].stop);
    CHECK_FALSE(none.layers[1][1].stop);
}

TEST_CASE("a stop: its scene, a choice paid or refused, its outcome in the layer's place, then the next route", "[stops]") {
    test::Harness h(test::Load(StopSources(kStops)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    const int toStop = StopChoiceIndex(h.rc);
    REQUIRE(toStop >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(toStop), t).ok());
    CHECK(h.rc.phase() == Phase::Stop);
    const StopDef* stop = h.rc.CurrentStop();
    REQUIRE(stop != nullptr);
    CHECK(stop->id == "gift");
    CHECK(h.rc.BeginArena(t).code == ErrorCode::WrongPhase);  // no arena while the stop waits

    // The cost nobody has: refused, nothing changes.
    CHECK_FALSE(h.rc.StopChoiceOpen(1, false));
    CHECK(h.rc.ChooseStop(1, false, t).code == ErrorCode::InsufficientFunds);
    CHECK(h.rc.phase() == Phase::Stop);

    const std::int64_t before = h.rc.state().supplies.balance();
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    CHECK(h.rc.state().supplies.balance() == before + 500);
    CHECK(h.rc.state().perks.count("stop_tough") == 1);
    CHECK(h.rc.state().stop_result == "Yours.");
    // The stop's result in the layer's place: arena 2 is the stop, no fight, no score.
    REQUIRE(h.rc.state().results.size() == 2);
    CHECK(h.rc.state().results[1].stop_id == "gift");
    CHECK(h.rc.state().results[1].stop_title == "A Gift");
    CHECK(h.rc.state().results[1].stop_choice == "Take it");
    CHECK(h.rc.state().results[1].score == 0);
    CHECK(h.rc.state().arena_index == 2);
    CHECK(h.rc.phase() == Phase::RouteSelection);
    CHECK_FALSE(h.rc.RouteChoices().empty());
    // The next arena is arena 3, on the layer after the stop's.
    REQUIRE(h.rc.ChooseRoute(0, t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    CHECK(h.rc.state().arena_index == 3);
    CHECK(h.rc.state().map_layer == 2);
}

TEST_CASE("a stop's pick: its offer, then the next route without the shop", "[stops]") {
    test::Harness h(test::Load(StopSources(kStops)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(2, false, t).ok());
    CHECK(h.rc.phase() == Phase::RewardSelection);
    CHECK_FALSE(h.rc.state().reward_offer.empty());
    CHECK(h.rc.RerollReward().code != ErrorCode::Ok);  // a stop's pick is not rerolled
    REQUIRE(h.rc.ChooseReward(0).ok());
    CHECK(h.rc.phase() == Phase::RouteSelection);
    CHECK_FALSE(h.rc.state().route_chosen);
    CHECK_FALSE(h.rc.RouteChoices().empty());
}

TEST_CASE("a stop's fight: its arena on the stop's map with its time, the prize when it is cleared", "[stops]") {
    test::Harness h(test::Load(StopSources(kFightStops)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    CHECK(h.rc.phase() == Phase::RouteSelection);
    CHECK(h.rc.state().route_chosen);  // the stop's own arena comes next
    REQUIRE(h.rc.BeginArena(t).ok());
    const StopArenaMods* mods = h.rc.ArenaStopMods();
    REQUIRE(mods != nullptr);
    CHECK(mods->fight == "ambush");
    REQUIRE(h.rc.ArenaTimeLeft(t + 10.0).has_value());
    CHECK(*h.rc.ArenaTimeLeft(t + 10.0) == Catch::Approx(20.0));
    CHECK(h.rc.CompleteArena(t + 10.0).code() == ErrorCode::ArenaNotComplete);
    const std::int64_t before = h.rc.state().supplies.balance();
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 31.0);  // its time is up, whatever is left
    REQUIRE(done.ok());
    CHECK(done->stop_title == "Brawl");
    CHECK(done->stop_id.empty());  // a fight is an arena: its score counts
    CHECK(h.rc.state().supplies.balance() >= before + 1000);
}

TEST_CASE("a stop's next-arena changes: the enemy budget, the kills' Naira, a contract; a random curse", "[stops]") {
    test::Harness h(test::Load(StopSources(kFightStops)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(1, false, t).ok());
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(2.0));
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
    REQUIRE(h.rc.ChooseRoute(0, t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    const RouteDef* route = h.rc.content().FindRoute(h.rc.state().route_id);
    REQUIRE(route != nullptr);
    CHECK(h.rc.state().arenas.back().budget == 2 * route->enemy_budget);
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
    CHECK(h.rc.ArenaStopMods()->kill_naira_mult == Catch::Approx(3.0));
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.0));  // taken by the arena
    // No melee kills: the contract fails, its Naira never comes.
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
    const std::int64_t before = h.rc.state().supplies.balance();
    REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
    CHECK(h.rc.state().supplies.balance() < before + 700);

    // A random curse from stops.json's list.
    test::Harness c(test::Load(StopSources(kFightStops)));
    REQUIRE(c.rc.StartRun("alpha", 7).ok());
    double u = 0.0;
    ToRouteChoice(c, u);
    REQUIRE(c.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(c.rc)), u).ok());
    REQUIRE(c.rc.ChooseStop(2, false, u).ok());
    CHECK(c.rc.state().perks.count("curse_test") == 1);
    CHECK(c.rc.HasPerkEffect(EffectKind::NoCrits));
}

TEST_CASE("run-only perks: only a stop grants them; the resume point keeps the stops", "[stops]") {
    const auto content = test::Load(StopSources(kStops));
    const PerkDef* tough = content->FindPerk("stop_tough");
    REQUIRE(tough != nullptr);
    CHECK(CheckPerk(*tough, PerkGateInput{}) == PerkGate::RunOnly);
    test::Harness h(content);
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK_FALSE(h.rc.DevGrantPerk("stop_tough").ok());

    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    RunState copy = h.rc.state();
    copy.stop_next.enemy_mult = 1.5;
    copy.stop_next.supply_drop = {{772, 1}};
    copy.stop_flags.insert("soldier");
    copy.next_reward_choices = 4;
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(copy), back).ok());
    CHECK(back.results[1].stop_id == "gift");
    CHECK(back.results[1].stop_title == "A Gift");
    CHECK(back.stops_met == std::vector<std::string>{"gift"});
    CHECK(back.stop_next.enemy_mult == Catch::Approx(1.5));
    REQUIRE(back.stop_next.supply_drop.size() == 1);
    CHECK(back.stop_next.supply_drop[0].first == 772);
    CHECK(back.stop_flags.count("soldier") == 1);
    CHECK(back.next_reward_choices == 4);
    for (std::size_t d = 0; d < copy.run_map.layers.size(); ++d) {
        for (std::size_t n = 0; n < copy.run_map.layers[d].size(); ++n) CHECK(back.run_map.layers[d][n].stop == copy.run_map.layers[d][n].stop);
    }
}

TEST_CASE("the shipped stops.json loads: sixteen stops of three choices, their perks run-only, their curses curses", "[stops]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const StopsConfig& stops = shipped.content->stops();
    CHECK(stops.enabled);
    REQUIRE(stops.stops.size() == 16);
    // Appended, never inserted: the online wire names a stop by its place in the list (online_intermission_run.h).
    CHECK(stops.stops.front().id == "cache");
    CHECK(stops.stops.back().id == "chela");
    for (const StopDef& s : stops.stops) {
        INFO(s.id);
        CHECK(s.choices.size() == 3);
        for (const StopChoice& c : s.choices) {
            // The game's menu font: letters, digits, space, comma, period, hyphen.
            CHECK(std::all_of(c.label.begin(), c.label.end(), [](char ch) {
                return std::isalnum(static_cast<unsigned char>(ch)) || ch == ' ' || ch == ',' || ch == '.' || ch == '-';
            }));
        }
    }
    for (const std::string& id : stops.curses) {
        const PerkDef* p = shipped.content->FindPerk(id);
        REQUIRE(p != nullptr);
        CHECK(p->IsCurse());
    }
}

// Hunted names its hunter (the user, 2026-12-04: "the text should say "the executioner is coming" or "you hear a chainsaw in the
// distance" or "you sense a hiden being""): a line for each big one that can break in, one for any other.
TEST_CASE("the shipped break-ins: each big one has its line after Hunted's choice, and comes to a boss as an elite", "[stops]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const auto& cfg = r.content->economy().break_ins;
    CHECK(cfg.boss_elite);
    CHECK(cfg.warning == "You sense a hidden being.");
    const auto line = [&](const std::string& cls) {
        for (const auto& [c, l] : cfg.warnings) {
            if (c == cls) return l;
        }
        return std::string();
    };
    for (const std::string& cls : cfg.classes) {
        INFO(cls);
        CHECK_FALSE(line(cls).empty());
    }
    CHECK(line("uEm20") == "The Executioner is coming.");  // the Executioner Majini
    CHECK(line("uEm22").find("chainsaw") != std::string::npos);
    const StopDef* hunted = r.content->stops().Find("hunted");
    REQUIRE(hunted != nullptr);
    CHECK(std::any_of(hunted->choices.begin(), hunted->choices.end(), [](const StopChoice& c) { return c.win.next.break_in_start; }));
    // The loader refuses a line for something that is not an enemy class.
    ContentSources bad = test::EditFixture([](nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        eco["break_ins"] = {{"enabled", false}, {"warnings", {{"chainsaw", "You hear a chainsaw."}}}};
    });
    CHECK_FALSE(Content::LoadFromStrings(bad).ok());
}

// ---- Chela's Dream: a swarm fight on a named map, after the first boss (the Next Improvements workshop, 2026-12-10: "Chela's
// dream, which is to survive 60 seconds of an ambush of reapers"; decided: 3 Reapers at once, falling ends the run, after the
// first boss) ----------------------------------------------------------------------------------------------------------------

namespace {

// "dream": a swarm of uEm34 on stage 5 (where it is in the roster, a special as the Mines' Reaper is), 3 at once for 60 s.
constexpr const char* kSwarmStops = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "stops": [
    {"id": "dream", "kind": "FIGHT", "title": "A Dream", "scene": "Reapers.",
     "choices": [
       {"label": "Live it", "win": {"next": {"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60,
                                             "kill_naira_mult": 8, "map": 5}, "text": "Survive."},
        "fight_win": {"naira": 12000, "text": "Awake."}},
       {"label": "Wake up", "win": {"text": "Nothing."}}]}
  ]})";

constexpr const char* kSwarmMaps = R"({"schema_version": 1, "maps": [
  {"id": "plain_map", "name": "Plain Map", "stage": 4, "max_alive": 8, "min_player_distance": 500,
   "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm10", "weight": 1}]},
  {"id": "reaper_map", "name": "Reaper Map", "stage": 5, "max_alive": 8, "min_player_distance": 500,
   "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000], [3000, 0, 0], [0, 0, 3000]],
   "roster": [{"class": "uEm10", "weight": 10}, {"class": "uEm34", "weight": 1, "special": true}]}]})";

// The Reapers' one-an-arena cap, as the shipped economy has it.
ContentSources SwarmSources(const char* stops) {
    ContentSources src = test::EditFixture([](nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        eco["run"]["arena_count"] = 6;
        eco["enemy_threat"] = {{"enabled", true}, {"max_per_arena", {{"uEm34", 1}}}};
    });
    src.stops = stops;
    src.maps = kSwarmMaps;
    return src;
}

}  // namespace

TEST_CASE("a stop's after_bosses: never drawn before the run has passed that many boss layers", "[stops]") {
    StopsConfig config;
    StopDef early, dream;
    early.id = "early";
    dream.id = "dream";
    dream.after_bosses = 1;
    config.stops = {early, dream};
    for (int layer = 1; layer < 40; ++layer) {
        INFO(layer);
        const StopDef* before = DrawStop(config, 7, layer, {}, 0);
        REQUIRE(before != nullptr);
        CHECK(before->id == "early");
        // Even with every other stop met, the one for later stays out (the met one comes again).
        CHECK(DrawStop(config, 7, layer, {"early"}, 0)->id == "early");
        // One boss behind: it can come, and does when the other was met.
        CHECK(DrawStop(config, 7, layer, {"early"}, 1)->id == "dream");
    }
    // A config of later stops only: nothing to draw before the first boss.
    StopsConfig later;
    later.stops = {dream};
    CHECK(DrawStop(later, 7, 3, {}, 0) == nullptr);
    CHECK(DrawStop(later, 7, 3, {}, 1) != nullptr);
}

TEST_CASE("a swarm fight: on its map, its class alone, so many at once past its one-an-arena cap, on its time, its prize", "[stops]") {
    const auto content = test::Load(SwarmSources(kSwarmStops));
    test::Harness h(content);  // no map stage yet: arena 1 has no director, its plain kills clear it
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    const int stopRoute = StopChoiceIndex(h.rc);
    REQUIRE(stopRoute >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(stopRoute), t).ok());
    REQUIRE(h.rc.phase() == Phase::Stop);
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    // The node took the fight's map, with no guests and no big one breaking in: the adapter loads stage 5.
    CHECK(h.rc.PlannedMapKey() == 5);
    const RunMapNode& node = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer)]
                                                        [static_cast<std::size_t>(h.rc.state().map_node)];
    CHECK(node.guests.empty());
    CHECK(node.break_in.empty());
    CHECK(h.rc.state().stop_next.fight == "swarm");

    // A save in between keeps the swarm.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.swarm_class == "uEm34");
    CHECK(back.stop_next.swarm_alive == 3);
    CHECK(back.stop_next.map == 5);

    h.rc.SetMapStage(5);
    REQUIRE(h.rc.BeginArena(t).ok());
    const Director* d = h.rc.director();
    REQUIRE(d != nullptr);
    REQUIRE(d->map().roster.size() == 1);
    CHECK(d->map().roster[0].unit_class == "uEm34");
    CHECK_FALSE(d->map().roster[0].special);
    CHECK(d->map().max_alive == 3);
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
    CHECK(h.rc.ArenaStopMods()->kill_naira_mult == Catch::Approx(8.0));
    REQUIRE(h.rc.ArenaTimeLeft(t + 10.0).has_value());
    CHECK(*h.rc.ArenaTimeLeft(t + 10.0) == Catch::Approx(50.0));

    // Three at once, Reapers only, though the economy allows one an arena; a dead one is replaced.
    const std::array<double, 3> far{90000.0, 0.0, 90000.0};
    std::vector<SpawnRequest> asked;
    for (int i = 0; i < 20; ++i) {
        for (SpawnRequest& r : h.rc.DirectorTick(t + 1.0 + i * 0.5, far)) asked.push_back(std::move(r));
    }
    REQUIRE(asked.size() == 3);
    for (std::size_t i = 0; i < asked.size(); ++i) {
        CHECK(asked[i].unit_class == "uEm34");
        h.rc.DirectorSpawned(asked[i].ticket, "reaper" + std::to_string(i));
    }
    for (int i = 0; i < 10; ++i) CHECK(h.rc.DirectorTick(t + 12.0 + i * 0.5, far).empty());  // three alive: no more
    KillEvent kill;
    kill.now = t + 20.0;
    kill.by_player = true;
    kill.enemy_id = "reaper0";
    kill.enemy_class = "uEm34";
    const KillOutcome paid = h.rc.OnEnemyKilled(kill);
    CHECK(paid.counted);
    // A Reaper pays 8 times a kill (Chela's Dream: about 1,500 on the routes after the first boss).
    CHECK(static_cast<double>(paid.supplies_awarded) >= 7.0 * h.rc.content().economy().supplies.per_kill);
    std::vector<SpawnRequest> again;
    for (int i = 0; i < 10 && again.empty(); ++i) again = h.rc.DirectorTick(t + 21.0 + i * 0.5, far);
    REQUIRE(again.size() == 1);
    CHECK(again[0].unit_class == "uEm34");

    // Not over before its time; at its time, whatever is left standing, with its prize.
    CHECK(h.rc.CompleteArena(t + 30.0).code() == ErrorCode::ArenaNotComplete);
    const std::int64_t before = h.rc.state().supplies.balance();
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 61.0);
    REQUIRE(done.ok());
    CHECK(done->stop_title == "A Dream");
    CHECK(h.rc.state().supplies.balance() >= before + 12000);
}

TEST_CASE("the shipped Chela's Dream: after the first boss, on The Mines, 3 Reapers for 60 s or 2 for 30, a way out", "[stops]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const StopDef* chela = shipped.content->stops().Find("chela");
    REQUIRE(chela != nullptr);
    CHECK(chela->after_bosses == 1);
    REQUIRE(chela->choices.size() == 3);
    const StopArenaMods& live = chela->choices[0].win.next;
    CHECK(live.fight == "swarm");
    CHECK(live.swarm_class == "uEm34");
    CHECK(live.swarm_alive == 3);
    CHECK(live.time_limit == Catch::Approx(60.0));
    CHECK(live.map == 1);
    CHECK(chela->choices[0].fight_win.naira == 12000);
    const StopArenaMods& half = chela->choices[1].win.next;
    CHECK(half.swarm_alive == 2);
    CHECK(half.time_limit == Catch::Approx(30.0));
    CHECK(chela->choices[1].fight_win.naira == 6000);
    CHECK(chela->choices[2].win.next.fight.empty());  // Wake up
    // The Mines has the Reapers in its own roster: they load with the stage.
    const MapDef* mines = shipped.content->FindMapByStage(1);
    REQUIRE(mines != nullptr);
    CHECK(std::any_of(mines->roster.begin(), mines->roster.end(), [](const MapEnemy& e) { return e.unit_class == "uEm34"; }));
}

TEST_CASE("a swarm fight's rules are checked when stops.json loads", "[stops]") {
    const auto loads = [](const std::string& next) {
        const std::string stops = R"({"schema_version": 1, "stops": [{"id": "s", "kind": "FIGHT", "title": "S", "scene": "S.",
          "choices": [{"label": "Go", "win": {"next": )" + next + R"(, "text": "Go."}, "fight_win": {"naira": 1, "text": "Won."}}]}]})";
        ContentSources src = SwarmSources(kSwarmStops);
        src.stops = stops;
        return Content::LoadFromStrings(src).ok();
    };
    CHECK(loads(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60, "map": 5})"));
    CHECK(loads(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60})"));  // on the stop's own map
    CHECK_FALSE(loads(R"({"fight": "swarm", "swarm_class": "uEm34", "time_limit": 60})"));               // how many at once?
    CHECK_FALSE(loads(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3})"));               // for how long?
    CHECK_FALSE(loads(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60, "map": 4})"));  // not in its roster
    CHECK_FALSE(loads(R"({"fight": "swarm", "swarm_class": "uEm99", "swarm_alive": 3, "time_limit": 60})"));  // in no roster
    CHECK_FALSE(loads(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60, "map": 77})"));  // no such map
    CHECK_FALSE(loads(R"({"fight": "ambush", "time_limit": 60, "swarm_alive": 3})"));  // a swarm's fields on another fight
    CHECK_FALSE(loads(R"({"enemy_mult": 2.0, "map": 5})"));                            // a map with no fight
    // A fight is never a boss's arena: a map with a boss can't be named.
    const auto withLair = [](const std::string& next) {
        ContentSources src = SwarmSources(kSwarmStops);
        src.maps = R"({"schema_version": 1, "maps": [
          {"id": "reaper_map", "name": "Reaper Map", "stage": 5, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}, {"class": "uEm34", "special": true}]},
          {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "roster": [{"class": "uEm34"}],
           "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";
        src.stops = R"({"schema_version": 1, "stops": [{"id": "s", "kind": "FIGHT", "title": "S", "scene": "S.",
          "choices": [{"label": "Go", "win": {"next": )" + next + R"(, "text": "Go."}, "fight_win": {"naira": 1, "text": "Won."}}]}]})";
        return Content::LoadFromStrings(src).ok();
    };
    CHECK(withLair(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60, "map": 5})"));
    CHECK_FALSE(withLair(R"({"fight": "swarm", "swarm_class": "uEm34", "swarm_alive": 3, "time_limit": 60, "map": 200})"));
    CHECK_FALSE(withLair(R"({"fight": "ambush", "time_limit": 60, "map": 200})"));
}

TEST_CASE("a swarm whose stage never loaded: a timed fight of the map's own enemies, without the swarm's kill pay", "[stops]") {
    test::Harness h(test::Load(SwarmSources(kSwarmStops)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    const int stopRoute = StopChoiceIndex(h.rc);
    REQUIRE(stopRoute >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(stopRoute), t).ok());
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    CHECK(h.rc.PlannedMapKey() == 5);
    h.rc.SetMapStage(4);  // the game stayed on stage 4, which has no Reapers
    REQUIRE(h.rc.BeginArena(t).ok());
    const Director* d = h.rc.director();
    REQUIRE(d != nullptr);
    CHECK(d->map().roster.size() == 1);
    CHECK(d->map().roster[0].unit_class == "uEm10");
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
    CHECK(h.rc.ArenaStopMods()->kill_naira_mult == Catch::Approx(1.0));
    REQUIRE(h.rc.ArenaTimeLeft(t + 10.0).has_value());
    CHECK(*h.rc.ArenaTimeLeft(t + 10.0) == Catch::Approx(50.0));
}
