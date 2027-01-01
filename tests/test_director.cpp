#include <algorithm>
#include <cmath>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "rm/director.h"
#include "rm/map_edits.h"
#include "rm/run_controller.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

MapDef TestMap(int max_alive = 3) {
    MapDef map;
    map.id = "test_map";
    map.name = "Test Map";
    map.stage = 4;
    map.max_alive = max_alive;
    map.min_player_distance = 500.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}, {2000, 0, 2000}};
    map.roster = {MapEnemy{"uEm10", {0x70100, 0x70101}, {}, 1, 3.0}, MapEnemy{"uEm22", {}, {}, 3, 1.0}};
    return map;
}

constexpr const char* kMapsJson = R"({"schema_version": 1, "maps": [
  {"id": "test_map", "name": "Test Map", "stage": 4, "max_alive": 3, "min_player_distance": 500,
   "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]], "chests": [[10, 0, 10], [20, 0, 20]],
   "roster": [{"class": "uEm10", "arms": [458992, 458993], "weight": 3}, {"class": "uEm22", "min_tier": 3}]}]})";

}  // namespace

TEST_CASE("the director keeps at most max_alive enemies and refills until the budget is dead", "[director]") {
    Director d(TestMap(3), 7, 1, 42);
    auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 3);  // the first fill comes at once
    for (const auto& r : first) {
        CHECK(r.unit_class == "uEm10");  // uEm22 needs tier 3
        CHECK((r.arm == 0x70100 || r.arm == 0x70101));
        d.Spawned(r.ticket, "u" + std::to_string(r.ticket));
    }
    CHECK(d.Tick(0.1, std::nullopt).empty());  // at the cap
    CHECK(d.alive() == 3);
    CHECK_FALSE(d.Died("stranger"));  // not one of ours
    REQUIRE(d.Died("u1"));
    CHECK_FALSE(d.Died("u1"));  // counted once
    auto refill = d.Tick(1.0, std::nullopt);
    REQUIRE(refill.size() == 1);
    d.Spawned(refill[0].ticket, "u" + std::to_string(refill[0].ticket));
    // Kill everything as it comes; the budget caps the total.
    int spawned = 4;
    double now = 2.0;
    while (!d.complete() && now < 100.0) {
        for (const std::string id : {"u2", "u3", "u4", "u5", "u6", "u7", "u8", "u9"}) d.Died(id);
        for (const auto& r : d.Tick(now, std::nullopt)) {
            d.Spawned(r.ticket, "u" + std::to_string(r.ticket));
            ++spawned;
        }
        now += 1.0;
    }
    CHECK(d.complete());
    CHECK(spawned == 7);
    CHECK(d.dead() == 7);
    CHECK(d.remaining() == 0);
    CHECK(d.Tick(now, std::nullopt).empty());
}

TEST_CASE("failed spawns go back to the budget and bad points are avoided", "[director]") {
    Director d(TestMap(1), 2, 1, 7);
    for (int i = 0; i < 10; ++i) {
        auto r = d.Tick(static_cast<double>(i), std::nullopt);
        REQUIRE(r.size() == 1);
        d.SpawnFailed(r[0].ticket);
    }
    CHECK(d.dead() == 0);
    CHECK(d.alive() == 0);
    auto r = d.Tick(20.0, std::nullopt);
    REQUIRE(r.size() == 1);  // still trying, every point included again once all failed
    d.SpawnFailed(r[0].ticket);
    CHECK(d.Tick(20.1, std::nullopt).empty());  // no retry in the same breath
    CHECK(d.Tick(20.7, std::nullopt).size() == 1);
}

TEST_CASE("a roster with nothing at the run's tier still fills the arena", "[director]") {
    MapDef map = TestMap(2);
    map.roster = {MapEnemy{"uEm22", {}, {}, 3, 1.0}};
    Director d(map, 4, 1, 3);
    const auto r = d.Tick(0.0, std::nullopt);
    REQUIRE(r.size() == 2);
    CHECK(r[0].unit_class == "uEm22");
}

TEST_CASE("shipped maps load and every map can spawn at tier 1", "[director]") {
    ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    for (const MapDef& m : r.content->maps()) {
        INFO(m.id);
        // A boss arena needs one point for a boss without a story spot (the user's Volcano: one
        // chosen in the map editor, 2026-11-20); an arena of waves needs a few.
        CHECK(m.points.size() >= (m.boss ? 1u : 4u));
        if (m.start) {  // the player is moved there: it must be where the map's points are
            const auto& s = *m.start;
            CHECK(std::any_of(m.points.begin(), m.points.end(), [&](const std::array<double, 3>& p) {
                return std::hypot(p[0] - s[0], p[1] - s[1], p[2] - s[2]) < 2500.0;
            }));
        }
        if (m.boss) continue;  // a boss arena spawns its boss alone
        CHECK(std::any_of(m.roster.begin(), m.roster.end(), [](const MapEnemy& e) { return e.min_tier <= 1 && e.weight > 0; }));
    }
}

TEST_CASE("the shipped maps carry player 2's starts the user set in the map editor", "[director]") {
    ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    int starts = 0;
    for (const MapDef& m : r.content->maps()) {
        if (m.start2) ++starts;
    }
    CHECK(starts >= 12);  // 2026-11-22: twelve maps
    const MapDef* village = nullptr;
    for (const MapDef& m : r.content->maps()) {
        if (m.stage == 202) village = &m;
    }
    REQUIRE(village != nullptr);
    REQUIRE(village->start2);
    CHECK((*village->start2)[0] == Catch::Approx(-7312.4));
    CHECK((*village->start2)[1] == Catch::Approx(420.0));
    // The Engine Room's lower floor is the small enemies' only (its stair, 2026-11-22).
    for (const MapDef& m : r.content->maps()) {
        if (m.stage != 505) continue;
        CHECK(m.small_only_points.size() == 2);
        for (const auto& p : m.small_only_points) {
            CHECK(std::any_of(m.points.begin(), m.points.end(), [&](const std::array<double, 3>& q) {
                return std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]) < 50.0;
            }));
        }
    }
}

TEST_CASE("profiles are picked by weight and carry their fields and weapon", "[director]") {
    MapDef map = TestMap(20);
    map.roster = {MapEnemy{"uEm10", {0x70100}, {EnemyProfile{3.0, {{"arm", 0x70150}, {"plaga", 1}}}, EnemyProfile{1.0, {{"arm", 0x70172}}}}, 1, 1.0}};
    Director d(map, 200, 1, 11);
    int first = 0;
    int second = 0;
    for (int i = 0; i < 10; ++i) {
        for (const auto& r : d.Tick(static_cast<double>(i), std::nullopt)) {
            if (r.arm == 0x70150) {
                ++first;
                REQUIRE(r.fields.size() == 2);
                CHECK(r.fields[1].first == "plaga");
            } else {
                CHECK(r.arm == 0x70172);
                ++second;
            }
            d.Spawned(r.ticket, "u" + std::to_string(r.ticket));
            d.Died("u" + std::to_string(r.ticket));
        }
    }
    CHECK(first > second);  // 3:1
    CHECK(second > 0);
}

TEST_CASE("the stage's special enemy joins after a share of the budget, one at a time", "[director]") {
    MapDef map = TestMap(4);
    map.special_after = 0.25;
    MapEnemy special{"uEm0b", {}, {}, 1, 1.0};
    special.special = true;
    map.roster = {MapEnemy{"uEm12", {}, {}, 1, 50.0}, special};
    Director d(map, 20, 1, 5);
    int specials = 0;
    int maxSpecialsAlive = 0;
    int deadBeforeFirstSpecial = -1;
    std::vector<std::string> alive;
    std::vector<std::string> aliveSpecials;
    double now = 0.0;
    while (!d.complete() && now < 400.0) {
        for (const auto& r : d.Tick(now, std::nullopt)) {
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            if (r.unit_class == "uEm0b") {
                ++specials;
                if (deadBeforeFirstSpecial < 0) deadBeforeFirstSpecial = d.dead();
                aliveSpecials.push_back(id);
            } else {
                alive.push_back(id);
            }
        }
        maxSpecialsAlive = std::max(maxSpecialsAlive, static_cast<int>(aliveSpecials.size()));
        // Normal enemies die first; a special dies every few seconds.
        if (!alive.empty()) {
            d.Died(alive.back());
            alive.pop_back();
        } else if (!aliveSpecials.empty() && static_cast<int>(now) % 3 == 0) {
            d.Died(aliveSpecials.back());
            aliveSpecials.pop_back();
        }
        now += 1.0;
    }
    CHECK(d.complete());
    CHECK(deadBeforeFirstSpecial >= 5);  // 25% of 20
    CHECK(specials >= 1);
    CHECK(maxSpecialsAlive == 1);
}

TEST_CASE("several special types share the map's special limit, which grows with the tier", "[director]") {
    MapDef map = TestMap(12);
    map.special_after = 0.0;
    MapEnemy a{"uEm20", {}, {}, 1, 1.0};
    a.special = true;
    MapEnemy b{"uEm21", {}, {}, 1, 1.0};
    b.special = true;
    map.roster = {MapEnemy{"uEm10", {}, {}, 1, 10.0}, a, b};
    auto specialsAtStart = [&](int tier) {
        Director d(map, 40, tier, 3);
        int n = 0;
        for (const auto& r : d.Tick(0.0, std::nullopt)) n += r.unit_class != "uEm10" ? 1 : 0;
        return n;
    };
    CHECK(specialsAtStart(1) == 1);
    CHECK(specialsAtStart(2) == 2);
    CHECK(specialsAtStart(3) == 2);  // each type is still one at a time
}

TEST_CASE("the last enemy is pulled to the point nearest the player and its own stays usable", "[director]") {
    MapDef map = TestMap(1);
    map.min_player_distance = 500.0;
    map.points = {{0, 0, 0}, {700, 0, 0}, {1500, 0, 0}, {9000, 0, 0}};
    Director d(map, 10, 1, 3);
    const auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 1);
    d.Spawned(first[0].ticket, "a");
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{100.0, 0.0, 0.0};
    std::vector<std::array<double, 3>> visited;
    for (int i = 0; i < 6; ++i) {
        const auto to = d.Relocate("a", player, {}, true);
        REQUIRE(to.has_value());
        CHECK((*to)[0] != 0.0);     // 1 m from the player: too close
        CHECK((*to)[0] != 9000.0);  // never the far one while a nearer one is free
        visited.push_back(*to);
    }
    // Back and forth between the two near points: neither was used up.
    CHECK(visited[0] != visited[1]);
    CHECK(visited[0] == visited[2]);
    CHECK(visited[1] == visited[3]);
}

TEST_CASE("big enemies keep off the small-only points; the small ones use them", "[director]") {
    // The Engine Room's lower floor (2026-11-22): a stair the specials cannot climb.
    MapDef map = TestMap(4);
    map.special_after = 0.0;
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}, {0, -300, -2000}, {300, -300, -2000}};
    map.small_only_points = {{0, -300, -2000}, {300.2, -300, -2000.3}};  // matched within half a metre
    MapEnemy special{"uEm20", {}, {}, 1, 1.0};
    special.special = true;
    special.max_alive = 1;
    const auto lower = [](const SpawnRequest& r) { return r.pos[1] < -100.0; };
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{0.0, 0.0, 0.0};
    // Specials alone: 60 of them, none down there, the one kept alive never moved down there.
    MapDef bigMap = map;
    bigMap.roster = {special};
    Director big(bigMap, 200, 1, 11);
    int specials = 0, specialsBelow = 0;
    std::string kept;
    for (double now = 0.0; now < 200.0 && specials < 60; now += 1.0) {
        for (const auto& r : big.Tick(now, player)) {
            const std::string id = "u" + std::to_string(r.ticket);
            big.Spawned(r.ticket, id);
            ++specials;
            if (lower(r)) ++specialsBelow;
            if (specials == 60) {
                kept = id;
            } else {
                big.Died(id);
            }
        }
    }
    CHECK(specials == 60);
    CHECK(specialsBelow == 0);
    REQUIRE_FALSE(kept.empty());
    int moved = 0;
    for (int i = 0; i < 6; ++i) {
        const auto to = big.Relocate(kept, player);
        if (!to) continue;
        ++moved;
        CHECK((*to)[1] > -100.0);
    }
    CHECK(moved > 0);
    // Majini alone: they still come from there.
    MapDef smallMap = map;
    smallMap.roster = {MapEnemy{"uEm10", {}, {}, 1, 1.0}};
    Director small(smallMap, 200, 1, 12);
    int majini = 0, majiniBelow = 0;
    for (double now = 0.0; now < 200.0 && majini < 60; now += 1.0) {
        for (const auto& r : small.Tick(now, player)) {
            small.Spawned(r.ticket, "m" + std::to_string(r.ticket));
            small.Died("m" + std::to_string(r.ticket));
            ++majini;
            if (lower(r)) ++majiniBelow;
        }
    }
    CHECK(majini == 60);
    CHECK(majiniBelow > 0);
    // A boss's big add (its own health) keeps off them too.
    Director e(smallMap, 10, 1, 13);
    std::vector<Director::AddSpec> adds;
    for (int i = 0; i < 20; ++i) adds.push_back(Director::AddSpec{MapEnemy{"uEm41"}, 10000});
    e.AddWave(std::move(adds), 0.0);
    int addCount = 0, addsBelow = 0;
    for (const auto& r : e.Tick(0.0, player)) {
        if (!r.add) continue;
        ++addCount;
        if (lower(r)) ++addsBelow;
    }
    CHECK(addCount == 20);
    CHECK(addsBelow == 0);
}

TEST_CASE("a second boss still waiting for its point can be written off; one asked for or none cannot", "[director][nightmare]") {
    Director d(TestMap(3), 7, 1, 42);
    CHECK_FALSE(d.WriteOffSecondBoss());  // none
    Director::AddSpec second;
    second.enemy = MapEnemy{"uEm83"};
    second.hp = 1000;
    second.with_boss = true;
    second.second = true;
    d.AddWave({second}, 0.0);
    REQUIRE(d.second_boss() == Director::SecondBoss::Coming);
    REQUIRE(d.adds_waiting() == 1);
    CHECK(d.WriteOffSecondBoss());
    CHECK(d.second_boss() == Director::SecondBoss::Gone);
    CHECK(d.adds_waiting() == 0);
    CHECK_FALSE(d.WriteOffSecondBoss());
    // Asked of the adapter already: its spawn decides.
    Director e(TestMap(3), 7, 1, 42);
    e.AddWave({second}, 0.0);
    bool asked = false;
    for (double now = 0.0; now < 5.0 && !asked; now += 1.0) {
        for (const auto& r : e.Tick(now, std::nullopt)) asked = asked || r.second_boss;
    }
    REQUIRE(asked);
    CHECK_FALSE(e.WriteOffSecondBoss());
    CHECK(e.second_boss() == Director::SecondBoss::Coming);
}

TEST_CASE("a stuck unit moves to another point and its point is not used again", "[director]") {
    MapDef map = TestMap(1);
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    Director d(map, 10, 1, 3);
    const auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 1);
    d.Spawned(first[0].ticket, "a");
    const auto to = d.Relocate("a", std::nullopt);
    REQUIRE(to.has_value());
    CHECK(*to != first[0].pos);
    CHECK(d.relocations() == 1);
    CHECK_FALSE(d.Relocate("nobody", std::nullopt).has_value());
    // The point it was stuck at never comes back this arena.
    REQUIRE(d.Died("a"));
    for (double t = 1.0; t < 40.0; t += 1.0) {
        for (const SpawnRequest& r : d.Tick(t, std::nullopt)) {
            CHECK(r.pos != first[0].pos);
            d.Spawned(r.ticket, "u" + std::to_string(r.ticket));
            d.Died("u" + std::to_string(r.ticket));
        }
    }
}

TEST_CASE("a unit is moved only to a point the adapter accepts, and stays put without one", "[director]") {
    // The adapter refuses points the player can see (user playtest 2026-11-04: enemies moved
    // before the player's eyes).
    MapDef map = TestMap(1);
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    Director d(map, 10, 1, 3);
    const auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 1);
    d.Spawned(first[0].ticket, "a");
    const std::array<double, 3> hidden{0, 0, 1000};
    CHECK_FALSE(d.Relocate("a", std::nullopt, [](const std::array<double, 3>&) { return false; }).has_value());
    CHECK(d.relocations() == 0);
    if (first[0].pos != hidden) {
        const auto to = d.Relocate("a", std::nullopt, [&](const std::array<double, 3>& p) { return p == hidden; });
        REQUIRE(to.has_value());
        CHECK(*to == hidden);
        CHECK(d.relocations() == 1);
    }
    // Refused moves leave its point usable: with every move refused, it is picked again.
    Director e(map, 10, 1, 3);
    const auto spawn = e.Tick(0.0, std::nullopt);
    REQUIRE(spawn.size() == 1);
    e.Spawned(spawn[0].ticket, "b");
    for (int i = 0; i < 5; ++i) CHECK_FALSE(e.Relocate("b", std::nullopt, [](const std::array<double, 3>&) { return false; }).has_value());
    REQUIRE(e.Died("b"));
    bool reused = false;
    for (double t = 1.0; t < 60.0 && !reused; t += 1.0) {
        for (const SpawnRequest& r : e.Tick(t, std::nullopt)) {
            reused = reused || r.pos == spawn[0].pos;
            e.Spawned(r.ticket, "u" + std::to_string(r.ticket));
            e.Died("u" + std::to_string(r.ticket));
        }
    }
    CHECK(reused);
}

TEST_CASE("a spawn comes from a point the adapter prefers, and from any point without one", "[director]") {
    // The boss came from behind a door (user playtest 2026-11-04): the adapter prefers points
    // with nothing between them and the player.
    MapDef map = TestMap(1);
    map.points = {{1000, 0, 0}, {0, 0, 1000}, {-1000, 0, 0}};
    map.boss = MapBoss{"uEm40", "Beast", 5000};
    const std::array<double, 3> open{0, 0, 1000};
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        Director d(map, 1, 1, seed);
        const auto r = d.Tick(0.0, std::array<double, 3>{0, 0, 0}, [&](const std::array<double, 3>& p) { return p == open; });
        REQUIRE(r.size() == 1);
        CHECK(r[0].pos == open);
        Director e(map, 1, 1, seed);
        CHECK(e.Tick(0.0, std::array<double, 3>{0, 0, 0}, [](const std::array<double, 3>&) { return false; }).size() == 1);
    }
}

TEST_CASE("a boss comes from a point on the player's level", "[director]") {
    MapDef map = TestMap(1);
    map.min_player_distance = 500.0;
    map.max_player_distance = 3000.0;
    map.points = {{1000, 0, 0}, {0, -1000, 1000}, {0, 600, 1200}, {1200, 30, 400}};
    map.boss = MapBoss{"uEm40", "Beast", 5000};
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        Director d(map, 1, 1, seed);
        const auto r = d.Tick(0.0, std::array<double, 3>{0, 0, 0});
        REQUIRE(r.size() == 1);
        CHECK(std::fabs(r[0].pos[1]) <= 150.0);
    }
}

// MrPatriot's report "Gatless Majini Champion" (2026-12-11): a champion fight's champion is its map's own heavyweight, and
// comes with the weapon and profile that map's roster gives its class (the Gatling Majini's gatling is its profile's arm).
TEST_CASE("a boss of a class the map's roster holds keeps that entry's weapon and profile; a story boss stays bare", "[director]") {
    MapDef map = TestMap(3);
    map.roster.push_back(MapEnemy{"uEm23", {}, {EnemyProfile{1.0, {{"arm", 0x7015D}, {"search_circle", 8000.0}}}}, 1, 2.0, true});
    map.boss = MapBoss{"uEm23", "Gatling Majini", 5000};
    Director d(map, 1, 1, 3);
    const auto first = d.Tick(0.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(first.size() == 1);
    CHECK(first[0].boss);
    CHECK(first[0].unit_class == "uEm23");
    CHECK(ProfileArm(EnemyProfile{1.0, first[0].fields}) == 0x7015D);
    CHECK(first[0].fields.size() == 2);
    // A boss put in the first one's place (online: one the other machine never saw) takes the map's entry too.
    MapDef withBeast = TestMap(3);
    withBeast.boss = MapBoss{"uEm40", "Beast", 5000};
    withBeast.roster = {MapEnemy{"uEm10", {0x70100}, {}, 1, 3.0}, MapEnemy{"uEm22", {0x7015B}, {}, 1, 1.0, true}};
    Director e(withBeast, 1, 1, 3);
    REQUIRE(e.ReplaceBoss(MapBoss{"uEm22", "Chainsaw Majini", 7000}));
    const auto replaced = e.Tick(1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(replaced.size() == 1);
    CHECK(replaced[0].unit_class == "uEm22");
    CHECK(replaced[0].arm == 0x7015B);
    // A story boss (no roster entry of its class): bare, as before.
    MapDef story = TestMap(3);
    story.boss = MapBoss{"uEm40", "Uroboros", 6000};
    Director s(story, 1, 1, 3);
    const auto bare = s.Tick(0.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(bare.size() == 1);
    CHECK(bare[0].unit_class == "uEm40");
    CHECK(bare[0].arm == -1);
    CHECK(bare[0].fields.empty());
}

// The shipped Missile Area's champion is its Gatling Majini, with the gatling its roster gives it (arm 0x7015D).
TEST_CASE("the shipped Missile Area's champion fight asks for the Gatling Majini with its gatling", "[director]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const MapDef* missile = loaded.content->FindMapByStage(5);
    REQUIRE(missile != nullptr);
    const auto* champion = loaded.content->economy().champions.For(*missile);
    REQUIRE(champion != nullptr);
    REQUIRE(champion->unit_class == "uEm23");
    MapDef map = *missile;
    map.boss = MapBoss{champion->unit_class, champion->name, champion->hp};
    Director d(map, 1, 1, 7);
    std::vector<SpawnRequest> r;
    for (double t = 0.0; t < 10.0 && r.empty(); t += 1.0) r = d.Tick(t, std::array<double, 3>{0, 0, 0});
    REQUIRE(r.size() == 1);
    CHECK(r[0].boss);
    CHECK(r[0].unit_class == "uEm23");
    CHECK(ProfileArm(EnemyProfile{1.0, r[0].fields}) == 0x7015D);
}

TEST_CASE("an arena places a few of the map's chest positions, distinct and repeatable", "[director]") {
    MapDef map = TestMap(3);
    map.chests = {{0, 0, 0}, {100, 0, 0}, {200, 0, 0}, {300, 0, 0}, {400, 0, 0}};
    Director a(map, 10, 1, 9);
    const auto picked = a.PickChests(3);
    REQUIRE(picked.size() == 3);
    CHECK(a.chests() == picked);
    for (std::size_t i = 0; i < picked.size(); ++i) {
        CHECK(std::find(map.chests.begin(), map.chests.end(), picked[i]) != map.chests.end());
        for (std::size_t j = i + 1; j < picked.size(); ++j) CHECK(picked[i] != picked[j]);
    }
    Director b(map, 10, 1, 9);
    CHECK(b.PickChests(3) == picked);  // same seed, same chests
    Director c(map, 10, 1, 9);
    CHECK(c.PickChests(9).size() == 5);  // never more than the map has
    CHECK(c.PickChests(0).empty());
    MapDef bare = TestMap(3);
    Director d(bare, 10, 1, 9);
    CHECK(d.PickChests(3).empty());
}

TEST_CASE("on a large map spawn points within reach of the player are preferred", "[director]") {
    MapDef map = TestMap(1);
    map.min_player_distance = 500.0;
    map.max_player_distance = 3000.0;
    map.points = {{0, 0, 0}, {1500, 0, 0}, {20000, 0, 0}, {0, 0, 25000}};
    Director d(map, 40, 1, 11);
    const std::array<double, 3> player{0, 0, 0};
    for (double now = 0.0; now < 20.0; now += 1.0) {
        for (const auto& r : d.Tick(now, player)) {
            CHECK(r.pos == map.points[1]);  // the only point between 5 and 30 m
            d.Spawned(r.ticket, "u" + std::to_string(r.ticket));
            CHECK(d.Died("u" + std::to_string(r.ticket)));
        }
    }
    // Nothing in reach: the far points are used rather than none.
    map.points = {{0, 0, 0}, {20000, 0, 0}};
    Director far(map, 5, 1, 11);
    const auto spawns = far.Tick(0.0, player);
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].pos == map.points[1]);
}

TEST_CASE("spawn points away from the player are preferred", "[director]") {
    Director d(TestMap(1), 50, 1, 9);
    const std::array<double, 3> player{0, 0, 0};
    for (int i = 0; i < 20; ++i) {
        auto r = d.Tick(static_cast<double>(i), player);
        REQUIRE(r.size() == 1);
        CHECK_FALSE((r[0].pos[0] == 0.0 && r[0].pos[2] == 0.0));  // never on the player
        d.Spawned(r[0].ticket, "u" + std::to_string(r[0].ticket));
        d.Died("u" + std::to_string(r[0].ticket));
    }
}

TEST_CASE("in co-op the spawns are shared evenly between the players, each near its own", "[director]") {
    // Two groups of points 20 m apart, a player in each; a third far group for neither.
    MapDef map = TestMap(8);
    map.max_player_distance = 1500.0;
    map.points = {{600, 0, 0},     {0, 0, 600},     {-600, 0, 0},    {0, 0, -600},     {20600, 0, 0},
                  {20000, 0, 600}, {19400, 0, 0},   {20000, 0, -600}, {50000, 0, 50000}};
    const std::vector<PlayerSpot> players = {{0, {0, 0, 0}}, {1, {20000, 0, 0}}};
    Director d(map, 40, 1, 7);
    const auto near = [](const SpawnRequest& r, const std::array<double, 3>& p) {
        return std::hypot(r.pos[0] - p[0], r.pos[2] - p[2]) <= 1500.0;
    };
    auto first = d.Tick(0.0, players);
    REQUIRE(first.size() == 8);  // the first fill at once
    int bySeat[2] = {0, 0};
    for (const auto& r : first) {
        REQUIRE((r.seat == 0 || r.seat == 1));
        ++bySeat[r.seat];
        CHECK(near(r, players[static_cast<std::size_t>(r.seat)].pos));  // at its own player's points
        d.Spawned(r.ticket, "u" + std::to_string(r.ticket));
    }
    CHECK(bySeat[0] == 4);
    CHECK(bySeat[1] == 4);
    CHECK(d.ForSeat(0) == 4);
    CHECK(d.ForSeat(1) == 4);
    // Player 1's three die: the refills go to them, not to player 2.
    int killed = 0;
    for (const auto& r : first) {
        if (r.seat == 0 && killed < 3) {
            d.Died("u" + std::to_string(r.ticket));
            ++killed;
        }
    }
    CHECK(d.ForSeat(0) == 1);
    double now = 1.0;
    for (int i = 0; i < 3; ++i, now += 1.0) {
        auto refill = d.Tick(now, players);
        REQUIRE(refill.size() == 1);
        CHECK(refill[0].seat == 0);
        CHECK(near(refill[0], players[0].pos));
        d.Spawned(refill[0].ticket, "u" + std::to_string(refill[0].ticket));
    }
    CHECK(d.ForSeat(0) == 4);
    CHECK(d.ForSeat(1) == 4);
    // A failed spawn gives its seat's slot back.
    for (const auto& r : first) d.Died("u" + std::to_string(r.ticket));
    auto more = d.Tick(now, players);
    REQUIRE_FALSE(more.empty());
    const int seat = more[0].seat;
    const int before = d.ForSeat(seat);
    d.SpawnFailed(more[0].ticket);
    CHECK(d.ForSeat(seat) == before - 1);
}

TEST_CASE("Refills after a fast clear rotate through every standing player", "[director][online][spawn_rotation]") {
    // At one enemy at a time every refill is tied. The previous pair tie-break alternated
    // the first two players forever, even with three or four standing.
    for (const auto& seats : std::vector<std::vector<int>>{{0, 1}, {0, 1, 2}, {0, 1, 2, 3}, {0, 2, 3}, {3, 1}}) {
        CAPTURE(seats);
        std::vector<PlayerSpot> players;
        for (int seat : seats) players.push_back({seat, {0, 0, 0}});
        Director d(TestMap(1), 12, 1, 7);
        for (std::size_t i = 0; i < 12; ++i) {
            const auto wave = d.Tick(static_cast<double>(i), players);
            REQUIRE(wave.size() == 1);
            CHECK(wave.front().seat == seats[i % seats.size()]);
            const auto id = std::to_string(wave.front().ticket);
            d.Spawned(wave.front().ticket, id);
            REQUIRE(d.Died(id));
        }
    }
}

TEST_CASE("Fewer enemies takes priority over rotating ties, ignoring fallen seats", "[director][online][spawn_rotation]") {
    Director d(TestMap(4), 10, 1, 7);
    std::vector<PlayerSpot> players{{0, {}}, {1, {}}, {2, {}}, {3, {}}};
    const auto first = d.Tick(0.0, players);
    REQUIRE(first.size() == 4);
    for (const auto& r : first) d.Spawned(r.ticket, std::to_string(r.seat));
    REQUIRE(first.back().seat == 3);
    REQUIRE(d.Died("3"));
    const auto refill = d.Tick(1.0, players);
    REQUIRE(refill.size() == 1);
    CHECK(refill.front().seat == 3); // P4 is the last pick but has the fewest
    d.Spawned(refill.front().ticket, "new");
    REQUIRE(d.Died("new"));
    players.pop_back();
    const auto next = d.Tick(2.0, players);
    REQUIRE(next.size() == 1);
    CHECK(next.front().seat == 0); // the last recipient is no longer standing
}

TEST_CASE("with one player standing every spawn is theirs", "[director]") {
    Director d(TestMap(3), 10, 1, 3);
    const auto spawns = d.Tick(0.0, std::vector<PlayerSpot>{{1, {0, 0, 0}}});
    REQUIRE(spawns.size() == 3);
    for (const auto& r : spawns) CHECK(r.seat == 1);
    // No player known: no seat.
    Director e(TestMap(3), 10, 1, 3);
    for (const auto& r : e.Tick(0.0, std::nullopt)) CHECK(r.seat == -1);
}

TEST_CASE("arenas on a listed map are run by the director", "[director]") {
    ContentSources src = test::FixtureSources();
    src.maps = kMapsJson;
    const auto content = test::Load(src);
    REQUIRE(content->FindMapByStage(4) != nullptr);
    CHECK(content->FindMapByStage(4)->roster.size() == 2);

    test::Harness h(content);
    h.rc.SetMapStage(4);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.DirectorActive());
    REQUIRE(h.rc.director() != nullptr);
    CHECK(h.rc.director()->chests().size() == 2);  // the test map has two chest positions (per_arena 3)
    const int budget = h.rc.RemainingEnemies();
    REQUIRE(budget > 0);
    auto spawns = h.rc.DirectorTick(0.0, std::nullopt);
    REQUIRE_FALSE(spawns.empty());

    // A kill of something the director did not spawn does not count.
    KillEvent stray;
    stray.now = 1.0;
    stray.by_player = true;
    stray.enemy_id = "native";
    CHECK(h.rc.OnEnemyKilled(stray).ignored);
    CHECK(h.rc.RemainingEnemies() == budget);

    // Its own units count whatever killed them (explosions, falls: by_player false).
    h.rc.DirectorSpawned(spawns[0].ticket, "unit_a");
    KillEvent fall;
    fall.now = 2.0;
    fall.by_player = false;
    fall.enemy_id = "unit_a";
    CHECK(h.rc.OnEnemyKilled(fall).counted);
    CHECK(h.rc.RemainingEnemies() == budget - 1);
    CHECK_FALSE(h.rc.OnEnemyKilled(fall).counted);  // the same death reported twice

    // The adapter may hand out an id again for a later spawn: it counts again.
    auto more = h.rc.DirectorTick(10.0, std::nullopt);
    REQUIRE_FALSE(more.empty());
    h.rc.DirectorSpawned(more[0].ticket, "unit_a");
    fall.now = 11.0;
    CHECK(h.rc.OnEnemyKilled(fall).counted);
    CHECK(h.rc.RemainingEnemies() == budget - 2);

    // Without the capability or on an unknown map the old budget path runs.
    Capabilities caps = Capabilities::All();
    caps.Remove(cap::kDirector);
    test::Harness plain(content, {}, caps);
    plain.rc.SetMapStage(4);
    REQUIRE(plain.rc.StartRun("alpha", 3).ok());
    REQUIRE(plain.rc.BeginArena(0.0).ok());
    CHECK_FALSE(plain.rc.DirectorActive());
    test::Harness elsewhere(content);
    elsewhere.rc.SetMapStage(1);
    REQUIRE(elsewhere.rc.StartRun("alpha", 3).ok());
    REQUIRE(elsewhere.rc.BeginArena(0.0).ok());
    CHECK_FALSE(elsewhere.rc.DirectorActive());
}

TEST_CASE("maps.json is validated", "[director]") {
    auto errors = [](const char* maps) {
        ContentSources src = test::FixtureSources();
        src.maps = maps;
        return Content::LoadFromStrings(src).errors;
    };
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uPl00"}]}]})").empty());
    CHECK(errors(kMapsJson).empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "special_after": 2, "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "special_after": 0.5, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm0b", "special": true, "max_alive": 1}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10", "profiles": [{"fields": {"Arm": 1}}]}]}]})").empty());
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10", "profiles": [{"weight": 2, "fields": {"arm": 459088, "plaga": 1}}]}]}]})").empty());
    // A boss map needs no roster; its boss must be an enemy class with an hp the game can hold.
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40", "name": "Uroboros", "hp": 6000}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uPl00", "name": "X"}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40", "name": "U", "hp": 40000}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40"}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]]}]})").empty());  // no roster, no boss
    // Its arena's track: a stream's file name (boss music, 2026-12-01).
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40", "name": "U", "music": "s_bgm001"}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40", "name": "U", "music": "sound\\s_bgm001"}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40", "name": "U", "music": ""}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 103, "points": [[0,0,0]], "boss": {"class": "uEm40", "name": "U", "music": 1}}]})").empty());
    // A story spot: [x, y, z]; its turn and trigger only with it.
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 308, "points": [[0,0,0]], "boss": {"class": "uEm41", "name": "A", "spawn": [1, 2, 3], "facing": 1.4, "trigger": 1500, "trigger_wait": 90}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 308, "points": [[0,0,0]], "boss": {"class": "uEm41", "name": "A", "spawn": [1, 2]}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 308, "points": [[0,0,0]], "boss": {"class": "uEm41", "name": "A", "trigger": 1500}}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "b", "name": "B", "stage": 308, "points": [[0,0,0]], "boss": {"class": "uEm41", "name": "A", "spawn": [1, 2, 3], "trigger": -1}}]})").empty());
    // A start is a position.
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 104, "start": [1, -2, 3], "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 104, "start": [1, 2], "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    // Points only the small enemies use: positions too.
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 104, "points": [[0,0,0]], "small_only_points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 104, "points": [[0,0,0]], "small_only_points": [[0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    // Player 2's start too (the map editor's, folded in).
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 104, "start": [1, -2, 3], "start2": [4, 5, 6], "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 104, "start2": [4, 5], "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "chests": [[1,2,3]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 503, "rotation": false, "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 503, "preload": ["uWp6f", "uEm10Eff"], "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 503, "preload": ["../x"], "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 503, "rotation": "no", "points": [[0,0,0]], "roster": [{"class": "uEm10"}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "chests": [[1,2]], "roster": [{"class": "uEm10"}]}]})").empty());
}

// The campaign's track for each boss, from the stages' own music tables (sNNN.arc's soft\sNNN of type 5898749C, the request at
// the scene before the fight; st_bgm.stq's request records name the stream).
TEST_CASE("every boss arena plays its campaign track", "[director]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const std::pair<int, const char*> tracks[] = {{103, "s_bgm001"}, {308, "s_bgm001"}, {108, "s_bgm004"}, {304, "s_bgm013"},
                                                  {309, "s_bgm014"}, {511, "s_bgm016"}, {506, "s_bgm017"}, {508, "s_bgm018"}};
    int bosses = 0;
    for (const MapDef& m : r.content->maps()) bosses += m.boss ? 1 : 0;
    CHECK(bosses == 8);
    for (const auto& [stage, track] : tracks) {
        INFO(stage);
        const MapDef* m = r.content->FindMapByStage(stage);
        REQUIRE(m != nullptr);
        REQUIRE(m->boss.has_value());
        CHECK(m->boss->music == track);
    }
}

TEST_CASE("on a boss map the director spawns the boss alone and its death clears the arena", "[director]") {
    MapDef map = TestMap(5);
    map.boss = MapBoss{"uEm40", "Uroboros", 6000};
    Director d(map, 30, 3, 9);  // the route's budget does not apply
    CHECK(d.budget() == 1);
    const auto first = d.Tick(0.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(first.size() == 1);
    CHECK(first[0].unit_class == "uEm40");
    CHECK(first[0].boss);
    CHECK(first[0].hp == 6000);
    CHECK(first[0].arm == -1);
    CHECK(d.Tick(5.0, std::nullopt).empty());  // never a second unit
    d.Spawned(first[0].ticket, "boss");
    CHECK(d.Tick(10.0, std::nullopt).empty());
    CHECK_FALSE(d.complete());
    CHECK(d.Died("boss"));
    CHECK(d.complete());
    CHECK(d.Tick(20.0, std::nullopt).empty());
    // A failed spawn is asked for again.
    Director retry(map, 30, 3, 9);
    const auto a = retry.Tick(0.0, std::nullopt);
    REQUIRE(a.size() == 1);
    retry.SpawnFailed(a[0].ticket);
    const auto b = retry.Tick(1.0, std::nullopt);
    REQUIRE(b.size() == 1);
    CHECK(b[0].boss);
}

TEST_CASE("a boss with a story spot appears there once the player comes near", "[director]") {
    // Uroboros Aheri waits in its room (2026-11-08, the user: "spawn ... where they are supposed to
    // be, right now it spawns in the corridor if you don't move").
    MapDef map = TestMap(5);
    map.boss = MapBoss{"uEm41", "Uroboros Aheri", 15000};
    map.boss->spawn = std::array<double, 3>{5000, 0, 5000};
    map.boss->facing = 1.5;
    map.boss->trigger = 1500;
    map.boss->trigger_wait = 90;
    Director d(map, 1, 3, 9);
    const std::array<double, 3> far{0, 0, 0}, near{4000, 0, 4500};
    CHECK(d.Tick(0.0, far).empty());
    CHECK(d.WaitingForPlayer());
    CHECK(d.Tick(30.0, far).empty());
    const auto r = d.Tick(31.0, near);
    REQUIRE(r.size() == 1);
    CHECK_FALSE(d.WaitingForPlayer());
    CHECK(r[0].boss);
    CHECK(r[0].pos == std::array<double, 3>{5000, 0, 5000});  // its spot, not a map point
    REQUIRE(r[0].facing.has_value());
    CHECK(*r[0].facing == 1.5);
    // Never reached: it appears at its spot when the wait runs out.
    Director late(map, 1, 3, 9);
    CHECK(late.Tick(0.0, far).empty());
    CHECK(late.Tick(89.0, far).empty());
    const auto l = late.Tick(90.0, far);
    REQUIRE(l.size() == 1);
    CHECK(l[0].pos == std::array<double, 3>{5000, 0, 5000});
    // A box: only with the player inside it, on every axis (the Uroboros' story room).
    MapDef boxed = map;
    boxed.boss->trigger = 0;
    boxed.boss->trigger_box = std::array<double, 6>{1000, -100, 1000, 2000, 300, 2000};
    Director room(boxed, 1, 3, 9);
    const std::array<double, 3> beside{2500, 0, 1500}, above{1500, 400, 1500}, inside{1500, 0, 1500};
    CHECK(room.Tick(0.0, beside).empty());
    CHECK(room.WaitingForPlayer());
    CHECK(room.Tick(1.0, above).empty());  // the floor above does not count
    const auto entered = room.Tick(2.0, inside);
    REQUIRE(entered.size() == 1);
    CHECK(entered[0].pos == std::array<double, 3>{5000, 0, 5000});
    Director roomLate(boxed, 1, 3, 9);
    CHECK(roomLate.Tick(0.0, beside).empty());
    CHECK(roomLate.Tick(90.0, beside).size() == 1);  // its wait still runs out
    // No trigger: at once, at its spot (Uroboros Mkono rises beside the deck).
    map.boss->trigger = 0;
    Director now(map, 1, 3, 9);
    const auto n = now.Tick(0.0, far);
    REQUIRE(n.size() == 1);
    CHECK(n[0].pos == std::array<double, 3>{5000, 0, 5000});
    // A boss without one comes from a map point and leaves its turn to the adapter.
    map.boss = MapBoss{"uEm40", "Uroboros", 6000};
    Director plain(map, 1, 3, 9);
    const auto p = plain.Tick(0.0, far);
    REQUIRE(p.size() == 1);
    CHECK_FALSE(p[0].facing.has_value());
    CHECK(std::find(map.points.begin(), map.points.end(), p[0].pos) != map.points.end());
}

// A boss's second wind (MapBoss phases; the user, 2026-11-22, Midnight Wesker).
// The Shrieker's call (EnemyMod rule "call_two"; the user, 2026-12-18: "there's a bunch of enemies and when they died they
// didn't count on the enemy counter, there's more enemies than the counter"; 0.3.9f's log: The Port, budget 39, 43 kills).
TEST_CASE("an enemy's call for help joins the arena's count: the counter goes up by two and the arena waits for them",
          "[director]") {
    ContentSources src = test::FixtureSources();
    src.maps = kMapsJson;
    const auto content = test::Load(src);
    test::Harness h(content);
    h.rc.SetMapStage(4);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.DirectorActive());
    const int budget = h.rc.RemainingEnemies();
    REQUIRE(budget > 2);
    int id = 0;
    std::vector<std::string> regular, called;
    const auto spawn = [&](double now) {
        for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
            CHECK_FALSE(r.add);
            const std::string unit = "u" + std::to_string(++id);
            h.rc.DirectorSpawned(r.ticket, unit);
            (r.called ? called : regular).push_back(unit);
        }
    };
    int kills = 0;
    const auto kill = [&](std::vector<std::string>& units, double now) {
        for (const std::string& unit : units) {
            KillEvent k;
            k.now = now;
            k.by_player = true;
            k.enemy_id = unit;
            const KillOutcome out = h.rc.OnEnemyKilled(k);
            CHECK(out.counted);
            CHECK_FALSE(out.ignored);
            ++kills;
        }
        units.clear();
    };
    spawn(0.0);
    REQUIRE_FALSE(regular.empty());
    CHECK(h.rc.CallReinforcements(2, 1.0) == 2);
    CHECK(h.rc.RemainingEnemies() == budget + 2);  // the counter shows them at once
    spawn(1.0);
    CHECK(called.size() == 2);  // past the alive cap of 3
    // Every other enemy dies first: the two called in are what is left, on the counter too.
    for (double now = 2.0; now < 600.0 && kills < budget; now += 5.0) {
        kill(regular, now);
        if (kills < budget) spawn(now);
    }
    CHECK(kills == budget);
    CHECK(regular.empty());
    CHECK(h.rc.RemainingEnemies() == 2);
    CHECK_FALSE(h.rc.IsArenaComplete());
    kill(called, 700.0);
    CHECK(h.rc.RemainingEnemies() == 0);
    CHECK(h.rc.IsArenaComplete());
}

// Discord 1588503679168942213, run_0457: both waves chose the same point past OM0918. The rescue
// moved Mkono into that corridor too, and one chest stood past OM0914 at the other end of the room.
TEST_CASE("Mkono's reinforcements, rescues and supplies stay inside the two shut doors", "[director]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const MapDef* map = loaded.content->FindMapByStage(308);
    REQUIRE(map != nullptr);
    using Spot = std::array<double, 3>;
    const auto inside = [](const Spot& p) { return p[1] <= 50 && p[2] >= -19400 && p[2] <= -16600; };
    CHECK(map->chests.size() == 8);
    for (const auto* spots : {&map->points, &map->chests}) {
        for (const Spot& p : *spots) {
            CAPTURE(p);
            CHECK(inside(p));
        }
    }

    Director d(*map, 1, 3, 457);
    const Spot player{-10400, -15, -17960};
    const auto boss = d.Tick(0.0, player);
    REQUIRE(boss.size() == 1);
    REQUIRE(boss[0].unit_class == "uEm41");
    d.Spawned(boss[0].ticket, "mkono");
    // Even if the line-of-sight check prefers only the reported spot, both waves must arrive inside.
    const auto preferred = [](const Spot& p) { return p == Spot{-10194.9, 0, -16193.3}; };
    for (double now : {7.0, 19.0}) {
        d.AddWave(std::vector<Director::AddSpec>(4, Director::AddSpec{MapEnemy{"uEm10"}}), now);
        const auto wave = d.Tick(now, player, preferred);
        REQUIRE(wave.size() == 4);
        for (const auto& add : wave) {
            CHECK(add.add);
            CHECK(inside(add.pos));
            d.Spawned(add.ticket, std::to_string(add.ticket));
        }
    }
    CHECK_FALSE(d.Relocate("mkono", player, [](const Spot& p) { return p == Spot{-10385.4, 0, -16149.4}; }));
}

TEST_CASE("a boss's adds come at their time from map points and never count toward the budget", "[director]") {
    MapDef map = TestMap(5);
    map.boss = MapBoss{"uEm81", "Wesker", 8500};
    Director d(map, 30, 3, 9);
    const auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 1);
    d.Spawned(first[0].ticket, "boss");
    CHECK(d.BossHp() == 8500);
    d.AddWave({Director::AddSpec{MapEnemy{"uEm10", {0x70100}}, 0}, Director::AddSpec{MapEnemy{"uEm41"}, 10000}}, 6.0);
    CHECK(d.adds_waiting() == 2);
    CHECK(d.Tick(5.0, std::nullopt).empty());  // not yet: the boss is still down
    const auto adds = d.Tick(6.0, std::nullopt);
    REQUIRE(adds.size() == 2);
    for (const SpawnRequest& r : adds) {
        CHECK(r.add);
        CHECK_FALSE(r.boss);
    }
    CHECK(adds[0].unit_class == "uEm10");
    CHECK(adds[0].arm == 0x70100);
    CHECK(adds[0].hp == 0);
    CHECK(adds[1].unit_class == "uEm41");
    CHECK(adds[1].hp == 10000);
    d.Spawned(adds[0].ticket, "add_a");
    d.SpawnFailed(adds[1].ticket);  // asked for again a moment later
    CHECK(d.Tick(6.5, std::nullopt).empty());
    const auto again = d.Tick(7.5, std::nullopt);
    REQUIRE(again.size() == 1);
    CHECK(again[0].unit_class == "uEm41");
    d.Spawned(again[0].ticket, "add_b");
    CHECK(d.IsAdd("add_a"));
    CHECK(d.adds_alive() == 2);
    CHECK(d.adds_waiting() == 0);
    CHECK(d.Died("add_a"));
    CHECK_FALSE(d.IsAdd("add_a"));
    CHECK(d.dead() == 0);
    CHECK_FALSE(d.complete());  // an add is not the budget
    CHECK(d.Died("boss"));
    CHECK(d.complete());
    // A class the stage cannot make is dropped from the wave.
    Director none(map, 30, 3, 9);
    none.AddWave({Director::AddSpec{MapEnemy{"uEm22"}, 0}}, 0.0);
    none.Unavailable("uEm22");
    for (const SpawnRequest& r : none.Tick(1.0, std::nullopt)) CHECK_FALSE(r.add);
    CHECK(none.adds_waiting() == 0);
}

// The Nightmare U-8 rework workshop (2026-12-28, "A pack never lands on you"): a crew pack's Lickers come from the points
// farthest from every player (the nearest player's distance), the next of a pack from the next farthest.
TEST_CASE("a far add comes from the point farthest from every player, the next of a pack from the next farthest", "[director]") {
    MapDef map = TestMap(5);
    map.boss = MapBoss{"uEm43", "U-8", 15000};
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}, {2000, 0, 2000}, {-1500, 0, 0}};
    const std::vector<PlayerSpot> players{{0, {100, 0, 150}}, {1, {1900, 0, 1900}}};
    for (std::uint64_t seed = 1; seed <= 8; ++seed) {
        Director d(map, 1, 3, seed);
        const auto boss = d.Tick(0.0, players);
        REQUIRE(boss.size() == 1);
        d.Spawned(boss[0].ticket, "boss");
        // The points by their nearest player, farthest first: the first add's is the farthest but the last point used (the
        // boss's), the second's the farthest but the first add's.
        std::vector<std::array<double, 3>> all = map.points;
        const auto nearest = [&](const std::array<double, 3>& p) {
            double best = 1e300;
            for (const PlayerSpot& s : players) best = std::min(best, std::hypot(p[0] - s.pos[0], p[2] - s.pos[2]));
            return best;
        };
        std::stable_sort(all.begin(), all.end(), [&](const auto& a, const auto& b) { return nearest(a) > nearest(b); });
        const auto farthestBut = [&](const std::array<double, 3>& but) { return all[0] != but ? all[0] : all[1]; };
        const std::array<double, 3> first = farthestBut(boss[0].pos);
        const std::array<double, 3> second = farthestBut(first);
        Director::AddSpec crew{MapEnemy{"uEm32"}, 0};
        crew.crew = true;
        crew.farthest = true;
        d.AddWave({crew, crew}, 1.0);
        const auto pack = d.Tick(1.0, players);
        REQUIRE(pack.size() == 2);
        CHECK(pack[0].pos == first);
        CHECK(pack[1].pos == second);
        CHECK(nearest(first) >= 900.0);  // (-1500, 0, 0) or (1000, 0, 0): never by a player
        // An add without it as before; with no player known a far one comes all the same.
        Director none(map, 1, 3, seed);
        const auto b2 = none.Tick(0.0, std::nullopt);
        REQUIRE(b2.size() == 1);
        none.Spawned(b2[0].ticket, "boss");
        none.AddWave({crew}, 1.0);
        CHECK(none.Tick(1.0, std::nullopt).size() == 1);
        // A far one the game refused tries again from the next farthest point, not the one that failed it.
        d.Spawned(pack[1].ticket, "crew2");
        d.SpawnFailed(pack[0].ticket);
        CHECK(d.Tick(1.5, players).empty());
        const auto again = d.Tick(2.5, players);
        REQUIRE(again.size() == 1);
        CHECK(again[0].crew);
        CHECK(again[0].pos != first);
        // Nor the last point used (the pack's other one): the farthest of the rest.
        const auto rest = std::find_if(all.begin(), all.end(), [&](const auto& p) { return p != first && p != second; });
        REQUIRE(rest != all.end());
        CHECK(again[0].pos == *rest);
        d.SpawnFailed(again[0].ticket);
        const auto third = d.Tick(4.0, players);
        REQUIRE(third.size() == 1);
        CHECK(third[0].pos != again[0].pos);
        d.SpawnFailed(third[0].ticket);  // the third failure drops it
        CHECK(d.Tick(6.0, players).empty());
        CHECK(d.adds_waiting() == 0);
    }
}

// The Caves (the user, 2026-12-04: "I don't like any of the maps except the caves, that one give the same treatment as I do
// for spawners and make sure that special enemy spawners are never behind walls only majini can climb"): in the rotation, its
// big enemies' points the ones in its start's walkable area (scripts/special_points.py; its east side is behind a 90 cm
// ledge), its chests there too. Its points are the user's own fifteen since 2026-12-15 (the F8 editor,
// research/map_edits/2026-12-15-caves-checkpoint-train-station.json; 187 of the game's before).
TEST_CASE("the Caves: in the rotation, big enemies only from points they can walk from, its chests on that ground", "[director]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const MapDef* caves = r.content->FindMapByStage(313);
    REQUIRE(caves != nullptr);
    CHECK(caves->name == "Caves");
    CHECK(caves->rotation);
    CHECK(caves->points.size() == 15);
    CHECK(caves->special_points.size() == 8);
    // The user's own mark for the big ones is among them.
    CHECK(std::find(caves->special_points.begin(), caves->special_points.end(), std::array<double, 3>{-15345.8, 4145.1, 49755.5}) !=
          caves->special_points.end());
    for (const auto& p : caves->special_points) {
        CHECK(std::find(caves->points.begin(), caves->points.end(), p) != caves->points.end());
    }
    // None of them on the far side of the ledge (east of x -7000 and below the start's floor, or the low pit).
    CHECK(std::none_of(caves->special_points.begin(), caves->special_points.end(), [](const auto& p) { return p[1] < 3900.0; }));
    CHECK(caves->chests.size() == 8);
    for (const auto& c : caves->chests) CHECK(c[1] > 3900.0);
    // The same edits' other two: a point on the Civilian Checkpoint (a big one can come there), player 2's start on Train Station.
    const std::array<double, 3> checkpoint{11926.2, 52.0, 6596.1};
    const MapDef* s100 = r.content->FindMapByStage(100);
    REQUIRE(s100 != nullptr);
    CHECK(std::find(s100->points.begin(), s100->points.end(), checkpoint) != s100->points.end());
    CHECK(std::find(s100->special_points.begin(), s100->special_points.end(), checkpoint) != s100->special_points.end());
    const MapDef* s119 = r.content->FindMapByStage(119);
    REQUIRE(s119 != nullptr);
    REQUIRE(s119->start2);
    CHECK(*s119->start2 == std::array<double, 3>{11198.8, 403.4, -8135.7});
}

// A stop's hunter into a boss arena (the user, 2026-12-04: "the threat should also spawn with the boss and I'd say, make him an
// elite too"): an add that waits for the boss, then comes as an elite with its banner, never part of the budget.
TEST_CASE("a stop's hunter waits for the boss, then comes with him as an elite add with its banner", "[director]") {
    MapDef map = TestMap(5);
    map.boss = MapBoss{"uEm81", "Wesker", 8500};
    map.boss->spawn = std::array<double, 3>{0, 0, 0};
    map.boss->trigger = 1500.0;
    Director d(map, 30, 3, 9);
    Director::AddSpec hunter;
    hunter.enemy = MapEnemy{"uEm20"};
    hunter.hp = 8000;
    hunter.elite = "fire";
    hunter.banner = "Executioner Majini";
    hunter.with_boss = true;
    d.AddWave({hunter}, 0.0);
    // The boss waits at his spot for the player to come near; so does the hunter.
    CHECK(d.Tick(1.0, std::array<double, 3>{5000, 0, 0}).empty());
    CHECK(d.adds_waiting() == 1);
    const auto both = d.Tick(2.0, std::array<double, 3>{500, 0, 0});
    REQUIRE(both.size() == 2);
    CHECK(both[0].boss);
    CHECK(both[1].add);
    CHECK_FALSE(both[1].boss);
    CHECK(both[1].unit_class == "uEm20");
    CHECK(both[1].hp == 8000);
    CHECK(both[1].elite == "fire");
    CHECK(both[1].break_in);
    CHECK(both[1].break_in_name == "Executioner Majini");
    d.Spawned(both[0].ticket, "boss");
    d.Spawned(both[1].ticket, "hunter");
    CHECK(d.IsAdd("hunter"));
    CHECK(d.Died("hunter"));
    CHECK_FALSE(d.complete());  // the arena clears on the boss
    CHECK(d.Died("boss"));
    CHECK(d.complete());
}

// The finale's adds one by one (the user, 2026-11-28: "Wesker 13 stage make bosses appear 1 by 1"): add_every apart, a boss
// among them last.
TEST_CASE("a boss phase with add_every brings its adds one by one, a boss among them last", "[director]") {
    ContentSources src = test::FixtureSources();
    src.maps = R"({"schema_version": 1, "maps": [
      {"id": "test_map", "name": "Test Map", "stage": 4, "max_alive": 3, "min_player_distance": 500,
       "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
       "roster": [{"class": "uEm10", "arms": [458992], "weight": 3}]},
      {"id": "u", "name": "U", "stage": 103, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Uroboros", "hp": 6000}},
      {"id": "w", "name": "W", "stage": 506, "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000]],
       "boss": {"class": "uEm81", "name": "Wesker", "hp": 8500, "phases": [
         {"down_seconds": 4, "add_every": 3, "adds": [{"class": "uEm40"}, {"class": "uEm10", "count": 2}]}]}}]})";
    const auto content = test::Load(src);
    test::Harness h(content);
    h.rc.SetMapStage(506);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto boss = h.rc.DirectorTick(0.0, std::nullopt);
    REQUIRE(boss.size() == 1);
    h.rc.DirectorSpawned(boss[0].ticket, "boss");
    REQUIRE(h.rc.BossWouldDie(10.0));
    CHECK(h.rc.DirectorTick(13.9, std::nullopt).empty());  // down 4 s
    std::vector<std::string> order;
    for (const double t : {14.0, 16.9, 17.0, 19.9, 20.0}) {
        for (const SpawnRequest& r : h.rc.DirectorTick(t, std::nullopt)) {
            order.push_back(r.unit_class + "@" + std::to_string(static_cast<int>(t * 10)));
            h.rc.DirectorSpawned(r.ticket, "a" + std::to_string(order.size()));
        }
    }
    CHECK(order == std::vector<std::string>{"uEm10@140", "uEm10@170", "uEm40@200"});
    ContentSources bad = test::FixtureSources();
    bad.maps = R"({"schema_version": 1, "maps": [
      {"id": "w", "name": "W", "stage": 506, "points": [[0, 0, 0]],
       "boss": {"class": "uEm81", "name": "Wesker", "hp": 100, "phases": [{"add_every": 31}]}}]})";
    const auto loaded = Content::LoadFromStrings(bad);
    CHECK(std::any_of(loaded.errors.begin(), loaded.errors.end(), [](const std::string& e) { return e.find("add_every") != std::string::npos; }));
}

TEST_CASE("a boss with phases goes down twice before its real death, and its adds never clear the arena", "[director]") {
    ContentSources src = test::FixtureSources();
    src.maps = R"({"schema_version": 1, "maps": [
      {"id": "test_map", "name": "Test Map", "stage": 4, "max_alive": 3, "min_player_distance": 500,
       "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
       "roster": [{"class": "uEm10", "arms": [458992], "weight": 3}]},
      {"id": "u", "name": "U", "stage": 103, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Uroboros", "hp": 6000}},
      {"id": "w", "name": "W", "stage": 506, "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000]],
       "boss": {"class": "uEm81", "name": "Wesker", "hp": 8500, "phases": [
         {"down_seconds": 6, "down_action": "cEm80ActHiza", "rise_action": "cEm80ActProduction#3", "adds": [{"class": "uEm10", "count": 2}]},
         {"down_seconds": 4, "hp_fraction": 0.5, "adds": [{"class": "uEm40"}]}]}}]})";
    const auto content = test::Load(src);
    test::Harness h(content);
    h.rc.SetMapStage(506);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto boss = h.rc.DirectorTick(0.0, std::nullopt);
    REQUIRE(boss.size() == 1);
    REQUIRE(boss[0].boss);
    h.rc.DirectorSpawned(boss[0].ticket, "boss");
    const int bossHp = boss[0].hp;

    CHECK(h.rc.BossPhasesLeft() == 2);
    const auto one = h.rc.BossWouldDie(10.0);
    REQUIRE(one);
    CHECK(h.rc.BossPhasesLeft() == 1);
    CHECK(one->index == 0);
    CHECK(one->count == 2);
    CHECK(one->hp == bossHp);
    CHECK(one->phase.down_action == "cEm80ActHiza");
    CHECK(one->phase.rise_action == "cEm80ActProduction#3");
    CHECK(h.rc.DirectorTick(15.0, std::nullopt).empty());  // still down
    const auto adds = h.rc.DirectorTick(16.0, std::nullopt);
    REQUIRE(adds.size() == 2);
    CHECK(adds[0].add);
    CHECK(adds[0].unit_class == "uEm10");
    CHECK(adds[0].arm == 458992);  // its home roster's weapon
    h.rc.DirectorSpawned(adds[0].ticket, "a1");
    h.rc.DirectorSpawned(adds[1].ticket, "a2");
    const std::int64_t before = h.rc.state().supplies.balance();
    KillEvent k;
    k.now = 20.0;
    k.by_player = true;
    k.enemy_id = "a1";
    CHECK(h.rc.OnEnemyKilled(k).counted);
    k.now = 21.0;
    k.enemy_id = "a2";
    CHECK(h.rc.OnEnemyKilled(k).counted);
    CHECK(h.rc.RemainingEnemies() == 1);  // the arena waits for the boss
    CHECK(h.rc.state().supplies.balance() > before);  // an add's kill pays (its own transaction)

    const auto two = h.rc.BossWouldDie(30.0);
    REQUIRE(two);
    CHECK(two->index == 1);
    CHECK(two->hp == static_cast<int>(std::lround(bossHp * 0.5)));
    CHECK(h.rc.BossPhasesLeft() == 0);  // his last health point is his own again: the next death is real
    const auto mkono = h.rc.DirectorTick(34.0, std::nullopt);
    REQUIRE(mkono.size() == 1);
    CHECK(mkono[0].unit_class == "uEm40");
    CHECK(mkono[0].hp >= 6000);  // another map's boss comes with that boss's health
    CHECK_FALSE(h.rc.BossWouldDie(40.0));  // no phase left: the death is real
    KillEvent end;
    end.now = 41.0;
    end.by_player = true;
    end.enemy_id = "boss";
    end.target_is_boss = true;
    CHECK(h.rc.OnEnemyKilled(end).counted);
    CHECK(h.rc.RemainingEnemies() == 0);
}

TEST_CASE("a boss's phases are validated", "[director]") {
    auto errors = [](const std::string& boss) {
        ContentSources src = test::FixtureSources();
        src.maps = std::string(R"({"schema_version": 1, "maps": [{"id": "w", "name": "W", "stage": 506, "points": [[0,0,0]], "boss": )") + boss + "}]}";
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors(R"({"class": "uEm81", "name": "W", "hp": 8500, "phases": [{"down_seconds": 6, "adds": [{"class": "uEm81", "count": 2}]}]})").empty());
    CHECK_FALSE(errors(R"({"class": "uEm81", "name": "W", "phases": [{"adds": [{"class": "uEm99"}]}]})").empty());  // known to no map
    CHECK_FALSE(errors(R"({"class": "uEm81", "name": "W", "phases": [{"down_seconds": 100}]})").empty());
    CHECK_FALSE(errors(R"({"class": "uEm81", "name": "W", "phases": [{"hp_fraction": 0}]})").empty());
    CHECK_FALSE(errors(R"({"class": "uEm81", "name": "W", "phases": [{"adds": [{"class": "uEm81", "count": 50}]}]})").empty());
    CHECK_FALSE(errors(R"({"class": "uEm81", "name": "W", "phases": [{"sound": "x"}]})").empty());
}

TEST_CASE("the shipped Wesker goes down twice: small Majini, Executioners and a chainsaw, then Executioners and Uroboros Mkono", "[director]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const MapDef* hangar = r.content->FindMapByStage(506);
    REQUIRE(hangar != nullptr);
    REQUIRE(hangar->boss);
    REQUIRE(hangar->boss->phases.size() == 2);
    auto classes = [](const BossPhase& p) {
        std::string out;
        for (const BossAdd& a : p.adds) out += a.unit_class + "x" + std::to_string(a.count) + " ";
        return out;
    };
    CHECK(classes(hangar->boss->phases[0]) == "uEm10x3 uEm11x2 uEm20x2 uEm22x1 ");
    CHECK(classes(hangar->boss->phases[1]) == "uEm20x2 uEm41x1 ");
    // Each add comes from a map that knows it; Uroboros Mkono as a boss, with its health and its parts.
    for (const BossPhase& p : hangar->boss->phases) {
        for (const BossAdd& a : p.adds) {
            INFO(a.unit_class);
            const BossAddSource source = FindBossAdd(*r.content, a.unit_class);
            REQUIRE(source.home != nullptr);
            CHECK(source.boss == (a.unit_class == "uEm41"));
        }
    }
    const BossAddSource mkono = FindBossAdd(*r.content, "uEm41");
    CHECK(mkono.hp == 10000);
    REQUIRE(mkono.home != nullptr);
    CHECK(std::find(mkono.home->preload.begin(), mkono.home->preload.end(), "uEm41Arm") != mkono.home->preload.end());
}

// The user's picks for Uroboros Wesker and Jill (2026-11-22, the boss tuning board): MapBoss tuning.
TEST_CASE("a boss's tuning is validated, and the shipped bosses carry the user's picks", "[director]") {
    auto errors = [](const std::string& tuning) {
        ContentSources src = test::FixtureSources();
        src.maps = std::string(R"({"schema_version": 1, "maps": [{"id": "w", "name": "W", "stage": 508, "points": [[0,0,0]], "boss": {"class": "uEm82", "name": "W", "tuning": )") +
                   tuning + "}}]}";
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors(R"({"second_form_at": 0.6, "body_damage": 0.5, "rage_every": 60, "attack_chance": [0.5, 0.6, 0.8, 0.9, 1, 1]})").empty());
    CHECK_FALSE(errors(R"({"teleport": 1})").empty());                       // unknown
    CHECK_FALSE(errors(R"({"attack_chance": [0.5, 0.6]})").empty());         // six numbers
    CHECK_FALSE(errors(R"({"body_damage": 2})").empty());                    // out of range
    CHECK_FALSE(errors(R"({"rage_every": "often"})").empty());               // a number

    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const MapDef* volcano = r.content->FindMapByStage(508);
    REQUIRE(volcano != nullptr);
    REQUIRE(volcano->boss);
    CHECK(volcano->boss->hp == 8000);  // less tanky (2026-11-24, the Deck: "too tanky")
    CHECK(volcano->boss->Tuning("second_form_at", -1.0) == Catch::Approx(-1.0));  // his first death brings it instead
    REQUIRE(volcano->boss->phases.size() == 1);
    CHECK(volcano->boss->phases[0].transform);
    CHECK(volcano->boss->phases[0].down_action == "cEm82ActDmgCore");  // not StageChange: its giant form takes no hits
    CHECK(volcano->boss->phases[0].hp_fraction == Catch::Approx(1.0));
    CHECK(volcano->boss->phases[0].adds.empty());
    CHECK(volcano->boss->Tuning("body_damage") == Catch::Approx(0.6));
    CHECK(volcano->boss->Tuning("arm_dance", 1.0) == 0.0);  // "the attack that instantly throws you off": off
    CHECK(volcano->boss->Tuning("rage_every") == Catch::Approx(60));
    CHECK(volcano->boss->Tuning("specials_every") == Catch::Approx(20));
    CHECK(volcano->boss->Tuning("dodge_chance", -1.0) == Catch::Approx(-1.0));  // not set: the fallback
    const MapDef* monarch = r.content->FindMapByStage(309);
    REQUIRE(monarch != nullptr);
    REQUIRE(monarch->boss);
    CHECK(monarch->boss->hp == 15000);
    CHECK_FALSE(monarch->boss->spawn);  // no balcony start: she fought from up there at a player below
    REQUIRE(monarch->boss->tuning.count("attack_chance") == 1);
    CHECK(monarch->boss->tuning.at("attack_chance") == std::vector<double>{0.5, 0.6, 0.8, 0.9, 1.0, 1.0});
    CHECK(monarch->boss->Tuning("fire_cooldown_max") == Catch::Approx(1.4));
    CHECK(monarch->boss->Tuning("melee_every") == Catch::Approx(5));
    CHECK(monarch->boss->Tuning("wide_fire_every") == Catch::Approx(10));
    CHECK(monarch->boss->Tuning("flinch_only_explosives") == Catch::Approx(1));
    CHECK(monarch->boss->Tuning("explosive_damage", 1.0) == Catch::Approx(0.5));  // half an explosion (the user, 2026-11-28)
    CHECK(monarch->boss->Tuning("dodge_chance") == Catch::Approx(0.6));
    // The user, 2026-12-04: "make it that one in X attacks are not broken by shooting at her, and next shots after the first
    // one deal decreasingly less damage until she finishes her animation".
    CHECK(monarch->boss->Tuning("armor_every") == Catch::Approx(3));
    CHECK(monarch->boss->Tuning("repeat_damage") == Catch::Approx(0.7));
    CHECK(monarch->boss->Tuning("repeat_damage_floor") == Catch::Approx(0.25));
    CHECK(monarch->boss->Tuning("no_rescue") == Catch::Approx(1));  // "remove the possibility to "talk" to jill (boss) and "save" her"
    CHECK_FALSE(errors(R"({"no_rescue": 2})").empty());
    CHECK_FALSE(errors(R"({"armor_every": 0.5})").empty());   // at least every attack
    CHECK_FALSE(errors(R"({"repeat_damage": 0})").empty());   // never a hit that does nothing
}

// The user, 2026-12-04: "Excella boss regeneration is bad, doesn't give enough ammo... She's a horrible boss choice usually,
// lets make it more fun". Uroboros Aheri: her waits cut, her core breaks worth her health, ammo from her adds.
TEST_CASE("Uroboros Aheri: shorter waits, breaks that count, ammo from her adds, health in line", "[director]") {
    auto errors = [](const std::string& tuning) {
        ContentSources src = test::FixtureSources();
        src.maps = std::string(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 511, "points": [[0,0,0]], "boss": {"class": "uEm42", "name": "A", "tuning": )") +
                   tuning + "}}]}";
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors(R"({"core_wait": 20, "core_break_damage": 0.2, "slime_ammo": 0.34, "tentacle_ammo": 1, "round_ammo": 1})").empty());
    CHECK_FALSE(errors(R"({"core_wait": 1})").empty());            // never under 5 s: she still needs her own moves
    CHECK_FALSE(errors(R"({"core_break_damage": 1})").empty());    // a break never kills her outright
    CHECK_FALSE(errors(R"({"slime_ammo": 9})").empty());           // out of range

    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const MapDef* deck = r.content->FindMapByStage(511);
    REQUIRE(deck != nullptr);
    REQUIRE(deck->boss);
    CHECK(deck->boss->unit_class == "uEm42");
    // 28000 times arena 8's scale went past the game's 32767; now at Jill's and Mkono's size once scaled.
    CHECK(deck->boss->hp == 12000);
    CHECK(deck->boss->Tuning("core_wait") == Catch::Approx(20));
    CHECK(deck->boss->Tuning("core_break_damage") == Catch::Approx(0.2));
    CHECK(deck->boss->Tuning("slime_ammo") == Catch::Approx(0.34));
    CHECK(deck->boss->Tuning("tentacle_ammo") == Catch::Approx(1.0));
    CHECK(deck->boss->Tuning("round_ammo") == Catch::Approx(1.0));
}

// Elite enemies (the user, 2026-11-23: "Elite enemies get unlocked once you beat stage 12, those get an element like
// our weapons, and all of them have a special effect that you'll have to overcome").
TEST_CASE("elites: a regular enemy is one by the arena's chance, with one of its elements", "[director]") {
    ArenaThreat on;
    on.elite_chance = 1.0;
    on.elite_elements = {"shock", "cryo"};
    Director d(TestMap(3), 8, 1, 42, on);
    std::set<std::string> seen;
    int spawned = 0;
    double now = 0.0;
    for (int round = 0; round < 40 && spawned < 8; ++round, now += 10.0) {
        for (const SpawnRequest& r : d.Tick(now, std::array<double, 3>{5000.0, 0.0, 5000.0})) {
            CHECK((r.elite == "shock" || r.elite == "cryo"));
            seen.insert(r.elite);
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            d.Died(id);
            ++spawned;
        }
    }
    CHECK(spawned == 8);
    CHECK(seen.size() == 2);
    // Off: no elite, and the very spawns of a director without them (no roll is drawn).
    Director plain(TestMap(3), 6, 1, 42), off(TestMap(3), 6, 1, 42, ArenaThreat{});
    const auto a = plain.Tick(0.0, std::array<double, 3>{5000.0, 0.0, 5000.0});
    const auto b = off.Tick(0.0, std::array<double, 3>{5000.0, 0.0, 5000.0});
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].pos == b[i].pos);
        CHECK(a[i].unit_class == b[i].unit_class);
        CHECK(a[i].elite.empty());
        CHECK(b[i].elite.empty());
    }
}

TEST_CASE("elites come once the 12th arena's boss is beaten, and their kills pay more", "[director]") {
    ContentSources src = test::FixtureSources();
    src.maps = kMapsJson;
    json eco = json::parse(src.economy);
    eco["elites"] = {{"unlock", "boss:uEm82"}, {"chance", 1.0}, {"elements", {"toxic"}}, {"supplies_mult", 3.0}};
    src.economy = eco.dump();
    const auto content = test::Load(src);
    const auto spawnsOf = [&](Profile profile) {
        test::Harness h(content, std::move(profile));
        h.rc.SetMapStage(4);
        REQUIRE(h.rc.StartRun("alpha", 3).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        return h.rc.DirectorTick(0.0, std::nullopt);
    };
    for (const SpawnRequest& r : spawnsOf(Profile{})) CHECK(r.elite.empty());  // not beaten yet
    Profile beaten;
    beaten.stats.bosses_beaten.insert("boss:uEm82");
    const auto elites = spawnsOf(beaten);
    REQUIRE_FALSE(elites.empty());
    for (const SpawnRequest& r : elites) CHECK(r.elite == "toxic");

    // An elite's kill: three times the supplies of a plain one.
    test::Harness h(content, beaten);
    h.rc.SetMapStage(4);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto spawns = h.rc.DirectorTick(0.0, std::nullopt);
    REQUIRE(spawns.size() >= 2);
    h.rc.DirectorSpawned(spawns[0].ticket, "plain");
    h.rc.DirectorSpawned(spawns[1].ticket, "elite");
    KillEvent k;
    k.now = 1.0;
    k.by_player = true;
    k.enemy_id = "plain";
    const std::int64_t plain = h.rc.OnEnemyKilled(k).supplies_awarded;
    k.now = 2.0;
    k.enemy_id = "elite";
    k.elite = true;
    const std::int64_t elite = h.rc.OnEnemyKilled(k).supplies_awarded;
    CHECK(plain > 0);
    CHECK(elite >= plain * 2);
}

// Mini-bosses (2026-11-28, the user: "Affixes, very rare, also can work with mini-bosses"): an affix instead of an element,
// one alive at a time, a key on its kill.
TEST_CASE("mini-boss elites: one affix, one alive at a time, a key on the kill", "[director]") {
    ArenaThreat on;
    on.elite_chance = 1.0;
    on.elite_elements = {"toxic"};
    on.elite_affixes = {"swift", "armored"};
    on.elite_max_alive = 1;
    Director d(TestMap(3), 12, 1, 7, on);
    std::vector<std::pair<std::string, std::string>> alive;  // id, its elite
    int elites = 0, peak = 0;
    double now = 0.0;
    for (int round = 0; round < 60 && elites < 3; ++round, now += 10.0) {
        for (const SpawnRequest& r : d.Tick(now, std::array<double, 3>{5000.0, 0.0, 5000.0})) {
            if (!r.elite.empty()) {
                CHECK((r.elite == "swift" || r.elite == "armored"));  // an affix, never the element
                ++elites;
            }
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            alive.emplace_back(id, r.elite);
        }
        int now_elites = 0;
        for (const auto& [id, e] : alive) now_elites += e.empty() ? 0 : 1;
        peak = std::max(peak, now_elites);
        // The elite dies first, then a plain one.
        const auto first = std::find_if(alive.begin(), alive.end(), [](const auto& a) { return !a.second.empty(); });
        const auto victim = first != alive.end() ? first : alive.begin();
        if (victim != alive.end()) {
            d.Died(victim->first);
            alive.erase(victim);
        }
    }
    CHECK(elites >= 2);  // another came once the first had died
    CHECK(peak == 1);    // never two at once

    // Its kill gives a key (economy elites.key), whatever the drop chance.
    ContentSources src = test::FixtureSources();
    src.maps = kMapsJson;
    json eco = json::parse(src.economy);
    eco["elites"] = {{"unlock", "boss:uEm82"}, {"chance", 1.0}, {"affixes", {"vampiric"}}, {"max_alive", 1}, {"key", true}};
    eco["keys"] = {{"enabled", true}, {"drop_chance", 0.0}, {"classes", {"uEm1"}}, {"max", 3}};
    src.economy = eco.dump();
    const auto content = test::Load(src);
    Profile beaten;
    beaten.stats.bosses_beaten.insert("boss:uEm82");
    test::Harness h(content, beaten);
    h.rc.SetMapStage(4);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto spawns = h.rc.DirectorTick(0.0, std::nullopt);
    REQUIRE_FALSE(spawns.empty());
    CHECK(spawns[0].elite == "vampiric");
    h.rc.DirectorSpawned(spawns[0].ticket, "boss1");
    KillEvent k;
    k.now = 1.0;
    k.by_player = true;
    k.enemy_id = "boss1";
    k.enemy_class = "uEm10";
    k.elite = true;
    CHECK(h.rc.OnEnemyKilled(k).key_dropped);
    CHECK(h.rc.state().keys == 1);
}

TEST_CASE("the elites' section is checked when loaded", "[director]") {
    ContentSources src = test::FixtureSources();
    json eco = json::parse(src.economy);
    eco["elites"] = {{"chance", 0.1}, {"elements", {"plasma"}}};
    src.economy = eco.dump();
    const auto bad = Content::LoadFromStrings(src);
    CHECK(std::any_of(bad.errors.begin(), bad.errors.end(), [](const std::string& e) { return e.find("unknown element") != std::string::npos; }));
    eco["elites"] = {{"chance", 0.1}};
    src.economy = eco.dump();
    const auto none = Content::LoadFromStrings(src);
    CHECK(std::any_of(none.errors.begin(), none.errors.end(), [](const std::string& e) { return e.find("at least one element") != std::string::npos; }));
    eco["elites"] = {{"chance", 0.1}, {"affixes", {"invisible"}}};
    src.economy = eco.dump();
    const auto affix = Content::LoadFromStrings(src);
    CHECK(std::any_of(affix.errors.begin(), affix.errors.end(), [](const std::string& e) { return e.find("unknown affix") != std::string::npos; }));
    // The shipped one loads.
    REQUIRE(Content::LoadFromDirectory(test::ConfigDir()).ok());
    CHECK_FALSE(Content::LoadFromDirectory(test::ConfigDir()).content->economy().elites.elements.empty());
}

TEST_CASE("with the map's special points the big ones and the dogs come only from them; the rest from any", "[director]") {
    // The user, 2026-12-02: "since I place manually spawns, I can make it so I can have spawns for specially enemies, so I know
    // for a fact that they can't get stuck" (the map editor marks them; dogs and Executioners cannot jump walls).
    MapDef map = TestMap(4);
    map.special_after = 0.0;
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}, {0, 0, -2000}, {1500, 0, 1500}};
    map.special_points = {{2000.3, 0, 0.2}};  // matched within half a metre
    const auto atMarked = [](const SpawnRequest& r) { return std::fabs(r.pos[0] - 2000.0) < 1.0 && std::fabs(r.pos[2]) < 1.0; };
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{0.0, 0.0, 0.0};
    const auto count = [&](MapDef m, std::uint64_t seed, int& all, int& marked) {
        Director d(m, 200, 1, seed);
        for (double now = 0.0; now < 300.0 && all < 40; now += 1.0) {
            for (const auto& r : d.Tick(now, player)) {
                const std::string id = "u" + std::to_string(r.ticket);
                d.Spawned(r.ticket, id);
                d.Died(id);
                ++all;
                if (atMarked(r)) ++marked;
            }
        }
    };
    MapEnemy special{"uEm20", {}, {}, 1, 1.0};
    special.special = true;
    special.max_alive = 1;
    MapEnemy dog{"uEm30", {}, {}, 1, 1.0};
    dog.ground = true;
    for (const MapEnemy& e : {special, dog}) {
        INFO(e.unit_class);
        MapDef m = map;
        m.roster = {e};
        int all = 0, marked = 0;
        count(m, 21, all, marked);
        CHECK(all == 40);
        CHECK(marked == all);
    }
    // A Majini: from any point.
    MapDef m = map;
    m.roster = {MapEnemy{"uEm10", {}, {}, 1, 1.0}};
    int all = 0, marked = 0;
    count(m, 22, all, marked);
    CHECK(all == 40);
    CHECK(marked < all);
    // No marked points: the dogs from any.
    MapDef none = map;
    none.special_points.clear();
    none.roster = {dog};
    all = marked = 0;
    count(none, 23, all, marked);
    CHECK(marked < all);
}

TEST_CASE("the adapter's ground points: dogs come only from them, another enemy while none are known; marks win", "[director]") {
    // The user, 2026-12-14: "Dogs can spawn outside the normal map where only normal majini can climb". The adapter checks
    // which of a map's points a dog can walk to the players from (the game's collision) and hands them over.
    MapDef map = TestMap(4);
    map.special_after = 0.0;
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}, {0, 0, -2000}, {1500, 0, 1500}};
    const std::vector<std::array<double, 3>> ground = {{2000, 0, 0}, {0, 0, -2000}};
    const auto onGround = [&](const SpawnRequest& r) {
        return std::any_of(ground.begin(), ground.end(), [&](const auto& g) { return std::fabs(r.pos[0] - g[0]) < 1.0 && std::fabs(r.pos[2] - g[2]) < 1.0; });
    };
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{0.0, 0.0, 0.0};
    MapEnemy dog{"uEm30", {}, {}, 1, 1.0};
    dog.ground = true;
    MapEnemy majini{"uEm10", {}, {}, 1, 1.0};
    MapEnemy special{"uEm20", {}, {}, 1, 1.0};
    special.special = true;
    special.max_alive = 1;
    struct Tally {
        int all = 0, dogs = 0, dogsOnGround = 0, specials = 0, specialsOnGround = 0, majiniOnGround = 0, majini = 0;
    };
    const auto run = [&](MapDef m, std::uint64_t seed, const std::vector<std::array<double, 3>>& points, bool checking) {
        Tally t;
        Director d(m, 200, 1, seed);
        d.SetGroundPoints(points, checking);
        for (double now = 0.0; now < 400.0 && t.all < 60; now += 1.0) {
            for (const auto& r : d.Tick(now, player)) {
                const std::string id = "u" + std::to_string(r.ticket);
                d.Spawned(r.ticket, id);
                d.Died(id);
                ++t.all;
                if (r.unit_class == "uEm30") {
                    ++t.dogs;
                    t.dogsOnGround += onGround(r) ? 1 : 0;
                } else if (r.unit_class == "uEm20") {
                    ++t.specials;
                    t.specialsOnGround += onGround(r) ? 1 : 0;
                } else {
                    ++t.majini;
                    t.majiniOnGround += onGround(r) ? 1 : 0;
                }
            }
        }
        return t;
    };
    MapDef mixed = map;
    mixed.roster = {majini, dog};
    // Ground points known: the dogs from them, the Majini from any.
    const Tally known = run(mixed, 31, ground, false);
    CHECK(known.all == 60);
    CHECK(known.dogs > 5);
    CHECK(known.dogsOnGround == known.dogs);
    CHECK(known.majiniOnGround < known.majini);
    // The big one too (a special: kept out at once, so nearly every spawn here is it).
    MapDef big = map;
    big.roster = {majini, special};
    const Tally bigs = run(big, 35, ground, false);
    CHECK(bigs.specials > 5);
    CHECK(bigs.specialsOnGround == bigs.specials);
    // Still checking, none found: no dog at all, the others come in their place (the arena still fills).
    const Tally checking = run(mixed, 31, {}, true);
    CHECK(checking.all == 60);
    CHECK(checking.dogs == 0);
    // Nor a big one (the second read, 2026-12-14: they took any point while the dogs waited).
    const Tally bigChecking = run(big, 35, {}, true);
    CHECK(bigChecking.all == 60);
    CHECK(bigChecking.specials == 0);
    // Checking and no other enemy on the roster: the dogs after all (as before), so the arena never stalls.
    MapDef dogsOnly = map;
    dogsOnly.roster = {dog};
    CHECK(run(dogsOnly, 32, {}, true).all == 60);
    // Nothing handed over (no collision, an online guest): the dogs from any point, as before.
    MapDef dogs = map;
    dogs.roster = {majini, dog};
    const Tally before = run(dogs, 33, {}, false);
    CHECK(before.dogs > 5);
    CHECK(before.dogsOnGround < before.dogs);
    // The only ground point too close to the player (they are few and near the players at first): no dog in their face,
    // another enemy instead.
    MapDef close = dogs;
    close.points.push_back({300, 0, 0});
    const Tally inFace = run(close, 36, {{300, 0, 0}}, false);
    CHECK(inFace.all == 60);
    CHECK(inFace.dogs == 0);
    // The map's own marks win over the adapter's points.
    MapDef marked = dogs;
    marked.special_points = {{-2000, 0, 0}};
    Director d(marked, 200, 1, 34);
    d.SetGroundPoints(ground, false);
    int dogsSeen = 0;
    for (double now = 0.0; now < 400.0 && dogsSeen < 10; now += 1.0) {
        for (const auto& r : d.Tick(now, player)) {
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            d.Died(id);
            if (r.unit_class != "uEm30") continue;
            ++dogsSeen;
            CHECK(r.pos[0] == -2000.0);
        }
    }
    CHECK(dogsSeen == 10);
}

// MrPatriot's report "Coop Champion is a Coward" (2026-12-25): on the Ship Deck (no special points) the ground check reached
// no point, so the champion fight's champion, a big one with nothing to come in his place, was held for the check's whole
// minute; the online host's 30 s without an enemy ended the run first.
TEST_CASE("a champion alone in his arena waits for the ground check 20 s at most; a big add beside the boss waits on", "[director]") {
    MapDef map = TestMap(4);
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}, {0, 0, -2000}};
    map.roster = {MapEnemy{"uEm10", {}, {}, 1, 1.0}};
    map.boss = MapBoss{"uEm22", "Chainsaw Majini", 7000};  // a champion fight: its champion at a map point
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{0.0, 0.0, 0.0};
    // Still checking, no point known: held (the host is told so), then he comes after kGroundWaitAlone.
    Director d(map, 1, 1, 7);
    d.SetGroundPoints({}, true);
    double came = -1.0;
    for (double now = 100.0; now < 200.0 && came < 0.0; now += 0.5) {
        const auto out = d.Tick(now, player);
        if (out.empty()) {
            CHECK(d.WaitingForGround());
            continue;
        }
        REQUIRE(out.size() == 1);
        CHECK(out[0].boss);
        came = now - 100.0;
    }
    CHECK(came >= Director::kGroundWaitAlone);
    CHECK(came < Director::kGroundWaitAlone + 1.0);
    CHECK_FALSE(d.WaitingForGround());
    // A ground point known: at once, from it, nothing held.
    Director e(map, 1, 1, 7);
    e.SetGroundPoints({{0, 0, -2000}}, true);
    const auto at = e.Tick(100.0, player);
    REQUIRE(at.size() == 1);
    CHECK(at[0].pos[2] == -2000.0);
    CHECK_FALSE(e.WaitingForGround());
    // Not alone: a boss at its story spot standing, his big add queued while the check knows no point. It waits on past
    // 20 s (the boss is there to fight), and comes once the check gives up (nothing handed over: as before).
    MapDef story = map;
    story.boss = MapBoss{"uEm40", "Beast", 5000};
    story.boss->spawn = std::array<double, 3>{0.0, 0.0, 1500.0};
    Director f(story, 1, 1, 7);
    f.SetGroundPoints({}, true);
    const auto boss = f.Tick(100.0, player);
    REQUIRE(boss.size() == 1);
    f.Spawned(boss[0].ticket, "boss");
    f.AddWave({Director::AddSpec{MapEnemy{"uEm22"}, 5000}}, 100.0);
    for (double now = 100.5; now < 160.0; now += 0.5) {
        CHECK(f.Tick(now, player).empty());
        CHECK(f.WaitingForGround());
    }
    f.SetGroundPoints({}, false);
    const auto add = f.Tick(160.5, player);
    REQUIRE(add.size() == 1);
    CHECK(add[0].add);
    CHECK_FALSE(f.WaitingForGround());
}

TEST_CASE("a stuck dog on a map checked on foot moves only to a ground point, or stays", "[director]") {
    MapDef map = TestMap(4);
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}, {0, 0, -2000}};
    MapEnemy dog{"uEm30", {}, {}, 1, 1.0};
    dog.ground = true;
    map.roster = {dog};
    map.max_alive = 1;
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{0.0, 0.0, 0.0};
    Director d(map, 10, 1, 41);
    d.SetGroundPoints({{0, 0, -2000}}, false);
    const auto out = d.Tick(0.0, player);
    REQUIRE(out.size() == 1);
    CHECK(out[0].pos[2] == -2000.0);
    d.Spawned(out[0].ticket, "dog");
    // The adapter's 10 s rescue of a dog stuck outside asks which units are ground-bound: the dog, and nothing not ours.
    CHECK(d.GroundBound("dog"));
    CHECK_FALSE(d.GroundBound("nobody"));
    // Its own point is the only ground point: no other to go to, it stays.
    CHECK_FALSE(d.Relocate("dog", player).has_value());
    // A second ground point: it goes there, and never to one off the ground.
    d.SetGroundPoints({{0, 0, -2000}, {2000, 0, 0}}, false);
    const auto to = d.Relocate("dog", player);
    REQUIRE(to.has_value());
    CHECK((*to)[0] == 2000.0);
}

TEST_CASE("a champion's dog add is ground-bound: from a ground point, moved only to one; other adds never move", "[director]") {
    // The second read (2026-12-14): a champion fight's adds include the dogs, and the 10 s rescue asked only the budget's units.
    MapDef map = TestMap(4);
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}, {0, 0, -2000}};
    const std::optional<std::array<double, 3>> player = std::array<double, 3>{0.0, 0.0, 0.0};
    const auto onGround = [](const std::array<double, 3>& p) { return p[2] == -2000.0 || p[0] == 2000.0; };
    Director d(map, 10, 1, 43);
    d.SetGroundPoints({{0, 0, -2000}, {2000, 0, 0}}, false);
    MapEnemy dog{"uEm30", {}, {}, 1, 1.0};
    dog.ground = true;
    d.AddWave({Director::AddSpec{dog, 0}, Director::AddSpec{MapEnemy{"uEm10"}, 0}}, 0.0);
    std::string dogId, manId;
    for (const SpawnRequest& r : d.Tick(1.0, player)) {
        if (!r.add) continue;
        const std::string id = "add" + std::to_string(r.ticket);
        d.Spawned(r.ticket, id);
        if (r.unit_class == "uEm30") {
            dogId = id;
            CHECK(onGround(r.pos));
        } else {
            manId = id;
        }
    }
    REQUIRE_FALSE(dogId.empty());
    REQUIRE_FALSE(manId.empty());
    CHECK(d.GroundBound(dogId));
    CHECK_FALSE(d.GroundBound(manId));
    const auto to = d.Relocate(dogId, player);
    REQUIRE(to.has_value());
    CHECK(onGround(*to));
    CHECK_FALSE(d.Relocate(manId, player).has_value());
    CHECK(d.Died(dogId));
    CHECK_FALSE(d.GroundBound(dogId));
}

TEST_CASE("the map editor marks points for the big ones and takes the map's marks off; the file keeps both", "[director]") {
    MapDef map = TestMap(4);
    map.points = {{0, 0, 2000}, {2000, 0, 0}, {-2000, 0, 0}};
    map.special_points = {{-2000, 0, 0}};
    MapEdit edit;
    edit.special = {{0, 0, 2000}};
    edit.unspecial = {{-2000.2, 0, 0}};
    const MapDef out = ApplyMapEdit(map, edit);
    REQUIRE(out.special_points.size() == 1);
    CHECK(out.special_points[0][2] == 2000.0);
    MapEdits edits;
    edits[505] = edit;
    const auto back = ParseMapEdits(SerializeMapEdits(edits));
    REQUIRE(back);
    REQUIRE(back->count(505) == 1);
    CHECK(back->at(505).special.size() == 1);
    CHECK(back->at(505).unspecial.size() == 1);
}
