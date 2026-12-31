#include <algorithm>
#include <functional>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "rm/rosters.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// Four maps, each with its own Majini kind; three have a special of their own.
constexpr const char* kMaps = R"({"schema_version": 1, "maps": [
  {"id": "town", "name": "Town", "stage": 0, "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm10", "weight": 10}, {"class": "uEm22", "special": true, "weight": 2}]},
  {"id": "village", "name": "Village", "stage": 1, "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm12", "weight": 10, "profiles": [{"weight": 1, "fields": {"arm": 459103, "plaga": 1}}]},
              {"class": "uEm0b", "special": true}]},
  {"id": "lab", "name": "Lab", "stage": 2, "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm14", "weight": 10}, {"class": "uEm32", "special": true, "weight": 4}]},
  {"id": "dock", "name": "Dock", "stage": 3, "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm10", "weight": 6}]}]})";

json Rosters() {
    return {{"enabled", true},      {"from_arena", 2},      {"normal_guests", 1}, {"special_guests", 1},
            {"max_classes", 4},     {"normal_share", 0.35}, {"special_share", 0.5},
            {"guests", {{"uEm10", 0}, {"uEm12", 1}, {"uEm14", 2}, {"uEm22", 0}, {"uEm0b", 1}, {"uEm32", 2}}}};
}

ContentSources Sources(const json& rosters = Rosters()) {
    ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, json& economy) { economy["run_rosters"] = rosters; });
    src.maps = kMaps;
    return src;
}

bool Has(const MapDef& m, const std::string& unit_class) {
    return std::any_of(m.roster.begin(), m.roster.end(), [&](const MapEnemy& e) { return e.unit_class == unit_class; });
}

const MapEnemy* Entry(const MapDef& m, const std::string& unit_class) {
    for (const MapEnemy& e : m.roster) {
        if (e.unit_class == unit_class) return &e;
    }
    return nullptr;
}

std::vector<int> Rotation(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation) out.push_back(m.stage);
    }
    return out;
}

}  // namespace

TEST_CASE("a guest is its home map's roster entry", "[rosters]") {
    const auto c = test::Load(Sources());
    const std::optional<MapEnemy> village = GuestEntry(*c, "uEm12");
    REQUIRE(village);
    CHECK(village->home == 1);
    REQUIRE(village->profiles.size() == 1);
    CHECK(ProfileArm(village->profiles[0]) == 459103);
    CHECK(GuestEntry(*c, "uEm32")->special);
    CHECK_FALSE(GuestEntry(*c, "uEm40"));  // not listed: it does not travel
    CHECK(GuestHomes(*c, {"uEm12", "uEm0b", "uEm32"}) == "Village and Lab");
    CHECK(GuestHomes(*c, {"uEm12", "uEm14", "uEm22"}) == "Village, Lab and Town");
    CHECK(GuestHomes(*c, {}).empty());
}

TEST_CASE("guests join a map's roster with their share of the picks", "[rosters]") {
    const auto c = test::Load(Sources());
    const MapDef& town = *c->FindMapByStage(0);
    const MapDef arena = WithGuests(*c, town, {"uEm12", "uEm32", "uEm10", "uEm40"});
    REQUIRE(arena.roster.size() == 4);  // its own uEm10 stays as it is, uEm40 does not travel
    const MapEnemy* tribal = Entry(arena, "uEm12");
    const MapEnemy* licker = Entry(arena, "uEm32");
    REQUIRE(tribal != nullptr);
    REQUIRE(licker != nullptr);
    CHECK(tribal->home == 1);
    CHECK(Entry(arena, "uEm10")->home == -1);
    // 35 percent of the normal picks: 10 * 0.35 / 0.65; half of the special ones: 2 * 0.5 / 0.5.
    CHECK(tribal->weight == Catch::Approx(10.0 * 0.35 / 0.65));
    CHECK(licker->weight == Catch::Approx(2.0));
    CHECK(licker->special);
    // A map without specials of its own: the special guest keeps its home weight.
    const MapDef dock = WithGuests(*c, *c->FindMapByStage(3), {"uEm32"});
    CHECK(Entry(dock, "uEm32")->weight == Catch::Approx(4.0));
    // No guests: the map as it is.
    CHECK(WithGuests(*c, town, {}).roster.size() == 2);
}

TEST_CASE("guests come from the second arena on, never one the map has, within the class cap", "[rosters]") {
  // max_classes 4: every map takes a normal and a special guest; 3: the maps with two classes
  // of their own only the normal one.
  for (const int cap : {4, 3}) {
    json rosters = Rosters();
    rosters["max_classes"] = cap;
    const auto c = test::Load(Sources(rosters));
    const std::vector<int> pool = Rotation(*c);
    int planned = 0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        RunMap map = GenerateRunMap(*c, route, pool, -1);
        Rng roster = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, roster, map);
        for (const RunMapNode& n : map.layers[0]) CHECK(n.guests.empty());
        for (std::size_t l = 1; l < map.layers.size(); ++l) {
            for (const RunMapNode& n : map.layers[l]) {
                const MapDef& m = *c->FindMapByStage(n.map_key);
                INFO("seed " << seed << " layer " << l << " " << m.name);
                int normal = 0, special = 0;
                std::set<std::string> distinct(n.guests.begin(), n.guests.end());
                CHECK(distinct.size() == n.guests.size());
                for (const std::string& g : n.guests) {
                    CHECK_FALSE(Has(m, g));
                    (GuestEntry(*c, g)->special ? special : normal) += 1;
                }
                CHECK(normal == 1);  // every map can take one: three Majini kinds, one its own
                CHECK(static_cast<int>(m.roster.size() + n.guests.size()) <= cap);
                CHECK(special == (static_cast<int>(m.roster.size()) + 1 < cap ? 1 : 0));
                planned += static_cast<int>(n.guests.size());
            }
        }
    }
    CHECK(planned > 1000);
  }
    // Disabled: no guests at all.
    json off = Rosters();
    off["enabled"] = false;
    const auto plain = test::Load(Sources(off));
    Rng route = Rng::Derive(1, streams::kRoute);
    RunMap map = GenerateRunMap(*plain, route, Rotation(*plain), -1);
    Rng roster = Rng::Derive(1, streams::kRoster);
    PlanRunRosters(*plain, roster, map);
    for (const auto& layer : map.layers) {
        for (const RunMapNode& n : layer) CHECK(n.guests.empty());
    }
}

TEST_CASE("the plan prefers classes the run has not fielded yet", "[rosters]") {
    const auto c = test::Load(Sources());
    // Village (uEm12) first, then Town (uEm10): of the Majini kinds only the Lab's soldiers are new.
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        RunMap map;
        map.layers = {{RunMapNode{1, "r1a", {0}, {}}}, {RunMapNode{0, "r2", {}, {}}}};
        Rng rng = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, rng, map);
        REQUIRE_FALSE(map.layers[1][0].guests.empty());
        CHECK(map.layers[1][0].guests[0] == "uEm14");
        // Its special: the Village's uEm0b was fielded, the Lab's Licker was not.
        REQUIRE(map.layers[1][0].guests.size() == 2);
        CHECK(map.layers[1][0].guests[1] == "uEm32");
    }
}

TEST_CASE("the plan follows each path: what one way in fielded does not hold back another", "[rosters]") {
    json rosters = Rosters();
    rosters["from_arena"] = 3;  // only the last layer: the paths into it are the maps' own enemies
    const auto c = test::Load(Sources(rosters));
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        // Dock -> Village -> Town, and Dock -> Lab -> Dock.
        RunMap map;
        map.layers = {{RunMapNode{3, "r1a", {0, 1}, {}}},
                      {RunMapNode{1, "r1a", {0}, {}}, RunMapNode{2, "r2", {1}, {}}},
                      {RunMapNode{0, "r2", {}, {}}, RunMapNode{3, "r3", {}, {}}}};
        Rng rng = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, rng, map);
        CHECK(map.layers[1][0].guests.empty());
        const auto& town = map.layers[2][0].guests;
        const auto& dock = map.layers[2][1].guests;
        REQUIRE(town.size() == 2);
        CHECK(town[0] == "uEm14");  // the Village way fielded the tribal Majini, not the soldiers
        CHECK(town[1] == "uEm32");  // nor the Licker
        REQUIRE(dock.size() == 2);
        CHECK(dock[0] == "uEm12");  // the Lab way fielded the soldiers
        CHECK(dock[1] != "uEm32");  // and the Licker
    }
}

TEST_CASE("guests stay at or under the arena's threat level, specials only where they can join", "[rosters]") {
    // Threat levels: the soldiers (2) wait for level 2, every special for level 3.
    const json threat = {{"enabled", true}, {"later_arena_bonus", 1}, {"max_level", 4}, {"specials_from_level", 3},
                         {"weapons", {{"none", 1}, {"5f", 1}}},
                         {"classes", {{"uEm10", 1}, {"uEm12", 1}, {"uEm14", 2}, {"uEm0b", 2}, {"uEm22", 4}, {"uEm32", 3}}}};
    ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, json& economy) {
        economy["run_rosters"] = Rosters();
        economy["enemy_threat"] = threat;
    });
    src.maps = kMaps;
    const auto c = test::Load(src);
    const auto& t = c->economy().enemy_threat;
    std::set<std::string> seen;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        RunMap map = GenerateRunMap(*c, route, Rotation(*c), -1);
        Rng roster = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, roster, map);
        for (std::size_t l = 1; l < map.layers.size(); ++l) {
            for (const RunMapNode& n : map.layers[l]) {
                const int level = t.Level(static_cast<int>(l) + 1, c->FindRoute(n.route_id)->difficulty_tier);
                for (const std::string& g : n.guests) {
                    const MapEnemy e = *GuestEntry(*c, g);
                    INFO("seed " << seed << " level " << level << " guest " << g);
                    CHECK(t.table.Lowest(e) <= level);
                    if (e.special) CHECK(level >= 3);
                    seen.insert(g);
                }
            }
        }
    }
    CHECK(seen.count("uEm14") == 1);
    CHECK(seen.count("uEm32") == 1);
    CHECK(seen.count("uEm22") == 1);  // at level 4
}

TEST_CASE("the same seed plans the same guests, and planning leaves the run map as it was", "[rosters]") {
    const auto c = test::Load(Sources());
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        Rng a = Rng::Derive(seed, streams::kRoute);
        Rng b = Rng::Derive(seed, streams::kRoute);
        RunMap first = GenerateRunMap(*c, a, Rotation(*c), 0);
        const RunMap untouched = GenerateRunMap(*c, b, Rotation(*c), 0);
        RunMap second = untouched;
        Rng r1 = Rng::Derive(seed, streams::kRoster);
        Rng r2 = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, r1, first);
        PlanRunRosters(*c, r2, second);
        for (std::size_t l = 0; l < first.layers.size(); ++l) {
            for (std::size_t n = 0; n < first.layers[l].size(); ++n) {
                CHECK(first.layers[l][n].guests == second.layers[l][n].guests);
                CHECK(first.layers[l][n].map_key == untouched.layers[l][n].map_key);
                CHECK(first.layers[l][n].route_id == untouched.layers[l][n].route_id);
                CHECK(first.layers[l][n].next == untouched.layers[l][n].next);
            }
        }
    }
}

TEST_CASE("a run's later arena fields its guests through the director", "[rosters]") {
    test::Harness h(test::Load(Sources()));
    h.rc.SetArenaPool({0, 1, 2, 3}, 3);  // Dock first: one class of its own
    REQUIRE(h.rc.StartRun("alpha", 9).ok());
    CHECK(h.rc.PlannedGuests().empty());  // the first arena: its own enemies
    test::ClearArena(h.rc, 0.0);          // no stage set: played without the director
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    // The NEXT ROUTE help names where the guests come from (when it fits).
    bool named = false;
    for (const OfferView& o : h.rc.Snapshot(31.0).route_offers) named = named || o.detail.find("Also enemies from ") != std::string::npos;
    CHECK(named);
    REQUIRE(h.rc.ChooseRoute(0).ok());
    const int stage = h.rc.PlannedMapKey();
    const std::vector<std::string> guests = h.rc.PlannedGuests();
    REQUIRE_FALSE(guests.empty());
    const RunSnapshot snap = h.rc.Snapshot(32.0);
    bool listed = false;
    for (const RunMapNodeView& v : snap.run_map[1]) {
        if (v.current) listed = v.guests == guests && !v.guests_from.empty();
    }
    CHECK(listed);
    // A stage other than the planned one (a developer pick) is played without them.
    const std::optional<MapDef> other = h.rc.ArenaMap(stage == 0 ? 1 : 0);
    REQUIRE(other);
    for (const MapEnemy& e : other->roster) CHECK(e.home == -1);

    h.sink.Clear();
    h.rc.SetMapStage(stage);
    REQUIRE(h.rc.BeginArena(40.0).ok());
    REQUIRE(h.rc.DirectorActive());
    for (const std::string& g : guests) CHECK(Has(h.rc.director()->map(), g));
    std::string logged;
    for (const Event& e : h.sink.events) {
        if (e.type != EventType::ArenaStarted) continue;
        if (const FieldValue* v = e.Find("guests")) logged = std::get<std::string>(*v);
    }
    CHECK(logged.find(guests[0]) != std::string::npos);
    // Over the arena the normal guest is spawned among the map's own.
    std::set<std::string> spawned;
    double now = 41.0;
    int unit = 0;
    while (!h.rc.IsArenaComplete() && now < 400.0) {
        for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
            spawned.insert(r.unit_class);
            const std::string id = "u" + std::to_string(++unit);
            h.rc.DirectorSpawned(r.ticket, id);
            KillEvent k;
            k.now = now;
            k.by_player = true;
            k.enemy_id = id;
            h.rc.OnEnemyKilled(k);
        }
        now += 1.0;
    }
    CHECK(spawned.count(guests[0]) == 1);
}

TEST_CASE("a class the adapter cannot create is not picked again that arena", "[rosters]") {
    MapDef map;
    map.id = "m";
    map.name = "M";
    map.stage = 0;
    map.max_alive = 4;
    map.min_player_distance = 0.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}};
    map.roster = {MapEnemy{"uEm10", {}, {}, 1, 1.0}, MapEnemy{"uEm12", {}, {}, 1, 5.0}};
    MapEnemy licker{"uEm32", {}, {}, 1, 1.0};
    licker.special = true;
    map.roster.push_back(licker);
    map.special_after = 0.0;
    Director d(map, 60, 1, 4);
    d.Unavailable("uEm12");
    d.Unavailable("uEm32");
    double now = 0.0;
    int unit = 0;
    std::set<std::string> spawned;
    while (!d.complete() && now < 300.0) {
        for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
            spawned.insert(r.unit_class);
            const std::string id = "u" + std::to_string(++unit);
            d.Spawned(r.ticket, id);
            d.Died(id);
        }
        now += 1.0;
    }
    CHECK(d.complete());
    CHECK(spawned == std::set<std::string>{"uEm10"});
}

TEST_CASE("the shipped rosters plan guests from across the game for every later arena", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const auto& cfg = c.economy().run_rosters;
    REQUIRE(cfg.enabled);
    // Every listed guest resolves to its home map's entry, and the threat table grades it.
    for (const auto& [unit_class, home] : cfg.guests) {
        INFO(unit_class);
        const std::optional<MapEnemy> e = GuestEntry(c, unit_class);
        REQUIRE(e);
        // From a Mercenaries map (their rosters are surveyed), but the dogs: no Mercenaries stage has them, so their
        // entry is the Bridge's (s104), whose campaign area places them (2026-11-24); and Lost in Nightmares' Executioner,
        // the Spencer Mansion's (s700; the New Enemies workshop, 2026-12-12), online too since 2026-12-23 (desk new-enemies-online).
        if (unit_class != "uEm30" && unit_class != "uEm27") CHECK(c.FindMapByStage(home)->stage < 100);
        CHECK_FALSE(e->offline);
        CHECK(c.economy().enemy_threat.table.classes.count(unit_class) == 1);
    }
    const std::vector<int> pool = Rotation(c);
    std::set<std::string> seen;
    int nodes = 0, withGuests = 0, twoNormal = 0;
    for (std::uint64_t seed = 0; seed < 300; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        RunMap map = GenerateRunMap(c, route, pool, -1);
        Rng roster = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(c, roster, map);
        for (std::size_t l = 0; l < map.layers.size(); ++l) {
            for (const RunMapNode& n : map.layers[l]) {
                const MapDef& m = *c.FindMapByStage(n.map_key);
                if (l == 0 || m.boss) {
                    CHECK(n.guests.empty());
                    continue;
                }
                ++nodes;
                withGuests += n.guests.empty() ? 0 : 1;
                // The class cap of the arena's threat level (run_rosters max_classes_by_level).
                const RouteDef* rt = c.FindRoute(n.route_id);
                const int level = c.economy().enemy_threat.Level(static_cast<int>(l) + 1, rt != nullptr ? rt->difficulty_tier : 1);
                // A Town look (MapEnemy::look) is no kind of its own: outside the cap.
                const int own = static_cast<int>(std::count_if(m.roster.begin(), m.roster.end(), [](const MapEnemy& e) { return !e.look; }));
                CHECK(own + static_cast<int>(n.guests.size()) <= std::max(cfg.MaxClasses(level), own));
                int normal = 0;
                for (const std::string& g : n.guests) normal += (GuestEntry(c, g) && !GuestEntry(c, g)->special && g != "uEm30") ? 1 : 0;
                if (level >= 3 && normal >= 2) ++twoNormal;
                for (const std::string& g : n.guests) {
                    CHECK_FALSE(Has(m, g));
                    seen.insert(g);
                }
            }
        }
    }
    CHECK(withGuests * 10 >= nodes * 9);  // nearly every later arena brings someone new
    CHECK(twoNormal > 0);                 // from level 3 two normal guests where there is room (by level)
    CHECK(seen.size() >= cfg.guests.size() - 1);
}

TEST_CASE("economy run_rosters is validated", "[rosters]") {
    auto errors = [](const json& rosters) {
        ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, json& economy) { economy["run_rosters"] = rosters; });
        src.maps = kMaps;
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors(Rosters()).empty());
    json bad = Rosters();
    bad["guests"] = json::object();
    CHECK_FALSE(errors(bad).empty());  // enabled without guests
    bad = Rosters();
    bad["guests"]["uEm14"] = 9;  // no map 9
    CHECK_FALSE(errors(bad).empty());
    bad = Rosters();
    bad["guests"]["uEm14"] = 0;  // Town has no uEm14
    CHECK_FALSE(errors(bad).empty());
    bad = Rosters();
    bad["guests"]["uPl00"] = 0;
    CHECK_FALSE(errors(bad).empty());
    bad = Rosters();
    bad["normal_share"] = 1.0;
    CHECK_FALSE(errors(bad).empty());
    bad = Rosters();
    bad["max_classes"] = 0;
    CHECK_FALSE(errors(bad).empty());
    bad = Rosters();
    bad["unknown"] = 1;
    CHECK_FALSE(errors(bad).empty());
}

TEST_CASE("a guest always_from_level joins every arena from that level, whatever the class cap", "[rosters]") {
    // The soldiers (threat 2) always from level 2: every arena from the second (its route's tier plus one).
    const json threat = {{"enabled", true}, {"later_arena_bonus", 1}, {"max_level", 4}, {"specials_from_level", 3},
                         {"weapons", {{"none", 1}, {"5f", 1}}},
                         {"classes", {{"uEm10", 1}, {"uEm12", 1}, {"uEm14", 2}, {"uEm0b", 2}, {"uEm22", 4}, {"uEm32", 3}}}};
    json rosters = Rosters();
    rosters["always_from_level"] = {{"uEm14", 2}};
    rosters["max_classes"] = 2;  // the maps' own two (or one) leave no room for it otherwise
    ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, json& economy) {
        economy["run_rosters"] = rosters;
        economy["enemy_threat"] = threat;
    });
    src.maps = kMaps;
    const auto c = test::Load(src);
    REQUIRE(c->economy().run_rosters.always_from_level.at("uEm14") == 2);
    int arenas = 0;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        RunMap map = GenerateRunMap(*c, route, Rotation(*c), -1);
        Rng roster = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, roster, map);
        for (std::size_t l = 0; l < map.layers.size(); ++l) {
            for (const RunMapNode& n : map.layers[l]) {
                const MapDef* m = c->FindMapByStage(n.map_key);
                if (m == nullptr || m->boss) continue;
                const bool has = std::find(n.guests.begin(), n.guests.end(), "uEm14") != n.guests.end();
                INFO("seed " << seed << " arena " << l + 1 << " map " << m->id);
                if (l == 0) CHECK_FALSE(has);  // the first arena keeps its own
                else if (!Has(*m, "uEm14")) {
                    CHECK(has);
                    ++arenas;
                }
            }
        }
    }
    CHECK(arenas > 50);

    // Validated: it must be a guest, at a level.
    json notGuest = Rosters();
    notGuest["always_from_level"] = {{"uEm30", 3}};
    const auto errors = Content::LoadFromStrings(Sources(notGuest)).errors;
    CHECK(std::any_of(errors.begin(), errors.end(), [](const std::string& e) { return e.find("must be one of the guests") != std::string::npos; }));
    json badLevel = Rosters();
    badLevel["always_from_level"] = {{"uEm14", 0}};
    const auto errors2 = Content::LoadFromStrings(Sources(badLevel)).errors;
    CHECK(std::any_of(errors2.begin(), errors2.end(), [](const std::string& e) { return e.find("must be a level") != std::string::npos; }));
}

TEST_CASE("the shipped dogs bite for 60 percent of what they would (economy enemy_damage)", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    CHECK(r.content->economy().enemy_damage.at("uEm30") == Catch::Approx(0.6));  // the user, 2026-11-28: "they hit too hard"
    test::Harness h(r.content);
    REQUIRE(h.rc.StartRun("chris", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    IncomingContext bite{1.0, 100.0, 1000.0, 1000.0};
    bite.attacker_class = "uEm30";
    IncomingContext punch = bite;
    punch.attacker_class = "uEm10";
    const double dog = h.rc.ComputeIncoming(bite).raw_multiplier;
    const double majini = h.rc.ComputeIncoming(punch).raw_multiplier;
    CHECK(dog == Catch::Approx(majini * 0.6));
    IncomingContext unknown = bite;
    unknown.attacker_class.clear();
    CHECK(h.rc.ComputeIncoming(unknown).raw_multiplier == Catch::Approx(majini));
}

// The elites' chance is the arena's own: from_arena takes the base chance, an arena before it none (the review of
// 2026-11-28: one arena early, 7 percent in the first). The shipped mini-bosses start in the second arena.
TEST_CASE("elites: the first arena's chance is the arena's own", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const EconomyConfig::Elites& el = r.content->economy().elites;
    REQUIRE(el.from_arena >= 1);
    Profile beaten;
    beaten.stats.bosses_beaten.insert(el.unlock);
    test::Harness h(r.content, beaten);
    h.rc.SetMapStage(r.content->maps().front().stage);  // a Mercenaries map: its director
    REQUIRE(h.rc.StartRun("chris", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.director() != nullptr);
    CHECK(h.rc.state().arena_index == 1);
    CHECK(h.rc.director()->elite_chance() == Catch::Approx(el.from_arena == 1 ? el.chance : 0.0));
}

// Elites are rare mini-bosses (the user, 2026-11-28: "Affixes, very rare, also can work with mini-bosses").
TEST_CASE("the shipped elites are rare mini-bosses", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const auto& el = r.content->economy().elites;
    CHECK(el.affixes.size() == 5);
    CHECK(el.max_alive == 1);
    CHECK(el.max_chance <= 0.06);  // very rare (the user, 2026-11-28)
    CHECK(el.hp_mult >= 2.0);
    CHECK(el.key);
}

// Keys are few, so a chest is a choice (the user, 2026-11-28: "make keys less easy to get, as you can see I end up with a
// bunch of them, it should be a choice to open chests").
TEST_CASE("the shipped keys are rare and few are carried", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const auto& keys = r.content->economy().keys;
    CHECK(keys.enabled);
    CHECK(keys.drop_chance <= 0.03);  // about one key in 40 kills (was 0.08)
    CHECK(keys.max == 3);             // was 9
}

TEST_CASE("economy enemy_damage is validated", "[rosters]") {
    const auto errors = [](const nlohmann::json& shares) {
        ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, nlohmann::json& economy) { economy["enemy_damage"] = shares; });
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors({{"uEm30", 0.6}}).empty());
    for (const nlohmann::json& bad : {nlohmann::json{{"dog", 0.6}}, nlohmann::json{{"uEm30", 0.0}}, nlohmann::json{{"uEm30", "x"}},
                                      nlohmann::json::array()}) {
        INFO(bad.dump());
        const auto e = errors(bad);
        CHECK(std::any_of(e.begin(), e.end(), [](const std::string& x) { return x.find("enemy_damage") != std::string::npos; }));
    }
}

TEST_CASE("the shipped dogs: a guest from the Bridge, from level 2, in every arena from level 4, likelier as it grows", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const EconomyConfig& eco = r.content->economy();
    CHECK(eco.enemy_threat.table.Class("uEm30") == 2);
    CHECK(eco.enemy_threat.table.ClassWeight("uEm30", 4) > eco.enemy_threat.table.ClassWeight("uEm30", 2));
    CHECK(eco.run_rosters.guests.at("uEm30") == 104);
    CHECK(eco.run_rosters.always_from_level.at("uEm30") == 4);  // the user, 2026-11-24: "dogs too agressive"
    const std::optional<MapEnemy> dog = GuestEntry(*r.content, "uEm30");
    REQUIRE(dog);
    CHECK_FALSE(dog->special);
    CHECK(dog->max_alive == 2);  // a pair, not a crowd (the playtests: "too many dogs at the same time", "less dogs at one time")
    CHECK(eco.enemy_threat.table.ClassWeight("uEm30", 2) < 1.0);  // rarer than an equal weight below the top level
    for (const int stage : {104, 500}) {
        const MapDef* m = r.content->FindMapByStage(stage);
        REQUIRE(m != nullptr);
        CHECK(Has(*m, "uEm30"));
    }
}


TEST_CASE("run_rosters by level: the counts of the arena's threat level, the flat ones without", "[rosters]") {
    EconomyConfig::RunRosters r;
    r.normal_guests = 1;
    r.special_guests = 1;
    r.max_classes = 5;
    r.normal_guests_by_level = {1, 1, 2, 2};
    r.max_classes_by_level = {5, 5, 6, 7};
    CHECK(r.NormalGuests(0) == 1);   // threat off: the flat count
    CHECK(r.NormalGuests(2) == 1);
    CHECK(r.NormalGuests(3) == 2);
    CHECK(r.NormalGuests(9) == 2);   // past the list: its last
    CHECK(r.SpecialGuests(4) == 1);  // no list: the flat count
    CHECK(r.MaxClasses(3) == 6);
    CHECK(r.MaxClasses(4) == 7);
}

namespace {
MapDef CapMap() {
    MapDef map;
    map.id = "mines";
    map.name = "Mines";
    map.stage = 1;
    map.max_alive = 4;
    map.max_specials = 3;
    map.min_player_distance = 0.0;
    map.special_after = 0.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    map.roster = {MapEnemy{"uEm10", {}, {}, 1, 1.0}};
    MapEnemy reaper{"uEm34", {}, {}, 1, 50.0};
    reaper.special = true;
    map.roster.push_back(reaper);
    return map;
}
// The classes a director asks for over a whole arena, every unit killed at once; the first `fail` requests of
// `failing` fail.
std::vector<std::string> PlayOut(Director& d, const std::string& failing = "", int fail = 0) {
    std::vector<std::string> asked;
    double now = 0.0;
    int unit = 0;
    while (!d.complete() && now < 600.0) {
        for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
            asked.push_back(r.unit_class);
            if (r.unit_class == failing && fail > 0) {
                --fail;
                d.SpawnFailed(r.ticket);
                continue;
            }
            const std::string id = "u" + std::to_string(++unit);
            d.Spawned(r.ticket, id);
            d.Died(id);
        }
        now += 1.0;
    }
    return asked;
}
}  // namespace

TEST_CASE("max_per_arena keeps a class to that many in one arena (the Reapers' one), failed spawns aside", "[rosters]") {
    // Without the cap the special comes back every time it dies.
    Director free(CapMap(), 40, 3, 11);
    const std::vector<std::string> before = PlayOut(free);
    CHECK(std::count(before.begin(), before.end(), "uEm34") > 1);
    // With it: one Reaper in the whole arena, and the arena still clears on its budget.
    ArenaThreat threat;
    threat.table.max_per_arena["uEm34"] = 1;
    Director capped(CapMap(), 40, 3, 11, threat);
    const std::vector<std::string> after = PlayOut(capped);
    CHECK(capped.complete());
    CHECK(std::count(after.begin(), after.end(), "uEm34") == 1);
    // A Reaper whose spawn fails is given back: the one that comes is still one.
    Director retried(CapMap(), 40, 3, 11, threat);
    const std::vector<std::string> again = PlayOut(retried, "uEm34", 1);
    CHECK(retried.complete());
    CHECK(std::count(again.begin(), again.end(), "uEm34") == 2);  // asked twice: once failed, once spawned
}

TEST_CASE("the shipped Reapers come once an arena at most", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    CHECK(r.content->economy().enemy_threat.table.MaxPerArena("uEm34") == 1);
    CHECK(r.content->economy().enemy_threat.table.MaxPerArena("uEm10") == 0);
    // The Mines at the highest level, over its whole budget: one Reaper.
    const MapDef* mines = r.content->FindMapByStage(1);
    REQUIRE(mines != nullptr);
    Director d(*mines, 60, 4, 5, r.content->economy().enemy_threat.ForArena(6, 4));
    const std::vector<std::string> asked = PlayOut(d);
    CHECK(d.complete());
    CHECK(std::count(asked.begin(), asked.end(), "uEm34") == 1);
}

TEST_CASE("a big one breaks in as soon as its share of the budget is dead, with its health and name", "[rosters]") {
    MapDef map = CapMap();
    map.roster.resize(1);  // the Majini alone
    map.max_alive = 2;
    ArenaThreat threat;
    MapEnemy chainsaw{"uEm22", {0x7015B}, {}, 1, 1.0};
    chainsaw.special = true;
    threat.break_in = ArenaThreat::BreakIn{chainsaw, 7000, 0.5, "Chainsaw Majini"};
    Director d(map, 10, 1, 21, threat);
    double now = 0.0;
    int unit = 0, breakIns = 0, deadAtBreakIn = -1, aliveAfter = -1;
    std::vector<std::string> alive;
    while (!d.complete() && now < 300.0) {
        for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
            const std::string id = "u" + std::to_string(++unit);
            d.Spawned(r.ticket, id);
            if (r.break_in) {
                ++breakIns;
                deadAtBreakIn = d.dead();
                aliveAfter = d.alive() + d.pending();
                CHECK(r.unit_class == "uEm22");
                CHECK(r.hp == 7000);
                CHECK(r.break_in_name == "Chainsaw Majini");
                CHECK(r.arm == 0x7015B);
            }
            alive.push_back(id);
        }
        // One dies a second (the big one last of all).
        if (!alive.empty()) {
            d.Died(alive.front());
            alive.erase(alive.begin());
        }
        now += 1.0;
    }
    CHECK(d.complete());
    CHECK(breakIns == 1);
    CHECK(deadAtBreakIn == 5);  // at once when half of the budget of 10 is dead, no refill pause
    CHECK(aliveAfter <= 3);
    CHECK(d.break_in_done());
}

TEST_CASE("Public Assembly keeps Salvador out of the fenced Majini entrances, even on a rescue", "[director][rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const MapDef* map = r.content->FindMapByStage(0);
    REQUIRE(map != nullptr);
    const auto chainsaw = GuestEntry(*r.content, "uEm22");
    REQUIRE(chainsaw);
    ArenaThreat threat;
    threat.break_in = ArenaThreat::BreakIn{*chainsaw, 9000, 0.0, "Dr. Salvador"};

    // Prefer only the entrance from run_0187, then each of the three where Executioners got stuck.
    constexpr std::array<double, 3> entrances[] = {
        {-1810.5, 300.0, 14.6}, {-2091.8, 221.5, -1460.3}, {-1646.2, 233.0, -1442.7}, {-1885.3, 219.0, -1461.6}};
    for (const auto& fence : entrances) {
        CAPTURE(fence);
        const auto onlyFence = [&](const auto& p) { return p == fence; };
        Director d(*map, 2, 1, 21, threat);
        const auto pair = d.Tick(0.0, std::nullopt, onlyFence);
        REQUIRE(pair.size() == 2);
        REQUIRE(pair[0].break_in);
        CHECK(pair[0].pos != fence);
        CHECK(std::find(map->special_points.begin(), map->special_points.end(), pair[0].pos) != map->special_points.end());
        CHECK(pair[1].pos == fence);  // regular Majini can still climb in
        d.Spawned(pair[0].ticket, "doctor");
        CHECK_FALSE(d.Relocate("doctor", std::nullopt, onlyFence));
        CHECK(d.Relocate("doctor", std::nullopt));
    }
}

TEST_CASE("a big one not loaded on the stage is dropped; one that fails tries again, three times at most", "[rosters]") {
    MapDef map = CapMap();
    map.roster.resize(1);
    ArenaThreat threat;
    threat.break_in = ArenaThreat::BreakIn{MapEnemy{"uEm22", {}, {}, 1, 1.0}, 7000, 0.3, "Chainsaw Majini"};
    Director missing(map, 12, 1, 3, threat);
    missing.Unavailable("uEm22");
    const std::vector<std::string> asked = PlayOut(missing);
    CHECK(missing.complete());
    CHECK(std::count(asked.begin(), asked.end(), "uEm22") == 0);
    CHECK(missing.break_in_done());
    Director failing(map, 12, 1, 3, threat);
    const std::vector<std::string> tried = PlayOut(failing, "uEm22", 5);
    CHECK(failing.complete());
    CHECK(std::count(tried.begin(), tried.end(), "uEm22") == 3);  // three failed tries, then dropped
}

TEST_CASE("the shipped big ones break into some later arenas: a class the arena does not hold, at its level", "[rosters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const auto& cfg = c.economy().break_ins;
    REQUIRE(cfg.enabled);
    const std::vector<int> pool = Rotation(c);
    int eligible = 0, planned = 0;
    std::set<std::string> seen;
    for (std::uint64_t seed = 0; seed < 300; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        RunMap map = GenerateRunMap(c, route, pool, -1);
        Rng roster = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(c, roster, map);
        std::vector<std::vector<std::string>> guests;
        for (const auto& layer : map.layers)
            for (const RunMapNode& n : layer) guests.push_back(n.guests);
        Rng big = Rng::Derive(seed, streams::kBreakIn);
        PlanBreakIns(c, big, map);
        RunMap again = map;
        Rng big2 = Rng::Derive(seed, streams::kBreakIn);
        PlanBreakIns(c, big2, again);  // the same seed plans the same
        std::size_t k = 0;
        for (std::size_t l = 0; l < map.layers.size(); ++l) {
            for (std::size_t i = 0; i < map.layers[l].size(); ++i) {
                const RunMapNode& n = map.layers[l][i];
                CHECK(n.guests == guests[k++]);  // planning them never touches the guests
                CHECK(n.break_in == again.layers[l][i].break_in);
                const MapDef& m = *c.FindMapByStage(n.map_key);
                const RouteDef* rt = c.FindRoute(n.route_id);
                const int arena = static_cast<int>(l) + 1;
                const int level = c.economy().enemy_threat.Level(arena, rt != nullptr ? rt->difficulty_tier : 1);
                const bool can = arena >= cfg.from_arena && !m.boss && level >= cfg.from_level;
                if (can) ++eligible;
                if (n.break_in.empty()) continue;
                ++planned;
                seen.insert(n.break_in);
                INFO(m.name << " arena " << arena << " level " << level << " " << n.break_in);
                CHECK(can);
                CHECK(std::find(cfg.classes.begin(), cfg.classes.end(), n.break_in) != cfg.classes.end());
                CHECK_FALSE(Has(m, n.break_in));
                CHECK(std::find(n.guests.begin(), n.guests.end(), n.break_in) == n.guests.end());
                const std::optional<MapEnemy> e = GuestEntry(c, n.break_in);
                REQUIRE(e);
                CHECK(c.economy().enemy_threat.table.Lowest(*e) <= level);
            }
        }
    }
    REQUIRE(eligible > 0);
    // About its chance of the arenas that may have one (some have no class left to send).
    CHECK(planned * 100 >= eligible * 20);
    CHECK(planned * 100 <= eligible * 40);
    CHECK(seen.size() >= 3);
}

TEST_CASE("Ascension's Marked arenas: big ones break in from arena 2, at any threat level, more often", "[rosters][ascension]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const std::vector<int> pool = Rotation(c);
    BreakInOverrides marked;
    marked.from_arena = 2;
    marked.chance = 1.0;
    marked.from_level = 1;
    marked.threat_add = 1;  // level 12 has Higher threat too
    int plain = 0, more = 0;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        RunMap map = GenerateRunMap(c, route, pool, -1);
        Rng roster = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(c, roster, map);
        RunMap overridden = map;
        Rng a = Rng::Derive(seed, streams::kBreakIn), b = Rng::Derive(seed, streams::kBreakIn);
        PlanBreakIns(c, a, map);
        PlanBreakIns(c, b, overridden, marked);
        for (std::size_t l = 0; l < map.layers.size(); ++l) {
            for (std::size_t i = 0; i < map.layers[l].size(); ++i) {
                plain += map.layers[l][i].break_in.empty() ? 0 : 1;
                const RunMapNode& n = overridden.layers[l][i];
                if (n.break_in.empty()) continue;
                ++more;
                CHECK(l + 1 >= 2);  // never the first arena
                CHECK_FALSE(c.FindMapByStage(n.map_key)->boss);
            }
        }
    }
    CHECK(more > plain * 2);  // every arena that has a class to send, not about a third
}

TEST_CASE("economy break_ins, max_per_arena and the by-level counts are validated", "[rosters]") {
    auto errors = [](const std::function<void(json&)>& change) {
        ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, json& economy) {
            economy["run_rosters"] = Rosters();
            economy["champions"] = {{"classes", json::array({{{"class", "uEm22"}, {"name", "Chainsaw Majini"}, {"hp", 7000}}})}};
            economy["break_ins"] = {{"enabled", true}, {"classes", json::array({"uEm22"})}};
            change(economy);
        });
        src.maps = kMaps;
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors([](json&) {}).empty());
    CHECK_FALSE(errors([](json& e) { e["break_ins"]["classes"] = json::array({"uEm14"}); }).empty());  // no champion
    CHECK_FALSE(errors([](json& e) { e["run_rosters"]["guests"].erase("uEm22"); }).empty());          // does not travel
    CHECK_FALSE(errors([](json& e) { e["break_ins"]["classes"] = json::array(); }).empty());          // enabled, none
    CHECK_FALSE(errors([](json& e) { e["break_ins"]["at"] = 1.0; }).empty());
    CHECK_FALSE(errors([](json& e) { e["break_ins"]["chance"] = -0.1; }).empty());
    CHECK_FALSE(errors([](json& e) { e["break_ins"]["when"] = 1; }).empty());
    CHECK_FALSE(errors([](json& e) { e["champions"]["route_chance"] = 1.5; }).empty());
    CHECK_FALSE(errors([](json& e) { e["champions"]["route_reward_mult"] = 0.5; }).empty());
    CHECK_FALSE(errors([](json& e) { e["run_rosters"]["normal_guests_by_level"] = json::array({1, 4}); }).empty());
    CHECK_FALSE(errors([](json& e) { e["run_rosters"]["max_classes_by_level"] = json::array(); }).empty());
    CHECK(errors([](json& e) { e["run_rosters"]["special_guests_by_level"] = json::array({0, 1, 2}); }).empty());
}
