#include <algorithm>
#include <cstdio>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "rm/routes.h"
#include "test_support.h"

using namespace rm;

namespace {

// Four arenas with names: the snapshot titles route offers with them.
constexpr const char* kArenas = R"({"schema_version": 1, "maps": [
  {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a2", "name": "Arena Two", "stage": 2, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a3", "name": "Arena Three", "stage": 103, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]}]})";

// The same with a boss arena.
constexpr const char* kArenasWithBoss = R"({"schema_version": 1, "maps": [
  {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a2", "name": "Arena Two", "stage": 2, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a3", "name": "Arena Three", "stage": 103, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0], [900, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";

int Tier(const Content& c, const RunMapNode& n) { return c.FindRoute(n.route_id)->difficulty_tier; }

}  // namespace

TEST_CASE("each regular online fork offers both surveyed arenas when eligible", "[routes][online_continuation]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    for (int start : {0, 1}) {
        for (std::uint64_t seed = 0; seed < 32; ++seed) {
            auto rng = Rng::Derive(seed, streams::kRoute);
            const auto map = GenerateRunMap(*content.content, rng, {0, 1}, start, {3, {}, -1});
            for (std::size_t layer = 0; layer + 1 < map.layers.size(); ++layer) {
                for (const auto& node : map.layers[layer]) {
                    std::set<int> offered;
                    for (int next : node.next) offered.insert(map.layers[layer + 1][next].map_key);
                    REQUIRE(offered == std::set<int>{0, 1});
                }
            }
        }
    }
}

TEST_CASE("the run map has one layer per arena, a single start and two links per later node", "[routes]") {
    const auto content = test::LoadFixture();
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*content, rng, {0, 1, 2, 3, 103, 104}, 2);
        REQUIRE(map.layers.size() == static_cast<std::size_t>(content->economy().run.arena_count));
        REQUIRE(map.layers[0].size() == 1);
        CHECK(map.layers[0][0].route_id == content->economy().run.starting_route);
        CHECK(map.layers[0][0].map_key == 2);
        CHECK(map.layers[0][0].next == std::vector<int>{0, 1, 2});  // the start reaches all of layer 1
        for (std::size_t l = 1; l < map.layers.size(); ++l) {
            REQUIRE(map.layers[l].size() == 3);
            std::vector<int> parents(3, 0);
            for (const RunMapNode& p : map.layers[l - 1]) {
                for (const int n : p.next) ++parents[static_cast<std::size_t>(n)];
            }
            for (const int count : parents) CHECK(count > 0);  // every node can be reached
            for (const RunMapNode& n : map.layers[l]) {
                if (l + 1 == map.layers.size()) {
                    CHECK(n.next.empty());
                } else {
                    REQUIRE(n.next.size() == 2);
                    CHECK(n.next[1] == n.next[0] + 1);  // neighbours
                }
            }
        }
    }
}

TEST_CASE("run map tiers rise with depth and every choice has a safer and a harder option", "[routes]") {
    const auto content = test::LoadFixture();  // tiers 1, 2, 3; three arenas
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*content, rng, {}, -1);
        for (const RunMapNode& n : map.layers[1]) CHECK((Tier(*content, n) == 1 || Tier(*content, n) == 2));
        for (const RunMapNode& n : map.layers[2]) CHECK((Tier(*content, n) == 2 || Tier(*content, n) == 3));
        for (std::size_t l = 0; l + 1 < map.layers.size(); ++l) {
            for (const RunMapNode& from : map.layers[l]) {
                std::set<int> tiers;
                for (const int n : from.next) tiers.insert(Tier(*content, map.layers[l + 1][static_cast<std::size_t>(n)]));
                CHECK(tiers.size() == 2);
            }
        }
        // Without a pool the adapter picks the arenas.
        for (const auto& layer : map.layers) {
            for (const RunMapNode& n : layer) CHECK(n.map_key == -1);
        }
    }
}

TEST_CASE("run map arenas differ within a layer and from the arena before", "[routes]") {
    const auto content = test::LoadFixture();
    const std::vector<int> pool{0, 1, 2, 3, 4, 5, 103, 104};
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*content, rng, pool, -1);
        CHECK(std::find(pool.begin(), pool.end(), map.layers[0][0].map_key) != pool.end());
        for (std::size_t l = 1; l < map.layers.size(); ++l) {
            std::set<int> keys;
            for (const RunMapNode& n : map.layers[l]) {
                CHECK(std::find(pool.begin(), pool.end(), n.map_key) != pool.end());
                CHECK(keys.insert(n.map_key).second);
            }
            for (const RunMapNode& p : map.layers[l - 1]) {
                for (const int n : p.next) CHECK(map.layers[l][static_cast<std::size_t>(n)].map_key != p.map_key);
            }
        }
    }
    // A pool smaller than a layer repeats arenas rather than leaving nodes without one.
    Rng rng = Rng::Derive(7, streams::kRoute);
    const RunMap small = GenerateRunMap(*content, rng, {5}, -1);
    for (const auto& layer : small.layers) {
        for (const RunMapNode& n : layer) CHECK(n.map_key == 5);
    }
}

TEST_CASE("the run map is the same for the same seed", "[routes]") {
    const auto content = test::LoadFixture();
    auto make = [&](std::uint64_t seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        return GenerateRunMap(*content, rng, {0, 1, 2, 3, 103}, -1);
    };
    auto flat = [](const RunMap& m) {
        std::string s;
        for (const auto& layer : m.layers) {
            for (const RunMapNode& n : layer) s += std::to_string(n.map_key) + n.route_id + ";";
        }
        return s;
    };
    CHECK(flat(make(11)) == flat(make(11)));
    bool differs = false;
    for (std::uint64_t seed = 12; seed < 40 && !differs; ++seed) differs = flat(make(seed)) != flat(make(11));
    CHECK(differs);
}

TEST_CASE("route choices are the run map's next nodes and the run follows the chosen one", "[routes]") {
    ContentSources src = test::FixtureSources();
    src.maps = kArenas;
    test::Harness h(test::Load(src));
    h.rc.SetArenaPool({0, 1, 2, 103}, 1);
    REQUIRE(h.rc.StartRun("alpha", 99).ok());
    CHECK(h.rc.PlannedMapKey() == 1);
    CHECK(h.rc.Snapshot(0.0).arena_name == "Arena One");
    double t = 0.0;
    for (int arena = 1; arena <= 3; ++arena) {
        test::ClearArena(h.rc, t);
        REQUIRE(h.rc.ContinueToRewards().ok());
        if (arena == 3) break;
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        const RunState& st = h.rc.state();
        const RunMapNode& here = st.run_map.layers[static_cast<std::size_t>(st.map_layer)][static_cast<std::size_t>(st.map_node)];
        const auto& choices = h.rc.RouteChoices();
        REQUIRE(choices.size() == here.next.size());
        const RunSnapshot snap = h.rc.Snapshot(t);
        REQUIRE(snap.route_offers.size() == choices.size());
        for (std::size_t i = 0; i < choices.size(); ++i) {
            const RunMapNode& node = st.run_map.layers[static_cast<std::size_t>(st.map_layer) + 1][static_cast<std::size_t>(choices[i].node)];
            CHECK(choices[i].node == here.next[i]);
            CHECK(choices[i].map_key == node.map_key);
            CHECK(choices[i].route_id == node.route_id);
            // Titled with the arena and its tier; the detail names the route and what follows.
            const RouteDef& route = *h.rc.content().FindRoute(node.route_id);
            CHECK(snap.route_offers[i].title == h.rc.content().FindMapByStage(node.map_key)->name);
            CHECK(snap.route_offers[i].map_key == node.map_key);  // the NEXT ROUTE row's picture (2026-11-29)
            CHECK(snap.route_offers[i].tier == route.difficulty_tier);
            CHECK(snap.route_offers[i].detail.find(route.name + ", " + std::to_string(route.enemy_budget) + " enemies") == 0);
            CHECK(snap.route_offers[i].detail.find(arena == 1 ? "\nThen " : "\nThe last arena of the run.") != std::string::npos);
            if (arena == 1) {
                // The two arenas after this choice, by name.
                const auto& after = st.run_map.layers[2];
                const std::string a = h.rc.content().FindMapByStage(after[static_cast<std::size_t>(node.next[0])].map_key)->name;
                const std::string b = h.rc.content().FindMapByStage(after[static_cast<std::size_t>(node.next[1])].map_key)->name;
                CHECK(snap.route_offers[i].detail.find("\nThen " + a + " or " + b + ".") != std::string::npos);
            }
            // Each line fits the game's help box (two lines of 56 characters).
            const std::string& d = snap.route_offers[i].detail;
            CHECK(d.find('\n') <= 56);
            CHECK(d.size() - d.find('\n') - 1 <= 56);
        }
        const std::size_t pick = choices.size() - 1;
        const int key = choices[pick].map_key;
        const std::string route = choices[pick].route_id;
        REQUIRE(h.rc.ChooseRoute(pick).ok());
        CHECK(h.rc.PlannedMapKey() == key);
        CHECK(h.rc.state().route_id == route);
        CHECK(h.rc.state().map_layer == arena);
        t += 100.0;
    }
    CHECK(h.rc.phase() == Phase::RunComplete);
    // The snapshot's run map marks where the run is.
    const RunSnapshot end = h.rc.Snapshot(t);
    REQUIRE(end.run_map.size() == 3);
    int current = 0;
    for (const auto& layer : end.run_map) {
        for (const RunMapNodeView& v : layer) current += v.current ? 1 : 0;
    }
    CHECK(current == 1);
    CHECK(end.run_map[2][static_cast<std::size_t>(h.rc.state().map_node)].current);
}

TEST_CASE("route choices roll their routes' curses, never the same one twice", "[routes]") {
    const auto content = test::LoadFixture();  // r2 has curse_chance 1.0, r1a none
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        std::vector<RouteChoice> choices(3);
        choices[0].route_id = "r1a";
        choices[1].route_id = "r2";
        choices[2].route_id = "r2";
        RollRouteCurses(*content, rng, choices, {});
        CHECK(choices[0].curse_perk_id.empty());
        REQUIRE_FALSE(choices[1].curse_perk_id.empty());
        CHECK(content->FindPerk(choices[1].curse_perk_id)->IsCurse());
        CHECK(choices[2].curse_perk_id != choices[1].curse_perk_id);
    }
}

TEST_CASE("with the shipped content every route offer fits the game's help box", "[routes]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    std::vector<int> pool;
    for (const MapDef& m : loaded.content->maps()) {
        if (m.rotation) pool.push_back(m.stage);
    }
    test::Harness h(loaded.content);
    int offers = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        h.rc.SetArenaPool(pool, pool[seed % pool.size()]);
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        double t = 0.0;
        for (int arena = 1; arena <= h.rc.state().arena_count; ++arena) {
            test::ClearArena(h.rc, t);
            REQUIRE(h.rc.ContinueToRewards().ok());
            if (h.rc.phase() == Phase::RunComplete) break;
            REQUIRE(h.rc.ChooseReward(0).ok());
            REQUIRE(h.rc.LeaveShop().ok());
            for (const OfferView& o : h.rc.Snapshot(t).route_offers) {
                INFO(o.title << " | " << o.detail);
                const std::size_t nl = o.detail.find('\n');
                REQUIRE(nl != std::string::npos);
                CHECK(nl <= 56);
                CHECK(o.detail.size() - nl - 1 <= 56);
                CHECK_FALSE(o.title.empty());
                // The game's menu font has no ':' or apostrophe.
                CHECK((o.title + o.detail).find_first_of(":'") == std::string::npos);
                ++offers;
            }
            REQUIRE(h.rc.ChooseRoute(seed % h.rc.RouteChoices().size()).ok());
            t += 100.0;
            // A "?" stop (configs/stops.json): its first choice that is open and no fight, then its pick, then the next route.
            if (h.rc.phase() == Phase::Stop) {
                const StopDef* stop = h.rc.CurrentStop();
                REQUIRE(stop != nullptr);
                std::size_t pick = stop->choices.size();
                for (std::size_t i = 0; i < stop->choices.size() && pick == stop->choices.size(); ++i) {
                    const StopChoice& c = stop->choices[i];
                    if (h.rc.StopChoiceOpen(i, false) && c.win.next.fight.empty() && c.lose.next.fight.empty()) pick = i;
                }
                REQUIRE(pick < stop->choices.size());
                REQUIRE(h.rc.ChooseStop(pick, false, t).ok());
                if (h.rc.phase() == Phase::RewardSelection) REQUIRE(h.rc.ChooseReward(0).ok());
                if (h.rc.phase() == Phase::RunComplete) break;
                REQUIRE(h.rc.phase() == Phase::RouteSelection);
                ++arena;  // the stop was that layer's
                REQUIRE(h.rc.ChooseRoute(0).ok());
                if (h.rc.phase() == Phase::Stop) FAIL("two stops in a row");
            }
        }
        REQUIRE(h.rc.EndRun().ok());
    }
    CHECK(offers > 200);
}

TEST_CASE("boss arenas only end the run map, reached from every node before", "[routes]") {
    ContentSources src = test::FixtureSources();
    src.maps = kArenasWithBoss;
    const auto content = test::Load(src);  // three arenas: start, one layer, the boss
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*content, rng, {0, 1, 2, 103, 200}, -1);
        REQUIRE(map.layers.size() == 3);
        CHECK(map.layers[0][0].map_key != 200);
        for (const RunMapNode& n : map.layers[1]) {
            CHECK(n.map_key != 200);
            CHECK(n.next == std::vector<int>{0});  // every node leads to the boss
        }
        REQUIRE(map.layers[2].size() == 1);
        CHECK(map.layers[2][0].map_key == 200);
        CHECK(Tier(*content, map.layers[2][0]) == 3);  // the highest tier
    }
    // Without a boss in the pool the last layer is a normal one.
    Rng rng = Rng::Derive(1, streams::kRoute);
    const RunMap plain = GenerateRunMap(*content, rng, {0, 1, 2, 103}, -1);
    CHECK(plain.layers.back().size() == 3);
}

TEST_CASE("a run ends on the boss: offered by name, its death alone clears the arena", "[routes]") {
    ContentSources src = test::FixtureSources();
    src.maps = kArenasWithBoss;
    test::Harness h(test::Load(src));
    h.rc.SetArenaPool({0, 1, 2, 103, 200}, 0);
    REQUIRE(h.rc.StartRun("alpha", 5).ok());
    double t = 0.0;
    for (int arena = 1; arena <= 2; ++arena) {
        test::ClearArena(h.rc, t);
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        const RunSnapshot snap = h.rc.Snapshot(t);
        if (arena == 1) {
            for (const OfferView& o : snap.route_offers) CHECK(o.detail.find("\nThen Beast.") != std::string::npos);
        } else {
            REQUIRE(snap.route_offers.size() == 1);
            CHECK(snap.route_offers[0].boss);
            CHECK(snap.route_offers[0].title == "Beast");
            CHECK(snap.route_offers[0].detail.find("Boss fight, rewards x") == 0);
            CHECK(snap.route_offers[0].detail.find("\nThe last arena of the run.") != std::string::npos);
        }
        REQUIRE(h.rc.ChooseRoute(0).ok());
        t += 100.0;
    }
    CHECK(h.rc.PlannedMapKey() == 200);
    h.rc.SetMapStage(200);  // the adapter loaded the boss arena
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.DirectorActive());
    CHECK(h.rc.RemainingEnemies() == 1);
    const auto spawns = h.rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].unit_class == "uEm40");
    CHECK(spawns[0].hp == 5000);
    h.rc.DirectorSpawned(spawns[0].ticket, "beast");
    // Anything else dying (the boss's own minions) does not count.
    KillEvent minion;
    minion.now = t + 2.0;
    minion.by_player = true;
    minion.enemy_id = "minion";
    CHECK(h.rc.OnEnemyKilled(minion).ignored);
    CHECK_FALSE(h.rc.IsArenaComplete());
    KillEvent boss = minion;
    boss.enemy_id = "beast";
    CHECK(h.rc.OnEnemyKilled(boss).counted);
    CHECK(h.rc.IsArenaComplete());
    const auto result = h.rc.CompleteArena(t + 30.0);
    REQUIRE(result.ok());
    // Results name the map played and mark the boss arena, for the run's results screen.
    CHECK(result->boss);
    REQUIRE(h.rc.content().FindMapByStage(200) != nullptr);
    CHECK(result->arena_name == h.rc.content().FindMapByStage(200)->name);
    CHECK_FALSE(result->arena_name.empty());
    // The boss is the last arena: no reward after it, the run is complete.
    CHECK(h.rc.RewardOffer().empty());
    REQUIRE(h.rc.ContinueToRewards().ok());
    CHECK(h.rc.phase() == Phase::RunComplete);
    const auto summary = h.rc.EndRun();
    REQUIRE(summary.ok());
    CHECK(summary->final_arena == result->arena_name);
    CHECK(summary->arenas.back().boss);
}

TEST_CASE("offline route champions: some forks offer a champion arena, never two in a row, never a boss layer", "[routes]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    const Content& c = *loaded.content;
    const auto& ch = c.economy().champions;
    REQUIRE(ch.route_chance > 0.0);
    std::vector<int> pool;
    for (const MapDef& m : c.maps()) {
        if (m.rotation) pool.push_back(m.stage);
    }
    test::Harness h(loaded.content);
    int layersSeen = 0, marked = 0;
    for (std::uint64_t seed = 1; seed <= 80; ++seed) {
        h.rc.SetArenaPool(pool, pool[seed % pool.size()]);
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        const auto& layers = h.rc.state().run_map.layers;
        bool last = false;
        for (std::size_t l = 0; l < layers.size(); ++l) {
            int here = 0;
            bool bossLayer = false;
            for (const RunMapNode& n : layers[l]) {
                const MapDef* m = c.FindMapByStage(n.map_key);
                bossLayer = bossLayer || (m != nullptr && m->boss);
                if (!n.champion) continue;
                ++here;
                REQUIRE(m != nullptr);
                CHECK(ch.For(*m) != nullptr);  // its map has a champion
                CHECK(n.break_in.empty());     // a champion arena has no big one breaking in
            }
            CHECK(here <= 1);
            if (here == 1) {
                CHECK_FALSE(bossLayer);
                CHECK_FALSE(last);
                CHECK(static_cast<int>(l) + 1 >= ch.route_from_arena);
                CHECK(layers[l].size() > 1);  // a fork
            }
            last = here == 1;
            marked += here;
            ++layersSeen;
        }
        REQUIRE(h.rc.AbandonRun(0.0).ok());
        REQUIRE(h.rc.EndRun().ok());
    }
    CHECK(marked > 0);
    CHECK(marked * 4 < layersSeen);  // some forks, not most
}

TEST_CASE("an offline route champion: its offer names it, the arena is its fight, its rewards x1.5, no boss beaten", "[routes]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const Content& c = *loaded.content;
    std::vector<int> pool;
    for (const MapDef& m : c.maps()) {
        if (m.rotation) pool.push_back(m.stage);
    }
    test::Harness h(loaded.content);
    // A run whose second arena may be a champion fight.
    std::uint64_t seed = 0;
    int node = -1;
    for (std::uint64_t s = 1; s <= 400 && node < 0; ++s) {
        h.rc.SetArenaPool(pool, pool[s % pool.size()]);
        REQUIRE(h.rc.StartRun("chris", s).ok());
        const auto& layer = h.rc.state().run_map.layers[1];
        for (std::size_t n = 0; n < layer.size(); ++n) {
            if (layer[n].champion) node = static_cast<int>(n);
        }
        if (node >= 0) {
            seed = s;
        } else {
            REQUIRE(h.rc.AbandonRun(0.0).ok());
            REQUIRE(h.rc.EndRun().ok());
        }
    }
    REQUIRE(node >= 0);
    INFO("seed " << seed);
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    const auto choices = h.rc.RouteChoices();
    std::size_t pick = choices.size();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node == node) pick = i;
    }
    REQUIRE(pick < choices.size());
    const RunMapNode& planned = h.rc.state().run_map.layers[1][static_cast<std::size_t>(node)];
    const MapDef* map = c.FindMapByStage(planned.map_key);
    REQUIRE(map != nullptr);
    const auto* champion = c.economy().champions.For(*map);
    REQUIRE(champion != nullptr);
    const RouteDef* route = c.FindRoute(planned.route_id);
    REQUIRE(route != nullptr);
    char want[64];
    std::snprintf(want, sizeof(want), "rewards x%.2f", route->reward_mult * c.economy().champions.route_reward_mult);
    bool offered = false;
    for (const OfferView& o : h.rc.Snapshot(30.0).route_offers) {
        if (o.map_key != planned.map_key || o.detail.find("Champion fight, the " + champion->name) == std::string::npos) continue;
        offered = true;
        CHECK(o.detail.find(want) != std::string::npos);
        CHECK(o.detail.find("credits") == std::string::npos);
    }
    CHECK(offered);
    REQUIRE(h.rc.ChooseRoute(pick).ok());
    const auto bossesBefore = h.rc.profile().stats.bosses_beaten;
    h.rc.SetMapStage(planned.map_key);
    REQUIRE(h.rc.BeginArena(40.0).ok());
    REQUIRE(h.rc.DirectorActive());
    REQUIRE(h.rc.director()->map().boss.has_value());
    CHECK(h.rc.director()->map().boss->name == champion->name);
    REQUIRE(h.rc.Champion() != nullptr);
    CHECK(h.rc.Champion()->unit_class == champion->unit_class);
    // Its adds come as its health falls.
    CHECK(h.rc.ChampionHealth(0.5, 41.0) > 0);
    // Beating it opens no boss.
    double now = 42.0;
    int unit = 0;
    while (!h.rc.IsArenaComplete() && now < 200.0) {
        for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
            const std::string id = "c" + std::to_string(++unit);
            h.rc.DirectorSpawned(r.ticket, id);
            if (!r.boss) continue;
            KillEvent k;
            k.now = now;
            k.by_player = true;
            k.enemy_id = id;
            k.target_is_boss = true;
            h.rc.OnEnemyKilled(k);
        }
        now += 1.0;
    }
    CHECK(h.rc.IsArenaComplete());
    h.sink.Clear();
    REQUIRE(h.rc.CompleteArena(now).ok());
    CHECK(h.rc.profile().stats.bosses_beaten == bossesBefore);
    // Its clear pays route_reward_mult times the route's.
    std::int64_t clear = -1;
    for (const Event& e : h.sink.events) {
        if (e.type != EventType::CurrencyChanged) continue;
        const FieldValue* why = e.Find("reason");
        const std::string* reason = why != nullptr ? std::get_if<std::string>(why) : nullptr;
        if (reason == nullptr || *reason != "arena_clear") continue;
        if (const FieldValue* delta = e.Find("delta")) {
            if (const auto* v = std::get_if<std::int64_t>(delta)) clear = *v;
        }
    }
    const double expected = static_cast<double>(c.economy().supplies.per_arena_clear) * route->reward_mult * c.economy().champions.route_reward_mult;
    CHECK(static_cast<double>(clear) == Catch::Approx(expected).margin(1.0));
}
