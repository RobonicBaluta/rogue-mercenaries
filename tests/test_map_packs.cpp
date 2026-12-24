// The Map Pack 3 workshop (2026-12-16): the marsh's two villages, the Oil Refinery and the Oil Field Dock, a share of one's crowd
// out of the water ("but no dogs down!"), the pipes cold, the gate open, nobody of the story's beside the players.
// The New Maps and Arenas workshop (2026-12-15), map pack 2, Lost in Nightmares: the Estate Hall and The Sewers, with the
// anchor monster's grab mashed out of ("anchor"); and map pack 1, Desperate Escape: four yards of two long campaign areas as
// arenas of their own, the line a run's arenas are drawn from ("repeat": no map twice until every other has come, the last
// run's at the back of the line, p-first: a new one at the front until it has been fought on), the NEW tag (p-new), a
// champion's home (p-home), a song of a map's own (p-theme) and the yard's edge ("edge").
#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/host_early_gate.h"
#include "../adapters/re5/src/intermission_screens.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "../adapters/re5/src/re5_layout.h"
#include "../adapters/re5/src/run_map_view.h"
#include "../adapters/re5/src/stage_guests.h"
#include "rm/albums.h"
#include "rm/grab_mash.h"
#include "rm/routes.h"
#include "rm/stops.h"
#include "rm/yard_watch.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;
namespace om = rmre5::online_maps;

namespace {

std::shared_ptr<const Content> Shipped() {
    const ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    return loaded.content;
}

// `count` small maps, every one fit for every node; those from `new_from` on come from pack 1.
ContentSources ManyMaps(int count, int new_from = 1000) {
    ContentSources src = test::FixtureSources();
    json maps = {{"schema_version", 1}, {"maps", json::array()}};
    for (int i = 0; i < count; ++i) {
        json m = {{"id", "m" + std::to_string(i)}, {"name", "Map " + std::to_string(i)}, {"stage", 100 + i},
                  {"points", {{0, 0, 0}}}, {"roster", {{{"class", "uEm10"}}}}};
        if (i >= new_from) m["pack"] = 1;
        maps["maps"].push_back(std::move(m));
    }
    src.maps = maps.dump();
    return src;
}

std::vector<int> Pool(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation && !m.boss) out.push_back(m.stage);
    }
    return out;
}

std::map<int, int> Uses(const RunMap& map) {
    std::map<int, int> out;
    for (const auto& layer : map.layers) {
        for (const RunMapNode& n : layer) ++out[n.map_key];
    }
    return out;
}

// The content with maps.json changed.
std::vector<std::string> ErrorsWith(const std::function<void(json& yard)>& edit, const char* id = "de_floodlight_yard") {
    ContentSources src = ReadContentSources(test::ConfigDir());
    json maps = json::parse(src.maps);
    for (json& m : maps["maps"]) {
        if (m["id"] == id) edit(m);
    }
    src.maps = maps.dump();
    return Content::LoadFromStrings(src).errors;
}

bool Mentions(const std::vector<std::string>& errors, const std::string& text) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(text) != std::string::npos; });
}

struct Yard {
    int key;
    const char* id;
    int loads;
};
constexpr Yard kYards[] = {{712, "de_loading_yard", 702}, {713, "de_burning_yard", 702}, {714, "de_gorge", 703}, {715, "de_floodlight_yard", 703}};
constexpr Yard kNightmares[] = {{716, "lin_estate_hall", 700}, {705, "lin_sewers", 705}};  // pack 2
constexpr Yard kMarsh[] = {{212, "stilt_village", 200}, {213, "palisade_village", 200}, {207, "oil_refinery", 207}, {209, "oil_dock", 209}};  // pack 3
constexpr int kNewMaps = 10;

// Every map the packs brought.
std::vector<Yard> Packs() {
    std::vector<Yard> out(std::begin(kYards), std::end(kYards));
    out.insert(out.end(), std::begin(kNightmares), std::end(kNightmares));
    out.insert(out.end(), std::begin(kMarsh), std::end(kMarsh));
    return out;
}

}  // namespace

TEST_CASE("map pack 1: each yard is a map of its own on the stage it loads, everything inside its bounds", "[map_packs]") {
    const auto content = Shipped();
    const json pictures = json::parse(test::ReadText(test::ConfigDir() / "map_pictures.json"));
    for (const Yard& yard : kYards) {
        INFO(yard.id);
        const MapDef* m = content->FindMapByStage(yard.key);
        REQUIRE(m != nullptr);
        CHECK(content->FindMap(yard.id) == m);
        CHECK(m->LoadedStage() == yard.loads);
        CHECK(m->pack == 1);
        CHECK(m->rotation);
        CHECK_FALSE(m->boss);
        REQUIRE(m->area);
        REQUIRE(m->start);
        REQUIRE(m->start2);
        CHECK(m->area->Holds((*m->start)[0], (*m->start)[1], (*m->start)[2], YardWatch::kMargin));
        CHECK(m->area->Holds((*m->start2)[0], (*m->start2)[1], (*m->start2)[2], YardWatch::kMargin));
        CHECK(m->points.size() >= 12);
        CHECK(m->chests.size() >= 4);
        for (const auto& p : m->points) CHECK(m->area->Holds(p[0], p[1], p[2]));
        CHECK(m->max_alive <= static_cast<int>(m->points.size()));
        CHECK(pictures["pictures"].contains(std::to_string(yard.key)));
    }
    // The Gorge's gates and doors are out of the way (the user's, the F8 editor, 2026-12-15), and every boulder with two more
    // doors (Discord 1585658217340608563, "Stuck Enemies on the gorge", 2026-12-24: enemies spawned at 2273 186 5797 stood
    // shut in behind boulder U231; the point at 1284 -581 5273 stood in door U135; dogs piled up at door U136); the Floodlight
    // Yard, on the same stage, keeps its own.
    const std::vector<std::string>& gorge = content->FindMapByStage(714)->hide_models;
    CHECK(gorge == std::vector<std::string>{"om0216F_IDo00", "OM0215_IDo00_U003", "OM102C_IDo00_U070", "OM102C_IDo00_U071", "OM0215_IDo00_U002",
                                            "om100F_IDo00_U135", "om100F_IDo00_U136"});
    const auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    const auto hidden = [&](const std::string& record) {  // world.cpp IsHiddenModel: a name's start, any case
        return std::any_of(gorge.begin(), gorge.end(), [&](const std::string& h) { return lower(record).rfind(lower(h), 0) == 0; });
    };
    for (const char* boulder : {"om0216F_IDo00_U220", "om0216F_IDo00_U222", "om0216F_IDo00_U223", "om0216F_IDo00_U224", "om0216F_IDo00_U225",
                                "om0216F_IDo00_U226", "om0216F_IDo00_U227", "om0216F_IDo00_U228", "om0216F_IDo00_U230", "om0216F_IDo00_U231"}) {
        INFO(boulder);
        CHECK(hidden(boulder));
    }
    CHECK(hidden("om100F_IDo00_U135"));
    CHECK(hidden("om100F_IDo00_U136"));
    CHECK_FALSE(hidden("om100F_IDo00_U140"));  // the Floodlight Yard's door, not the Gorge's
    CHECK_FALSE(hidden("OM0215_IDo00_U001"));  // the gate at the yard's south edge stays
    CHECK(content->FindMapByStage(715)->hide_models.empty());
    // Every other map is its own stage, as before, and none carries the tag.
    const std::vector<Yard> packs = Packs();
    for (const MapDef& m : content->maps()) {
        if (std::any_of(packs.begin(), packs.end(), [&](const Yard& y) { return y.key == m.stage; })) continue;
        INFO(m.id);
        CHECK(m.LoadedStage() == m.stage);
        CHECK(m.pack == 0);
        CHECK_FALSE(m.area);
    }
}

// Discord 1582702999254474824 (2026-12-16, 0.3.9c): "Majini that spawn inside a closed container". Stage 702 has two whose doors
// only the story opens (OM092C U010, OM0925 U009): the Burning Yard's last three stood in one, 27 m from the player.
TEST_CASE("no map of stage 702 puts anyone or anything in its two shut containers", "[map_packs]") {
    const auto content = Shipped();
    const auto shut = [](const std::array<double, 3>& p) {
        const bool first = p[0] > 14966 && p[0] < 15152 && p[1] > -640 && p[1] < -400 && p[2] > -15582 && p[2] < -15036;
        const bool second = p[0] > 15896 && p[0] < 16481 && p[1] > -680 && p[1] < -440 && p[2] > -13841 && p[2] < -13642;
        return first || second;
    };
    CHECK(shut({15028.5, -566.7, -15523.2}));  // where the log has all three spawn
    CHECK(shut({15937.0, -611.0, -13766.0}));  // where the rescues found one, behind the other door
    int maps = 0;
    for (const MapDef& m : content->maps()) {
        if (m.LoadedStage() != 702) continue;
        ++maps;
        INFO(m.id);
        for (const auto* list : {&m.points, &m.small_only_points, &m.special_points, &m.chests}) {
            for (const auto& p : *list) {
                INFO(p[0] << " " << p[1] << " " << p[2]);
                CHECK_FALSE(shut(p));
            }
        }
        if (m.start) CHECK_FALSE(shut(*m.start));
        if (m.start2) CHECK_FALSE(shut(*m.start2));
    }
    CHECK(maps == 3);  // Desperate Escape, the Loading Yard, the Burning Yard
}

// Discord #bug-reports "enemy spawn ship" 1584374400759627776 (God-Wesker, 0.3.9j, 2026-12-21): "Majini spawn outside the map and
// get stuck". In the kept logs the Majini placed in five dead ends of the campaign's Ship Deck (s500) got stuck 87 times in 254
// spawns, those on its other points 37 in 3214; on the Mercenaries Ship Deck (6) the point by a container door a run never opens
// 30 in 140 (scripts/special_points.py DEAD_ENDS). No spawn point goes in; chests may (a player gets in by a built ladder).
TEST_CASE("the Ship Decks put no one in their dead ends", "[map_packs]") {
    const auto content = Shipped();
    using Box = std::array<double, 6>;  // x0, y0, z0, x1, y1, z1
    const std::map<int, std::vector<Box>> dead = {
        {500,
         {
             {-1450, 1600, 3850, -800, 1800, 4750},  // the deck 17 m up (x -14 to -8 m)
             {-1500, 200, 4600, -1250, 300, 5700},   // the walkway 2.5 m up at x -14 m, past z 46 m
             {2850, -50, 800, 3650, 200, 2800},      // the floor at x 29 to 36 m, left only by ladders
             {1450, -50, 3550, 1600, 50, 3900},      // a nook at x 15 m, z 36 to 38 m
             {-150, 200, 4600, 450, 300, 5750},      // the deck 2.5 m up at x 0 to 3 m, past z 46 m
         }},
        {6, {{2400, 150, 4800, 2600, 300, 4960}}},  // by the container door OM0925 U176
    };
    const auto in = [&](int stage, const std::array<double, 3>& p) {
        for (const Box& b : dead.at(stage)) {
            if (p[0] >= b[0] && p[0] <= b[3] && p[1] >= b[1] && p[1] <= b[4] && p[2] >= b[2] && p[2] <= b[5]) return true;
        }
        return false;
    };
    CHECK(in(500, {3269.6, 0.0, 2707.3}));     // the tester's Majini, 2026-12-20 22:43:01 (stuck 142 s at 3025 0 2775)
    CHECK(in(500, {-1105.3, 1702.1, 3923.5}));  // 6 of its 8 stuck
    CHECK(in(500, {-1347.3, 250.0, 4689.5}));   // 5 of 7
    CHECK(in(6, {2495.9, 219.0, 4882.7}));       // 30 of 140, at 2495 519 5178
    CHECK_FALSE(in(500, {529.4, 0.0, 2613.4}));  // the start
    std::map<int, int> maps;
    for (const MapDef& m : content->maps()) {
        const int stage = m.LoadedStage();
        if (!dead.count(stage) || m.fan) continue;
        ++maps[stage];
        INFO(m.id);
        for (const auto* list : {&m.points, &m.small_only_points, &m.special_points}) {
            for (const auto& p : *list) {
                INFO(p[0] << " " << p[1] << " " << p[2]);
                CHECK_FALSE(in(stage, p));
            }
        }
        if (m.start) CHECK_FALSE(in(stage, *m.start));
        if (m.start2) CHECK_FALSE(in(stage, *m.start2));
        // Plenty left to spawn at: 558 and 18.
        CHECK(m.points.size() >= (stage == 500 ? 500u : 18u));
    }
    CHECK(maps[500] == 1);
    CHECK(maps[6] == 1);
}

TEST_CASE("map pack 2: the estate's hall alone, and the whole of the sewers", "[map_packs]") {
    const auto content = Shipped();
    const json pictures = json::parse(test::ReadText(test::ConfigDir() / "map_pictures.json"));
    for (const Yard& map : kNightmares) {
        INFO(map.id);
        const MapDef* m = content->FindMapByStage(map.key);
        REQUIRE(m != nullptr);
        CHECK(content->FindMap(map.id) == m);
        CHECK(m->LoadedStage() == map.loads);
        CHECK(m->pack == 2);
        CHECK(m->rotation);
        CHECK_FALSE(m->boss);
        REQUIRE(m->start);
        REQUIRE(m->start2);
        CHECK(m->points.size() >= 20);
        CHECK(m->chests.size() >= 6);
        CHECK(m->max_alive <= static_cast<int>(m->points.size()));
        CHECK(pictures["pictures"].contains(std::to_string(map.key)));
        // The anchor monster fights there, online too since 2026-12-23 (desk new-enemies-online; his grab online is the game's
        // own, the partner's rescue).
        const auto anchor = std::find_if(m->roster.begin(), m->roster.end(), [](const auto& r) { return r.unit_class == "uEm27"; });
        REQUIRE(anchor != m->roster.end());
        CHECK_FALSE(anchor->offline);
    }
    // The hall: both floors, none of the rest of the house; the house itself is still there as before.
    const MapDef& hall = *content->FindMapByStage(716);
    REQUIRE(hall.area);
    CHECK(hall.area->Holds((*hall.start)[0], (*hall.start)[1], (*hall.start)[2], YardWatch::kMargin));
    // The edge lies past its shut doors (the east one stops a player at x 1282, the front gate stands at z 2499): nobody who
    // is still in the hall is counted out of it.
    for (const auto& [x, z] : {std::pair{1290.0, 640.0}, {-1290.0, 440.0}, {0.0, 2500.0}, {-89.0, 2330.0}, {1290.0, -100.0}}) {
        INFO(x << " " << z);
        CHECK(hall.area->Holds(x, 0.0, z, 100.0));
    }
    int upstairs = 0;
    for (const auto& p : hall.points) {
        CHECK(hall.area->Holds(p[0], p[1], p[2], 120.0));
        // Not on the balcony a shut door closes off (its walk mesh touches nothing).
        CHECK_FALSE((p[0] > 968.0 && p[2] < 245.0 && p[1] > 400.0));
        if (p[1] > 400.0) ++upstairs;
    }
    CHECK(upstairs >= 6);
    CHECK(upstairs <= static_cast<int>(hall.points.size()) - 6);
    REQUIRE(content->FindMapByStage(700) != nullptr);
    CHECK_FALSE(content->FindMapByStage(700)->area);
    // The sewers: the whole stage, so no edge to leave; on its floor, never the alcove behind the shut gate; the spiked presses
    // that rest on the floor are out.
    const MapDef& sewers = *content->FindMapByStage(705);
    CHECK_FALSE(sewers.area);
    for (const auto& p : sewers.points) {
        CHECK(p[1] < 110.0);
        CHECK_FALSE((p[0] > -230.0 && p[0] < 230.0 && p[2] > -1980.0 && p[2] < -1490.0));
    }
    CHECK(sewers.hide_models == std::vector<std::string>{"om021d_IDo00"});
}

TEST_CASE("map pack 3: two villages on the marsh, the refinery and the dock of the oil field", "[map_packs][marsh]") {
    const auto content = Shipped();
    const json pictures = json::parse(test::ReadText(test::ConfigDir() / "map_pictures.json"));
    for (const Yard& map : kMarsh) {
        INFO(map.id);
        const MapDef* m = content->FindMapByStage(map.key);
        REQUIRE(m != nullptr);
        CHECK(content->FindMap(map.id) == m);
        CHECK(m->LoadedStage() == map.loads);
        CHECK(m->pack == 3);
        CHECK(m->rotation);
        CHECK_FALSE(m->boss);
        REQUIRE(m->start);
        REQUIRE(m->start2);
        CHECK(m->points.size() >= 20);
        CHECK(m->special_points.size() == m->points.size());  // one floor each, which the big ones walk too
        CHECK(m->chests.size() == 8);
        CHECK(m->max_alive == (map.key == 207 ? 9 : 12));  // the Refinery's walkways are narrow ("pq-crowd")
        CHECK(pictures["pictures"].contains(std::to_string(map.key)));
        // Whatever stands there can be reached: nobody inside a shut shed, under the decks, on a hut's roof.
        for (const auto* list : {&m->points, &m->chests}) {
            for (const auto& p : *list) {
                INFO(p[0] << " " << p[1] << " " << p[2]);
                CHECK(p[1] > 0.0);
                if (m->area) CHECK(m->area->Holds(p[0], p[1], p[2], 400.0));
                if (map.key == 213) CHECK(p[1] < 450.0);
                if (map.key == 209) {
                    CHECK_FALSE((p[0] > 11050.0 && p[0] < 11450.0 && p[2] > 1600.0));                     // behind the north door
                    CHECK_FALSE((p[0] > 7350.0 && p[0] < 7800.0 && p[2] < -2590.0));                      // behind the south one
                    CHECK_FALSE((p[0] > 8450.0 && p[0] < 8850.0 && p[2] > -2450.0 && p[2] < -1850.0));  // and the third
                }
            }
        }
    }
    // The villages are water all round, so they need an edge: each inside its own, neither in the other's.
    const MapDef& stilt = *content->FindMapByStage(212);
    const MapDef& palisade = *content->FindMapByStage(213);
    REQUIRE(stilt.area);
    REQUIRE(palisade.area);
    CHECK_FALSE(stilt.area->Holds((*palisade.start)[0], (*palisade.start)[1], (*palisade.start)[2]));
    CHECK_FALSE(palisade.area->Holds((*stilt.start)[0], (*stilt.start)[1], (*stilt.start)[2]));
    CHECK_FALSE(content->FindMapByStage(207)->area);
    CHECK_FALSE(content->FindMapByStage(209)->area);
    // The Dock: its gate is out of the way ("gate": open from the start), fights on both sides of it, dogs about.
    const MapDef& dock = *content->FindMapByStage(209);
    CHECK(dock.hide_models == std::vector<std::string>{"OM101F_IDo00_U002"});
    CHECK(std::any_of(dock.points.begin(), dock.points.end(), [](const auto& p) { return p[0] < 7800.0 && p[2] > -900.0; }));
    CHECK(std::any_of(dock.points.begin(), dock.points.end(), [](const auto& p) { return p[0] < 7800.0 && p[2] < -1100.0; }));
    CHECK(std::any_of(dock.roster.begin(), dock.roster.end(), [](const MapEnemy& r) { return r.unit_class == "uEm30" && r.ground && r.max_alive == 2; }));
    // Night on the oil field, fog on the marsh ("look": split).
    for (const auto& look : content->economy().map_looks.looks) {
        const auto has = [&](int key) { return std::find(look.maps.begin(), look.maps.end(), key) != look.maps.end(); };
        INFO(look.id);
        CHECK(has(207) == (look.id == "night"));
        CHECK(has(209) == (look.id == "night"));
        CHECK(has(212) == (look.id == "fog"));
        CHECK(has(213) == (look.id == "fog"));
    }
}

TEST_CASE("the Stilt Village: a share of its villagers come up out of the water, and nobody else does", "[map_packs][marsh][water]") {
    const auto content = Shipped();
    for (const MapDef& m : content->maps()) CHECK(m.water.has_value() == (m.stage == 212));
    MapDef village = *content->FindMapByStage(212);
    const MapDef::Water water = *village.water;
    CHECK(water.classes == std::vector<std::string>{"uEm12"});
    CHECK(water.attribute == 8);
    CHECK(water.points.size() == 12);
    const auto wet = [&](const std::array<double, 3>& p) { return std::find(water.points.begin(), water.points.end(), p) != water.points.end(); };
    for (const auto& p : water.points) {
        CHECK(p[1] == -100.0);
        CHECK(std::find(village.points.begin(), village.points.end(), p) == village.points.end());
    }
    // A dog on this roster, to see it never gets in (the user: "but no dogs down!"), beside the map's own specials.
    MapEnemy dog;
    dog.unit_class = "uEm30";
    dog.weight = 60.0;
    dog.ground = true;
    village.roster.push_back(dog);
    const std::vector<PlayerSpot> players = {{0, *village.start}, {1, {-28400.0, 200.0, -38300.0}}};  // the second by the middle pool
    int up = 0, villagers = 0, others = 0;
    std::set<std::array<double, 3>> used;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        Director d(village, 40, 1, seed);
        double now = 0.0;
        std::array<double, 3> last{};
        while (d.dead() < 40 && now < 400.0) {
            now += 1.0;
            for (const SpawnRequest& r : d.Tick(now, players)) {
                const std::string id = "u" + std::to_string(r.ticket);
                d.Spawned(r.ticket, id);
                int attribute = 0;
                for (const auto& [name, value] : r.fields) {
                    if (name == "attribute") attribute = static_cast<int>(value);
                }
                if (r.unit_class == "uEm12") {
                    ++villagers;
                } else {
                    ++others;
                    CHECK_FALSE(wet(r.pos));
                }
                CHECK(((attribute & 8) != 0) == wet(r.pos));  // crouched under the water there, and only there
                if (wet(r.pos)) {
                    ++up;
                    CHECK(r.pos != last);  // not two out of one spot in a row
                    last = r.pos;
                    used.insert(r.pos);
                    for (const PlayerSpot& p : players) CHECK(std::hypot(r.pos[0] - p.pos[0], r.pos[1] - p.pos[1], r.pos[2] - p.pos[2]) >= village.min_player_distance);
                }
                d.Died(id);
            }
        }
        CHECK(d.dead() == 40);
    }
    CHECK(others > 100);
    CHECK(up > villagers / 4);
    CHECK(up < villagers / 2);
    CHECK(used.size() >= 6);
    // The same arena without the water: the same enemies in the same order, the water's dice their own.
    MapDef dry = village;
    dry.water.reset();
    const auto order = [&](const MapDef& map) {
        std::vector<std::string> out;
        Director d(map, 40, 1, 7);
        for (double now = 1.0; d.dead() < 40 && now < 400.0; now += 1.0) {
            for (const SpawnRequest& r : d.Tick(now, players)) {
                const std::string id = "u" + std::to_string(r.ticket);
                out.push_back(r.unit_class);
                d.Spawned(r.ticket, id);
                d.Died(id);
            }
        }
        return out;
    };
    CHECK(order(village).size() == 40);
    CHECK(order(village) == order(dry));
}

TEST_CASE("the Stilt Village: when two never got out of the water, the rest of the arena comes on foot", "[map_packs][marsh][water]") {
    const auto content = Shipped();
    MapDef village = *content->FindMapByStage(212);
    village.water->share = 1.0;
    const std::vector<PlayerSpot> players = {{0, *village.start}};
    Director d(village, 60, 1, 3);
    double now = 0.0;
    int wetAfter = 0, moved = 0;
    while (d.dead() < 60 && now < 600.0) {
        now += 1.0;
        for (const SpawnRequest& r : d.Tick(now, players)) {
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            if (r.pos[1] < -50.0) {
                if (moved < 2) {
                    // The stuck rescue's move: onto a point of the map, never back into the water.
                    const auto to = d.Relocate(id, players[0].pos, {}, true);
                    REQUIRE(to);
                    CHECK((*to)[1] > 0.0);
                    ++moved;
                } else {
                    ++wetAfter;
                }
            }
            d.Died(id);
        }
    }
    CHECK(d.dead() == 60);
    CHECK(moved == 2);
    CHECK(wetAfter <= village.max_alive);  // those asked for in the same breath as the second one
    // One whose unit was gone (Director::RetireMissing) counts as well.
    Director gone(village, 60, 1, 3);
    int vanished = 0, after = 0;
    for (now = 1.0; gone.dead() < 60 && now < 600.0; now += 1.0) {
        for (const SpawnRequest& r : gone.Tick(now, players)) {
            const std::string id = "u" + std::to_string(r.ticket);
            gone.Spawned(r.ticket, id);
            if (r.pos[1] < -50.0 && vanished < 2) {
                CHECK(gone.RetireMissing(id));
                ++vanished;
                continue;
            }
            if (r.pos[1] < -50.0) ++after;
            gone.Died(id);
        }
    }
    CHECK(gone.dead() == 60);
    CHECK(after <= village.max_alive);
    // One refused by the game counts as well.
    Director refused(village, 60, 1, 3);
    int tries = 0;
    for (now = 1.0; now < 60.0; now += 1.0) {
        for (const SpawnRequest& r : refused.Tick(now, players)) {
            if (r.pos[1] < -50.0) ++tries;
            refused.SpawnFailed(r.ticket);
        }
    }
    CHECK(tries >= 2);
    CHECK(tries <= village.max_alive);
}

TEST_CASE("the Stilt Village: one still down in its water is known, until it climbed out or was moved", "[map_packs][marsh][water]") {
    const auto content = Shipped();
    MapDef village = *content->FindMapByStage(212);
    village.water->share = 1.0;
    const std::vector<PlayerSpot> players = {{0, *village.start}};
    Director d(village, 60, 1, 3);
    std::string wet, dry;
    for (double now = 1.0; now < 60.0 && (wet.empty() || dry.empty()); now += 1.0) {
        for (const SpawnRequest& r : d.Tick(now, players)) {
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            (r.pos[1] < -50.0 ? wet : dry) = id;
            if (!wet.empty() && !dry.empty()) break;
        }
        if (dry.empty() && !wet.empty()) d.Died("u1");  // room for the next ones: a special comes on foot
    }
    REQUIRE_FALSE(wet.empty());
    CHECK(d.InWater(wet, -100.0));
    CHECK_FALSE(d.InWater(wet, 200.0));  // up on the deck
    if (!dry.empty()) CHECK_FALSE(d.InWater(dry, -100.0));  // one who fell in from a hut: not this rule's
    CHECK_FALSE(d.InWater("nobody", -100.0));
    REQUIRE(d.Relocate(wet, players[0].pos, {}, true));
    CHECK_FALSE(d.InWater(wet, -100.0));
    // The map editor's CLEAR takes the water's places off with the map's.
    MapEdit edit;
    edit.added = {{-29400.0, 300.0, -37600.0}};
    CHECK(ApplyMapEdit(village, edit).water);
    edit.clear = true;
    CHECK_FALSE(ApplyMapEdit(village, edit).water);
    // Who steps into a pool is still in the village.
    for (const auto& p : village.water->points) CHECK(village.area->Holds(p[0], p[1] - 10.0, p[2], 100.0));
}

TEST_CASE("the Oil Refinery: nine at once, with two players and Ascension's Crowded too", "[map_packs][marsh][run]") {
    const auto content = Shipped();
    for (const MapDef& m : content->maps()) CHECK(m.narrow == (m.stage == 207));
    const auto most = [&](int stage, bool two) {
        test::Harness h(content);
        h.rc.SetMapStage(stage);
        REQUIRE(h.rc.StartRun("chris", 9).ok());
        if (two) REQUIRE(h.rc.AddSeat("sheva", "").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.director() != nullptr);
        return h.rc.director()->map().max_alive;
    };
    CHECK(most(207, false) == 9);
    CHECK(most(207, true) == 9);
    CHECK(most(209, false) == 12);
    CHECK(most(209, true) > 12);  // everywhere else two players bring more at once
}

TEST_CASE("the content refuses water that can not work", "[map_packs][marsh][content]") {
    const auto with = [](const std::function<void(json& water)>& edit) { return ErrorsWith([&](json& m) { edit(m["water"]); }, "stilt_village"); };
    CHECK(with([](json&) {}).empty());
    CHECK(Mentions(with([](json& w) { w["points"] = json::array(); }), "at least one point"));
    CHECK(Mentions(with([](json& w) { w["points"][0] = {0, -100, 0}; }), "inside the map's area"));
    CHECK(Mentions(with([](json& w) { w["points"][0] = {0, 0}; }), "must be [x, y, z]"));
    CHECK(Mentions(with([](json& w) { w["classes"] = {"uEm24"}; }), "neither special nor ground"));  // the giant
    CHECK(Mentions(with([](json& w) { w["classes"] = {"uEm30"}; }), "neither special nor ground"));  // not on its roster
    CHECK(Mentions(with([](json& w) { w["classes"] = json::array(); }), "at least one class"));
    CHECK(Mentions(with([](json& w) { w["share"] = 0; }), "share"));
    CHECK(Mentions(with([](json& w) { w["share"] = 1.5; }), "share"));
    CHECK(Mentions(with([](json& w) { w["depth"] = 3; }), "depth"));
}

TEST_CASE("a campaign stage's own story ally is refused in a match, the mod's partners are not", "[map_packs][marsh][guests]") {
    namespace addr = re5::addr;
    for (const std::uintptr_t from : {0x0074170Eu, 0x00741F43u, 0x0074455Fu, 0x007452B4u}) CHECK(rmre5::StoryGuestCall(addr::kStoryGuestCalls, from));
    CHECK_FALSE(rmre5::StoryGuestCall(addr::kStoryGuestCalls, 0x007452AFu));  // the call itself is no return address
    CHECK_FALSE(rmre5::StoryGuestCall(addr::kStoryGuestCalls, 0x60001000u));  // out of the mod's own module
    CHECK_FALSE(rmre5::StoryGuestCall({}, 0x007452B4u));
}

TEST_CASE("the anchor monster's grab: presses in time free the player for about half their health", "[map_packs][anchor_grab]") {
    const auto content = Shipped();  // kept: the reference below is into it
    const auto& cfg = content->economy().anchor_grab;
    CHECK(cfg.enabled);
    CHECK(cfg.hurt == Catch::Approx(0.5));
    CHECK(cfg.presses >= 8);
    CHECK(cfg.presses <= 15);  // about 2.5 s at the hardest

    GrabMash mash(3);
    mash.Look(true);  // down since before the grab: no press
    CHECK(mash.Had() == 0);
    mash.Look(true);
    CHECK(mash.Had() == 0);
    mash.Look(false);
    mash.Look(true);
    CHECK(mash.Had() == 1);
    for (int i = 0; i < 50; ++i) mash.Look(true);  // held: still one
    CHECK(mash.Had() == 1);
    CHECK(mash.Share() == Catch::Approx(1.0 / 3.0));
    CHECK_FALSE(mash.Free());
    for (int i = 0; i < 5; ++i) {
        mash.Look(false);
        mash.Look(true);
    }
    CHECK(mash.Free());
    GrabMash paused(3);
    paused.Look(false);
    paused.Rest();     // the game paused
    paused.Look(true);  // the A that closed the pause menu, still down: no press
    CHECK(paused.Had() == 0);
    paused.Look(false);
    paused.Look(true);
    CHECK(paused.Had() == 1);
    CHECK(mash.Had() == 3);
    CHECK(mash.Share() == Catch::Approx(1.0));
    CHECK_FALSE(GrabMash(0).Free());  // never free for nothing

    // Never under the game's dying line: RE5 counts a player at exactly 1 health with no bleed-out under way as dead, and its
    // escape then ends in die_common (Discord "Anchor Enemy No Escape", 2026-12-17: 294 -> 1 on the mash, dead 0.8 s later).
    const int least = re5::off::kPlayerDownAtHp;
    REQUIRE(least > 1);
    CHECK(GrabMash::HealthAfter(1000, 1000, 0.5, least) == 500);
    CHECK(GrabMash::HealthAfter(700, 1000, 0.5, least) == 200);
    CHECK(GrabMash::HealthAfter(294, 1000, 0.5, least) == least);  // the report's: 294 and half of 1000 off
    CHECK(GrabMash::HealthAfter(400, 1000, 0.5, least) == least);
    CHECK(GrabMash::HealthAfter(1, 1000, 0.5, least) == 1);  // already down: their own
    CHECK(GrabMash::HealthAfter(1000, 1000, 0.0, least) == 1000);
    for (int hp = least; hp <= 1000; ++hp) {
        INFO("health " << hp);
        REQUIRE(GrabMash::HealthAfter(hp, 1000, 0.5, least) >= least);  // a standing player stays standing
    }

    ContentSources src = ReadContentSources(test::ConfigDir());
    const json shipped = json::parse(src.economy);
    const auto errors = [&](const char* key, json value) {
        json eco = shipped;
        eco["anchor_grab"][key] = std::move(value);
        src.economy = eco.dump();
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors("presses", 12).empty());
    CHECK(Mentions(errors("presses", 0), "presses"));
    CHECK(Mentions(errors("presses", 41), "presses"));
    CHECK(Mentions(errors("hurt", 1.5), "hurt"));
    CHECK(Mentions(errors("hurts", 0.5), "hurts"));
    // Without its block the game's own grab is left alone.
    json none = shipped;
    none.erase("anchor_grab");
    src.economy = none.dump();
    const ContentLoadResult off = Content::LoadFromStrings(src);
    REQUIRE(off.ok());
    CHECK_FALSE(off.content->economy().anchor_grab.enabled);
}

TEST_CASE("the content refuses a yard that can not work", "[map_packs][content]") {
    CHECK(ErrorsWith([](json&) {}).empty());
    CHECK(Mentions(ErrorsWith([](json& y) { y["loads"] = 603; }), "same chapter"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["loads"] = 715; }), "same chapter"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["stage"] = 735; }), "under its number 30"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["special_points"] = {{99999, 300, -4000}}; }), "must be inside it"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["area"] = {0, 0, 0, -1, 1, 1}; }), "'area' must be"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["points"][0] = {99999, 300, -4000}; }), "must be inside it"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["start"] = {99999, 300, -4000}; }), "needs its start inside it"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["home_of"] = "uEm99"; }), "must be a class of its roster"));
    CHECK(Mentions(ErrorsWith([](json& y) { y["home_of"] = "uEm10"; }), "champions.classes does not list"));
}

TEST_CASE("no map comes twice on a run's map until every other has come", "[map_packs][routes]") {
    const auto content = test::Load(ManyMaps(30));
    const std::vector<int> pool = Pool(*content);
    RunMapPlan plan;
    plan.layers = 8;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*content, rng, pool, 100, plan);
        std::size_t nodes = 0;
        for (const auto& layer : map.layers) nodes += layer.size();
        REQUIRE(nodes <= pool.size());
        for (const auto& [key, times] : Uses(map)) {
            INFO("seed " << seed << " map " << key);
            CHECK(times == 1);  // the first arena too
        }
    }
    // Fewer maps than nodes: round after round, never one a third time before the rest have come twice (a node may have to
    // take one early, when every other would stand beside it or before it).
    const auto few = test::Load(ManyMaps(9));
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*few, rng, Pool(*few), 100, plan);
        const auto uses = Uses(map);
        CHECK(uses.size() == 9);
        for (const auto& [key, times] : uses) {
            INFO("seed " << seed << " map " << key);
            CHECK(times <= 4);
        }
    }
}

TEST_CASE("the maps never fought on come first, one a layer, and a run can pass by each; the last run's come last", "[map_packs][routes]") {
    const auto content = test::Load(ManyMaps(40));
    const std::vector<int> pool = Pool(*content);
    RunMapPlan plan;
    plan.layers = 8;
    plan.fresh = {130, 131, 132, 133};
    plan.last = {101, 102, 103, 104, 105, 106, 107, 108};
    std::set<std::vector<int>> orders;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        INFO("seed " << seed);
        Rng rng = Rng::Derive(seed, streams::kRoute);
        const RunMap map = GenerateRunMap(*content, rng, pool, 100, plan);
        const auto uses = Uses(map);
        for (const int key : plan.fresh) CHECK(uses.count(key) == 1);
        for (const int key : plan.last) CHECK(uses.count(key) == 0);  // 40 maps leave room to keep them all out
        // Arenas 2 to 5 each offer one of them, each reached from the one before.
        std::vector<int> order;
        int at = 0;
        for (std::size_t l = 1; l < map.layers.size(); ++l) {
            int here = 0, node = -1;
            for (std::size_t n = 0; n < map.layers[l].size(); ++n) {
                if (plan.fresh.count(map.layers[l][n].map_key) == 0) continue;
                ++here;
                node = static_cast<int>(n);
                order.push_back(map.layers[l][n].map_key);
            }
            CHECK(here == (l <= plan.fresh.size() ? 1 : 0));
            if (here == 1) {
                const auto& next = map.layers[l - 1][static_cast<std::size_t>(at)].next;
                CHECK(std::find(next.begin(), next.end(), node) != next.end());
                at = node;
            }
        }
        orders.insert(order);
    }
    CHECK(orders.size() > 1);  // in a random order
    // The first arena, when nothing else named it.
    Rng rng = Rng::Derive(9, streams::kRoute);
    CHECK(plan.fresh.count(GenerateRunMap(*content, rng, pool, -1, plan).layers[0][0].map_key) == 1);
    // A pool of the last run's maps alone still fills the map.
    RunMapPlan only;
    only.layers = 4;
    only.last = {101, 102, 103, 104};
    const RunMap same = GenerateRunMap(*content, rng, {101, 102, 103, 104}, -1, only);
    for (const auto& layer : same.layers) {
        for (const RunMapNode& n : layer) CHECK(only.last.count(n.map_key) == 1);
    }
}

TEST_CASE("a \"?\" stop never hides a new map", "[map_packs][stops]") {
    const auto content = Shipped();
    REQUIRE(content->stops().enabled);
    std::set<int> fresh;
    for (const Yard& map : Packs()) fresh.insert(map.key);
    const std::vector<int> pool = Pool(*content);
    int stops = 0;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        test::Harness h(content);
        h.rc.SetArenaPool(pool, pool[seed % pool.size()]);
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        for (const auto& layer : h.rc.state().run_map.layers) {
            for (const RunMapNode& n : layer) {
                if (!n.stop) continue;
                ++stops;
                CHECK(fresh.count(n.map_key) == 0);
            }
        }
    }
    CHECK(stops > 50);  // still about as many
}

TEST_CASE("the shipped maps: a run's map repeats none, and the new ones are on the first run's", "[map_packs][routes]") {
    const auto content = Shipped();
    const std::vector<int> pool = Pool(*content);
    for (const auto& length : content->economy().ladder.lengths) {
        for (std::uint64_t seed = 1; seed <= 100; ++seed) {
            Profile p;
            for (const auto& l : content->economy().ladder.lengths) {
                p.stats.bosses_beaten.insert(l.id + ":easy");
                p.stats.bosses_beaten.insert(l.id + ":hard");
            }
            test::Harness h(content, p);
            h.rc.SetArenaPool(pool, -1);
            REQUIRE(h.rc.StartRun("chris", seed, "", length.id).ok());
            const auto uses = Uses(h.rc.state().run_map);
            int twice = 0;
            for (const auto& [key, times] : uses) {
                const MapDef* m = content->FindMapByStage(key);
                REQUIRE(m != nullptr);
                if (!m->boss && times > 1) ++twice;
            }
            CHECK(twice == 0);
            int news = 0;
            for (const Yard& map : Packs()) news += uses.count(map.key) != 0 ? 1 : 0;
            // One on each step, as far as they go; a boss's arena has none.
            int steps = 0;
            for (const auto& layer : h.rc.state().run_map.layers) {
                const bool boss = std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) {
                    const MapDef* m = content->FindMapByStage(n.map_key);
                    return m != nullptr && m->boss.has_value();
                });
                if (!boss) ++steps;
            }
            CHECK(steps >= 3);
            CHECK(news == std::min(kNewMaps, steps));
        }
    }
}

TEST_CASE("an endless run's new arenas are the ones its map has not had", "[map_packs][routes][endless]") {
    const auto content = test::Load(ManyMaps(30));
    const std::vector<int> pool = Pool(*content);
    for (std::uint64_t seed = 0; seed < 60; ++seed) {
        INFO("seed " << seed);
        Rng first = Rng::Derive(seed, "a"), again = Rng::Derive(seed, "b");
        RunMapPlan plan;
        plan.layers = 4;
        RunMap map = GenerateRunMap(*content, first, pool, 100, plan);
        const auto soFar = Uses(map);
        plan.layers = 8;
        plan.kept = &map.layers;
        const RunMap grown = GenerateRunMap(*content, again, pool, 100, plan);
        REQUIRE(grown.layers.size() == 8);
        for (std::size_t l = 1; l < 4; ++l) {
            for (std::size_t n = 0; n < grown.layers[l].size(); ++n) CHECK(grown.layers[l][n].map_key == map.layers[l][n].map_key);
        }
        for (std::size_t l = 4; l < 8; ++l) {
            for (const RunMapNode& n : grown.layers[l]) CHECK(soFar.count(n.map_key) == 0);
        }
    }
}

TEST_CASE("a run notes the maps it is fought on; a new one keeps its NEW until the first win there", "[map_packs][routes]") {
    const auto content = test::Load(ManyMaps(20, 18));  // m18 and m19 came with a pack
    Capabilities caps = Capabilities::All();
    caps.Remove(cap::kDirector);  // kills told by the test
    test::Harness h(content, {}, caps);
    h.rc.SetArenaPool(Pool(*content), 100);
    CHECK_FALSE(h.rc.MapIsNew(100));
    CHECK(h.rc.MapIsNew(118));
    CHECK(h.rc.MapIsNew(119));
    CHECK_FALSE(h.rc.MapIsNew(-1));
    CHECK_FALSE(h.rc.MapIsNew(999));
    CHECK(h.rc.FirstInLine(Pool(*content)) == std::vector<int>{118, 119});
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    // Both are on its map, at the front of the line.
    CHECK(Uses(h.rc.state().run_map).count(118) == 1);
    CHECK(Uses(h.rc.state().run_map).count(119) == 1);
    h.rc.SetMapStage(118);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.profile().stats.maps_fought == StringSet{"m18"});
    CHECK(h.rc.profile().stats.last_run_maps == std::vector<std::string>{"m18"});
    CHECK(h.rc.MapIsNew(118));  // fought, not won: the tag stays, its place at the front is gone
    CHECK(h.rc.FirstInLine(Pool(*content)) == std::vector<int>{119});
    test::KillN(h.rc, h.rc.RemainingEnemies(), 1.0);
    REQUIRE(h.rc.CompleteArena(50.0).ok());
    CHECK(h.rc.profile().stats.maps_won == StringSet{"m18"});
    CHECK_FALSE(h.rc.MapIsNew(118));
    // The profile file keeps all three.
    const auto parsed = ParseProfile(SerializeProfile(h.rc.profile()));
    REQUIRE(parsed.ok());
    CHECK(parsed->profile.stats.maps_fought == h.rc.profile().stats.maps_fought);
    CHECK(parsed->profile.stats.maps_won == h.rc.profile().stats.maps_won);
    CHECK(parsed->profile.stats.last_run_maps == h.rc.profile().stats.last_run_maps);
    // The next run's first arena starts its list over, and its map has none of the last run's.
    REQUIRE(h.rc.AbandonRun(60.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    h.rc.NoteMapFought(119, false);
    CHECK(h.rc.profile().stats.last_run_maps == std::vector<std::string>{"m18", "m19"});
    const auto line = h.rc.FirstInLine(Pool(*content));
    CHECK(line.size() == 18);
    CHECK(std::find(line.begin(), line.end(), 118) == line.end());
    h.rc.SetArenaPool(Pool(*content), 100);
    REQUIRE(h.rc.StartRun("alpha", 4).ok());
    CHECK(Uses(h.rc.state().run_map).count(118) == 0);
    CHECK(Uses(h.rc.state().run_map).count(119) == 0);
    h.rc.SetMapStage(100);
    REQUIRE(h.rc.BeginArena(100.0).ok());
    CHECK(h.rc.profile().stats.last_run_maps == std::vector<std::string>{"m0"});
    // Every map the last run's: all of them, rather than none.
    CHECK(h.rc.FirstInLine({100}) == std::vector<int>{100});
}

TEST_CASE("an arena ended early is no win on its map", "[map_packs][routes]") {
    const auto content = test::Load(ManyMaps(20, 18));
    test::Harness h(content);
    h.rc.SetArenaPool(Pool(*content), 118);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    h.rc.SetMapStage(118);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.CompleteArena(50.0, ArenaEnd::Cut).ok());
    CHECK(h.rc.profile().stats.maps_fought.count("m18") == 1);
    CHECK(h.rc.MapIsNew(118));
}

TEST_CASE("THE BUTCHER is at home at the Floodlight Yard, and can still turn up elsewhere", "[map_packs][champions]") {
    const auto content = Shipped();
    const auto& ch = content->economy().champions;
    const MapDef* yard = content->FindMap("de_floodlight_yard");
    REQUIRE(yard != nullptr);
    const auto* home = ch.Home(*yard);
    REQUIRE(home != nullptr);
    CHECK(home->unit_class == "uEm20");
    CHECK(ch.For(*yard) == home);  // its roster holds others too
    CHECK(ch.RouteChance(true) > ch.RouteChance(false));
    // THE HANGMAN's is The Sewers (the workshop's "p-home").
    const MapDef* sewers = content->FindMap("lin_sewers");
    REQUIRE(sewers != nullptr);
    REQUIRE(ch.Home(*sewers) != nullptr);
    CHECK(ch.Home(*sewers)->unit_class == "uEm27");
    // Map pack 3's three (the Map Pack 3 workshop): THE GIANT, THE WOODSMAN and THE BRUTE; the Stilt Village is nobody's.
    const std::map<std::string, std::string> marsh = {{"palisade_village", "uEm24"}, {"oil_refinery", "uEm22"}, {"oil_dock", "uEm13"}};
    for (const MapDef& m : content->maps()) {
        if (const auto his = marsh.find(m.id); his != marsh.end()) {
            INFO(m.id);
            REQUIRE(ch.Home(m) != nullptr);
            CHECK(ch.Home(m)->unit_class == his->second);
        } else if (&m != yard && &m != sewers) {
            CHECK(ch.Home(m) == nullptr);
        }
    }
    const std::vector<int> pool = Pool(*content);
    test::Harness h(content);
    int forks = 0, his = 0, otherForks = 0, others = 0, elsewhere = 0;
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        h.rc.SetArenaPool(pool, pool[seed % pool.size()]);
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        for (std::size_t l = static_cast<std::size_t>(ch.route_from_arena) - 1; l < h.rc.state().run_map.layers.size(); ++l) {
            const auto& layer = h.rc.state().run_map.layers[l];
            const auto& before = h.rc.state().run_map.layers[l - 1];
            if (layer.size() < 2 || std::any_of(before.begin(), before.end(), [](const RunMapNode& n) { return n.champion; })) continue;
            if (std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) { return content->FindMapByStage(n.map_key)->boss.has_value(); })) continue;
            const bool holds = std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) { return n.map_key == yard->stage; });
            ++(holds ? forks : otherForks);
            for (const RunMapNode& n : layer) {
                if (!n.champion) continue;
                const MapDef* m = content->FindMapByStage(n.map_key);
                if (holds) {
                    CHECK(n.map_key == yard->stage);  // where he lives, not the other road
                    ++his;
                } else {
                    ++others;
                    if (ch.For(*m)->unit_class == "uEm20") ++elsewhere;
                }
            }
        }
        REQUIRE(h.rc.AbandonRun(0.0).ok());
        REQUIRE(h.rc.EndRun().ok());
    }
    INFO(his << " of " << forks << " forks with the yard, " << others << " of " << otherForks << " without; his elsewhere " << elsewhere);
    REQUIRE(forks > 50);
    CHECK(his * otherForks > others * forks);  // more often there
    CHECK(elsewhere > 0);
}

TEST_CASE("a song set for a map plays there in place of the turns, and nowhere else", "[map_packs][music]") {
    using namespace rm::music;
    const Catalog c = ParseCatalog(json::parse(R"({"albums": [
      {"id": "a", "tracks": [{"id": "fight", "plays": ["battle"]}, {"id": "boss", "plays": ["boss"]}, {"id": "yard", "plays": ["map:de_gorge"]},
                             {"id": "two", "plays": ["map:de_gorge", "map:de_burning_yard", "battle"]}]},
      {"id": "b", "tracks": [{"id": "any"}, {"id": "gorge", "plays": ["map:de_gorge"]}]}]})"));
    REQUIRE(c.Find("a") != nullptr);
    CHECK(c.Find("a")->FindTrack("yard")->maps == std::vector<std::string>{"de_gorge"});
    CHECK_FALSE(c.Find("a")->FindTrack("yard")->Unmarked());
    const rm::StringSet owned = {"a", "b"};
    const Selection on = {kThemeTile, "a", "b"};
    // Elsewhere: the turns, the yard's own songs out of them.
    for (const char* map : {"", "town"}) {
        const PlacePools p = PoolsForSelection(on, c, owned, {}, map);
        CHECK(GroupKeys(p.arena) == std::vector<std::string>{"album:a/fight", "album:a/two", "album:b/any"});
    }
    // There: its own alone, at a boss too.
    PlacePools p = PoolsForSelection(on, c, owned, {}, "de_gorge");
    CHECK(p.arena == std::vector<SongGroup>{{"a", {"album:a/yard", "album:a/two"}}, {"b", {"album:b/gorge"}}});
    CHECK(p.boss == p.arena);
    CHECK(GroupKeys(PoolsForSelection(on, c, owned, {}, "de_burning_yard").arena) == std::vector<std::string>{"album:a/two"});
    // An album with nothing for the battles: never its map's song in the turns.
    const Catalog few = ParseCatalog(json::parse(R"({"albums": [{"id": "c", "tracks": [{"id": "gorge", "plays": ["map:de_gorge"]}, {"id": "shop", "plays": ["shop"]}]}]})"));
    CHECK(GroupKeys(PoolsForSelection({"c"}, few, {"c"}, {}, "town").arena) == std::vector<std::string>{"album:c/shop"});
    CHECK(GroupKeys(PoolsForSelection({"c"}, few, {"c"}, {}, "de_gorge").arena) == std::vector<std::string>{"album:c/gorge"});
    // Only of the albums the player has on.
    p = PoolsForSelection({kThemeTile}, c, owned, {}, "de_gorge");
    CHECK(p.arena == std::vector<SongGroup>{{kThemeTile, {}}});
}

TEST_CASE("the yards online: each its own key, both loading their stage, the gate by the key the setup was given", "[map_packs][online][host_early_gate]") {
    const auto content = Shipped();
    om::RegisterCampaignAreas(*content);
    const auto pool = om::RoutePool(*content, true, true);
    std::set<int> codes;
    for (const Yard& yard : Packs()) {
        INFO(yard.id);
        CHECK(codes.insert(om::WireCode(yard.key)).second);
        CHECK(om::IsCampaign(yard.key));
        CHECK(om::FromWire(om::WireCode(yard.key)) == yard.key);
        CHECK(om::LoadedStage(yard.key) == yard.loads);
        CHECK(om::NativeStage(yard.key) == yard.loads);
        CHECK(om::NativeRow(yard.key) == om::kCampaignCarrierRow);
        CHECK(om::FromName(content->FindMapByStage(yard.key)->name) == yard.key);
        CHECK(std::find(pool.begin(), pool.end(), yard.key) != pool.end());
    }
    CHECK(om::WireCode(716) != om::WireCode(700));  // the hall is not the house
    CHECK(om::LoadedStage(505) == 505);
    CHECK(om::NativeStage(505) == 505);
    using rmre5::host::earlygate::State;
    State gate;
    gate.Arm(100, 715);
    REQUIRE(gate.Setup(101, 703, true, false, 715));
    CHECK(gate.StageKey(703) == 715);
    CHECK(gate.StageKey(702) == -1);
    // The other yard of the same stage was asked for: not this match.
    gate.Arm(200, 714);
    CHECK_FALSE(gate.Setup(201, 703, true, false, 715));
    // The guest's setup knows the key from the host's lobby.
    State guest;
    CHECK_FALSE(guest.Setup(300, 702, false, true, 713));
    CHECK(guest.StageKey(702) == 713);
    // A Duo row: no campaign key.
    gate.Arm(400, 0);
    REQUIRE(gate.Setup(401, 400, true, false, -1));
    CHECK(gate.StageKey(400) == 0);
}

TEST_CASE("an online run's map is drawn from the host's line", "[map_packs][online]") {
    Profile host;
    host.stats.maps_fought = {"de_gorge"};
    host.stats.maps_won = {"de_gorge"};
    host.stats.last_run_maps = {"de_gorge", "m1"};
    const Profile run = rmre5::online_run::OnlineRunProfile(host);
    CHECK(run.stats.maps_fought == host.stats.maps_fought);
    CHECK(run.stats.last_run_maps == host.stats.last_run_maps);
}

TEST_CASE("the NEW tag: on the maps ahead, never on one played, a boss or a stop", "[map_packs][routes]") {
    using State = rmre5::nativemenu::MapNode::State;
    const auto node = [](const char* name, int key, std::vector<int> next, bool current = false) {
        RunMapNodeView v;
        v.arena_name = name;
        v.map_key = key;
        v.tier = 1;
        v.next = std::move(next);
        v.current = current;
        return v;
    };
    std::vector<std::vector<RunMapNodeView>> layers = {{node("Burning Yard", 713, {0, 1}, true)},
                                                       {node("The Gorge", 714, {0}), node("Town", 0, {0})},
                                                       {node("Loading Yard", 712, {0})},
                                                       {node("Lair", 715, {})}};
    layers[3][0].boss_name = "Beast";
    std::vector<RouteChoice> choices(2);
    choices[0].node = 0;
    choices[1].node = 1;
    const auto isNew = [](int key) { return key >= 712; };
    const auto map = rmre5::runmapview::Make(layers, {}, choices, isNew);
    CHECK(map.layers[0][0].state == State::Here);
    CHECK_FALSE(map.layers[0][0].fresh);
    CHECK(map.layers[1][0].fresh);
    CHECK_FALSE(map.layers[1][1].fresh);
    CHECK(map.layers[2][0].fresh);
    CHECK_FALSE(map.layers[3][0].fresh);
    CHECK_FALSE(rmre5::runmapview::Make(layers, {}, choices).layers[1][0].fresh);
    CHECK(rmre5::runmapview::NewDetail("TIER 2") == "TIER 2   NEW MAP");
    CHECK(rmre5::runmapview::NewDetail("") == "NEW MAP");
    // Online each player's own: the vote's rows and nodes.
    namespace oi = rmre5::online_intermission;
    using Model = rmre5::online_stage_ui::Model;
    om::RegisterCampaignAreas(*Shipped());
    std::vector<Model::Played> road(1);
    road[0].stage = 0;
    oi::View view;
    view.phase = oi::Phase::Route;
    view.count = 2;
    view.rows[0] = {oi::Kind::VoteRoute, 0, true, "The Gorge", "Choose this arena"};
    view.rows[1] = {oi::Kind::VoteRoute, 1, true, "Prison", "Choose this arena"};
    rmre5::nativemenu::Screen screen = rmre5::intermission::ArenaVote(true, "P1");
    for (std::size_t i = 0; i < 2; ++i) screen.items.push_back(rmre5::intermission::ArenaOption(view.rows[i].title, view.rows[i].detail, static_cast<int>(i)));
    Model::AddRoadMap(screen, view, road, isNew);
    REQUIRE(screen.map.layers.size() == 2);
    CHECK(screen.map.layers[1][0].stage == 714);
    CHECK(screen.map.layers[1][0].fresh);
    CHECK(screen.items[0].detail.find("NEW MAP") != std::string::npos);
    CHECK_FALSE(screen.map.layers[1][1].fresh);
    CHECK(screen.items[1].detail.find("NEW MAP") == std::string::npos);
}

TEST_CASE("leaving the yard: three seconds to turn round, else back where the player last stood in it", "[map_packs][yard]") {
    const MapDef::Area area{{0.0, -500.0, 0.0}, {3000.0, 500.0, 3000.0}};
    const std::array<double, 3> start{1500.0, 0.0, 1500.0};
    YardWatch w;
    CHECK_FALSE(w.Outside());
    CHECK(w.Back(start) == start);  // never stood in it yet
    w.Look(area, {2800.0, 0.0, 1000.0}, true, 0.1);
    CHECK_FALSE(w.Outside());
    CHECK(w.Back(start)[0] == 2800.0);
    w.Look(area, {2950.0, 0.0, 1000.0}, true, 0.1);  // too near the edge to be put back to
    w.Look(area, {2700.0, 100.0, 1000.0}, false, 0.1);  // in the air
    CHECK(w.Back(start)[0] == 2800.0);
    // Out: the count starts whole.
    w.Look(area, {3100.0, 0.0, 1000.0}, true, 0.1);
    CHECK(w.Outside());
    CHECK(w.Count() == 3);
    CHECK(w.Left() == 1.0);
    CHECK_FALSE(w.Due());
    w.Look(area, {3200.0, 0.0, 1000.0}, true, 1.0);
    CHECK(w.Count() == 2);
    w.Look(area, {3300.0, 0.0, 1000.0}, true, 0.0);  // paused
    CHECK(w.Count() == 2);
    w.Look(area, {3300.0, 0.0, 1000.0}, true, 1.5);
    CHECK(w.Count() == 1);
    CHECK(w.Left() < 0.2);
    // Turned round in time: it ends, and the next time is whole again.
    w.Look(area, {2990.0, 0.0, 1000.0}, true, 0.1);
    CHECK_FALSE(w.Outside());
    w.Look(area, {3100.0, 0.0, 1000.0}, true, 0.1);
    CHECK(w.Count() == 3);
    for (int i = 0; i < 29; ++i) w.Look(area, {3500.0, 0.0, 1000.0}, true, 0.1);
    CHECK_FALSE(w.Due());
    w.Look(area, {3500.0, 0.0, 1000.0}, true, 0.11);
    CHECK(w.Due());
    CHECK(w.Count() == 1);
    CHECK(w.Back(start)[0] == 2800.0);
    w.Rest();
    CHECK_FALSE(w.Outside());
    CHECK(w.Back(start)[0] == 2800.0);
    // A fall under it counts as leaving it.
    w.Look(area, {1500.0, -800.0, 1500.0}, false, 0.1);
    CHECK(w.Outside());
    w.Forget();
    CHECK(w.Back(start) == start);
}
