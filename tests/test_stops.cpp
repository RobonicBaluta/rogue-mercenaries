// "?" stops (rm/stops.h; research/run-stops-design.md, the user's Run Events Workshop answers of 2026-12-02): their place on
// the run map, a stop's choice and its outcome in the layer's place, a pick without the shop after it, a fight on the
// stop's own map with its prize, the next arena's changes, the run-only perks' gate, and the resume point.
#include <algorithm>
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

TEST_CASE("the shipped stops.json loads: fifteen stops of three choices, their perks run-only, their curses curses", "[stops]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const StopsConfig& stops = shipped.content->stops();
    CHECK(stops.enabled);
    REQUIRE(stops.stops.size() == 15);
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
