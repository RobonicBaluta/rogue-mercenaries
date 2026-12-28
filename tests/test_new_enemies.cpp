// The New Enemies workshop (desk new-enemies, answered 2026-12-12, https://claude.ai/artifact/EycyN3VFWje4dFUY7uKcBB): plagas by
// threat on every map, named variants, champions that grow with the run and route champion bosses, Ascension's bands (BOW
// elites, Licker packs, heavyweights on every map), Lost in Nightmares' Executioner and the Town Majini's Kijuju looks, the
// mods folder's enemies, NEW in ARENA INTEL and more flash grenades. Offline runs only.
#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/majini_look.h"
#include "rm/director.h"
#include "rm/new_enemies.h"
#include "rm/profile.h"
#include "rm/rewards.h"
#include "rm/rosters.h"
#include "rm/routes.h"
#include "rm/run_controller.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

std::shared_ptr<const Content> Shipped() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

std::vector<int> Rotation(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation) out.push_back(m.stage);
    }
    return out;
}

RunMap PlannedMap(const Content& c, std::uint64_t seed) {
    Rng route = Rng::Derive(seed, streams::kRoute);
    RunMap map = GenerateRunMap(c, route, Rotation(c), -1);
    Rng roster = Rng::Derive(seed, streams::kRoster);
    PlanRunRosters(c, roster, map);
    return map;
}

bool Holds(const MapDef& m, const RunMapNode& n, const std::string& cls) {
    return std::any_of(m.roster.begin(), m.roster.end(), [&](const MapEnemy& e) { return e.unit_class == cls; }) ||
           std::find(n.guests.begin(), n.guests.end(), cls) != n.guests.end();
}

std::optional<double> Field(const SpawnFields& fields, const std::string& name) {
    for (const auto& [n, v] : fields) {
        if (n == name) return v;
    }
    return std::nullopt;
}

MapDef OneMajiniMap(int max_alive = 6) {
    MapDef map;
    map.id = "test";
    map.name = "Test";
    map.stage = 4;
    map.max_alive = max_alive;
    map.min_player_distance = 0.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}, {2000, 0, 2000}, {3000, 0, 0}, {0, 0, 3000}};
    map.roster = {MapEnemy{"uEm10", {0x70100}, {}, 1, 3.0}, MapEnemy{"uEm14", {}, {}, 1, 1.0}};
    return map;
}

// Spawns until `n` requests came, every one confirmed and killed right away.
std::vector<SpawnRequest> Spawns(Director& d, int n) {
    std::vector<SpawnRequest> out;
    double now = 0.0;
    int id = 0;
    while (static_cast<int>(out.size()) < n && now < 600.0 && !d.complete()) {
        for (SpawnRequest& r : d.Tick(now, std::nullopt)) {
            const std::string unit = "u" + std::to_string(++id);
            d.Spawned(r.ticket, unit);
            d.Died(unit);
            out.push_back(std::move(r));
        }
        now += 1.0;
    }
    return out;
}

}  // namespace

TEST_CASE("the shipped New Enemies config: plagas, variants, champions, bands, enemy mods and notes", "[content]") {
    const auto c = Shipped();
    const EconomyConfig& eco = c->economy();
    REQUIRE(eco.plagas.enabled);
    REQUIRE(eco.plagas.forms.size() == 4);
    CHECK(eco.plagas.forms.front().type == 1);  // the Cephalo first, every arena's
    CHECK(eco.plagas.FindType(4)->from_level == 3);
    CHECK(eco.plagas.FindType(2)->from_level == 2);
    CHECK(eco.plagas.ChanceAt(1) == Catch::Approx(0.14));  // "1 in 7 at threat 1"
    CHECK(eco.plagas.ChanceAt(4) == Catch::Approx(0.33));  // "1 in 3 at 3 and 4"
    REQUIRE(eco.variants.enabled);
    CHECK(eco.variants.kinds.size() == 5);
    CHECK(eco.variants.KindsAt(1) == 1);
    CHECK(eco.variants.KindsAt(4) == 2);
    CHECK(eco.variants.Find("shield")->classes == StringSet{"uEm12"});
    // Champions: x1.2 for the Big Man and the Gatling, growth x1.5 by arena 10, a boss frame.
    const auto& ch = eco.champions;
    CHECK(ch.Growth(2) == Catch::Approx(1.0));
    CHECK(ch.Growth(10) == Catch::Approx(1.5));
    CHECK(ch.Growth(100) == Catch::Approx(ch.growth_max));
    CHECK(ch.boss.enabled);
    CHECK(ch.boss.floor == "epic");
    for (const auto& cls : ch.classes) {
        INFO(cls.unit_class);
        CHECK_FALSE(cls.title.empty());
        if (cls.unit_class == "uEm13" || cls.unit_class == "uEm23") CHECK(ch.HpMultOf(cls) == Catch::Approx(1.2));
        if (cls.unit_class == "uEm20") CHECK(ch.HpMultOf(cls) == Catch::Approx(ch.hp_mult));
    }
    // The bands: A6 and A11.
    REQUIRE(eco.ascension.bands.size() == 2);
    CHECK(eco.ascension.bands[0].from_level == 6);
    CHECK(eco.ascension.bands[0].mod_heavyweights);
    CHECK(eco.ascension.bands[0].packs.at("uEm32") == 3);
    CHECK(eco.ascension.bands[1].heavy_specials.size() == 4);
    // The enemy mods the user said yes to (Umbrella Corps waits for its files to tell what it wears).
    std::set<std::string> mods;
    for (const auto& m : eco.enemy_mods) {
        INFO(m.id);
        mods.insert(m.id);
        CHECK_FALSE(m.drop_folder.empty());
        CHECK(m.url.find("nexusmods.com/residentevil5goldedition/mods/") != std::string::npos);
        if (m.heavy) {
            CHECK(m.hp > 0);
            // Each heavyweight's base is a champion (its name, health) and a break-in.
            for (const std::string& b : m.bases) {
                CHECK(std::any_of(ch.classes.begin(), ch.classes.end(), [&](const auto& k) { return k.unit_class == b; }));
            }
        }
    }
    CHECK(mods == std::set<std::string>{"nemesis", "regenerator", "verdugo", "garrador", "lisa", "birkin", "salvador",
                                        "ustanak", "requiem_licker", "shrieker"});
    // The new ones' notes, threat and health.
    for (const char* key : {"uEm27", "uEm24", "plaga:1", "plaga:2", "plaga:4", "plaga:8"}) CHECK(eco.enemy_notes.count(key) == 1);
    CHECK(eco.enemy_threat.table.classes.at("uEm27") == 4);
    CHECK(eco.enemy_health.at("uEm27") == 7000);
    CHECK(eco.flash_grenades.item == "flash_grenade");
    CHECK(c->loadouts().FindEquipment("flash_grenade") != nullptr);
}

TEST_CASE("the New Enemies sections are validated", "[content]") {
    auto errors = [](const std::function<void(json&)>& edit) {
        ContentSources src = test::EditFixture([&](auto&, auto&, auto&, auto&, json& economy) { edit(economy); });
        return Content::LoadFromStrings(src).errors;
    };
    const json plagas = {{"enabled", true},
                         {"carriers", {"uEm10"}},
                         {"chance_by_level", {0.1, 0.2}},
                         {"forms", {{{"type", 1}, {"class", "uEm0d"}, {"name", "Cephalo"}}}}};
    CHECK(errors([&](json& e) { e["plagas"] = plagas; }).empty());
    CHECK_FALSE(errors([&](json& e) {
                    e["plagas"] = plagas;
                    e["plagas"]["forms"][0]["type"] = 3;  // no plaga type 3
                }).empty());
    CHECK_FALSE(errors([&](json& e) {
                    e["plagas"] = plagas;
                    e["plagas"]["carriers"] = {"Majini"};
                }).empty());
    CHECK_FALSE(errors([&](json& e) {
                    e["plagas"] = plagas;
                    e["plagas"]["chance_by_level"] = {1.5};
                }).empty());
    const json mod = {{"id", "nemesis"},
                      {"name", "Nemesis"},
                      {"bases", {"uEm23"}},
                      {"hp", 9000},
                      {"affixes", {"armored"}},
                      {"mod", {{"name", "Nemesis"}, {"author", "Someone"}, {"url", "https://example.invalid/577"}, {"drop_folder", "Nemesis"}}}};
    CHECK(errors([&](json& e) { e["enemy_mods"] = json::array({mod}); }).empty());
    CHECK_FALSE(errors([&](json& e) {
                    json bad = mod;
                    bad["affixes"] = {"fiery"};
                    e["enemy_mods"] = json::array({bad});
                }).empty());
    CHECK_FALSE(errors([&](json& e) {
                    json bad = mod;
                    bad["rule"] = "dance";
                    e["enemy_mods"] = json::array({bad});
                }).empty());
    CHECK_FALSE(errors([&](json& e) {
                    json bad = mod;
                    bad.erase("mod");
                    e["enemy_mods"] = json::array({bad});
                }).empty());
    CHECK_FALSE(errors([&](json& e) { e["enemy_mods"] = json::array({mod, mod}); }).empty());  // twice
    CHECK_FALSE(errors([&](json& e) {
                    e["variants"] = {{"enabled", true}, {"kinds_by_level", {1}}, {"kinds", {{{"id", "brute"}, {"name", "Brute"}, {"text", "Big."}, {"classes", {"uEm10"}}, {"scale", 5.0}}}}};
                }).empty());
}

TEST_CASE("plagas are planned by threat: the Cephalo everywhere from arena 2, the dangerous forms later, none in a boss arena",
          "[rosters]") {
    const auto c = Shipped();
    const auto& cfg = c->economy().plagas;
    bool sawKipepeo = false, sawDuvalia = false;
    for (std::uint64_t seed = 0; seed < 60; ++seed) {
        RunMap map = PlannedMap(*c, seed);
        Rng rng = Rng::Derive(seed, "new_enemies_plagas");
        PlanPlagas(*c, rng, map, {});
        RunMap again = PlannedMap(*c, seed);
        Rng rng2 = Rng::Derive(seed, "new_enemies_plagas");
        PlanPlagas(*c, rng2, again, {});
        for (std::size_t d = 0; d < map.layers.size(); ++d) {
            for (std::size_t n = 0; n < map.layers[d].size(); ++n) {
                const RunMapNode& node = map.layers[d][n];
                CHECK(node.plagas == again.layers[d][n].plagas);  // the same seed plans the same
                const MapDef& m = *c->FindMapByStage(node.map_key);
                // Arena 1's stage loads before the run is made: no form planned there could be in memory.
                if (m.boss || d == 0) {
                    CHECK(node.plagas.empty());
                    continue;
                }
                REQUIRE_FALSE(node.plagas.empty());
                CHECK(node.plagas.front() == 1);
                CHECK(static_cast<int>(node.plagas.size()) <= 1 + cfg.extra_forms);
                const int level = NodeLevel(*c, node, static_cast<int>(d) + 1, 0);
                for (const int type : node.plagas) {
                    CHECK(cfg.FindType(type)->from_level <= std::max(1, level));
                    sawKipepeo |= type == 4;
                    sawDuvalia |= type == 2;
                }
            }
        }
    }
    CHECK(sawKipepeo);
    CHECK(sawDuvalia);
    // An Ascension band's common Kipepeo: in every arena from threat 2 on.
    RunMap map = PlannedMap(*c, 5);
    Rng rng = Rng::Derive(5, "new_enemies_plagas");
    NewEnemyContext ctx;
    ctx.common_plaga = 4;
    PlanPlagas(*c, rng, map, ctx);
    for (std::size_t d = 1; d < map.layers.size(); ++d) {
        for (const RunMapNode& node : map.layers[d]) {
            if (c->FindMapByStage(node.map_key)->boss || NodeLevel(*c, node, static_cast<int>(d) + 1, 0) < 2) continue;
            CHECK(std::count(node.plagas.begin(), node.plagas.end(), 4) == 1);
        }
    }
}

TEST_CASE("variants are planned for arenas that field their classes, more kinds with threat, none in arena 1", "[rosters]") {
    const auto c = Shipped();
    const auto& cfg = c->economy().variants;
    int with = 0;
    for (std::uint64_t seed = 0; seed < 60; ++seed) {
        RunMap map = PlannedMap(*c, seed);
        Rng rng = Rng::Derive(seed, "new_enemies_variants");
        PlanVariants(*c, rng, map, {});
        for (std::size_t d = 0; d < map.layers.size(); ++d) {
            for (const RunMapNode& node : map.layers[d]) {
                const MapDef& m = *c->FindMapByStage(node.map_key);
                const int arena = static_cast<int>(d) + 1;
                if (arena < cfg.from_arena || m.boss) {
                    CHECK(node.variants.empty());
                    continue;
                }
                const int level = std::max(1, NodeLevel(*c, node, arena, 0));
                CHECK(static_cast<int>(node.variants.size()) <= cfg.KindsAt(level));
                std::set<std::string> distinct(node.variants.begin(), node.variants.end());
                CHECK(distinct.size() == node.variants.size());
                with += node.variants.empty() ? 0 : 1;
                for (const std::string& id : node.variants) {
                    const auto* k = cfg.Find(id);
                    REQUIRE(k != nullptr);
                    CHECK(k->from_level <= level);
                    CHECK(std::any_of(k->classes.begin(), k->classes.end(), [&](const std::string& cls) { return Holds(m, node, cls); }));
                }
            }
        }
    }
    CHECK(with > 100);
}

TEST_CASE("an Ascension band's heavyweights: one in every later arena that fields none", "[rosters]") {
    const auto c = Shipped();
    NewEnemyContext ctx;
    ctx.heavy_specials = {"uEm22", "uEm23", "uEm20", "uEm27"};
    for (std::uint64_t seed = 0; seed < 30; ++seed) {
        RunMap map = PlannedMap(*c, seed);
        Rng rng = Rng::Derive(seed, "new_enemies_heavy");
        PlanHeavySpecials(*c, rng, map, ctx);
        for (std::size_t d = 1; d < map.layers.size(); ++d) {
            for (const RunMapNode& node : map.layers[d]) {
                const MapDef& m = *c->FindMapByStage(node.map_key);
                if (m.boss || node.champion) continue;
                const int held = static_cast<int>(std::count_if(ctx.heavy_specials.begin(), ctx.heavy_specials.end(),
                                                                [&](const std::string& cls) { return Holds(m, node, cls); }));
                CHECK(held >= 1);
                for (const std::string& g : node.guests) CHECK(GuestEntry(*c, g).has_value());
            }
        }
    }
}

TEST_CASE("the mods folder's enemies: only those found, heavyweights only with their band, on a node that fields their base",
          "[rosters]") {
    const auto c = Shipped();
    const auto plan = [&](NewEnemyContext ctx, std::uint64_t seed) {
        RunMap map = PlannedMap(*c, seed);
        Rng big = Rng::Derive(seed, streams::kBreakIn);
        PlanBreakIns(*c, big, map);
        Rng rng = Rng::Derive(seed, "new_enemies_mods");
        PlanEnemyMods(*c, rng, map, ctx);
        return map;
    };
    // None found: none planned.
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        for (const auto& layer : plan({}, seed).layers) {
            for (const RunMapNode& node : layer) CHECK(node.mod_enemy.empty());
        }
    }
    NewEnemyContext found;
    found.installed_mods = {"nemesis", "verdugo", "garrador", "requiem_licker"};
    int heavy = 0, variant = 0;
    for (const bool band : {false, true}) {
        found.mod_heavyweights = band;
        for (std::uint64_t seed = 0; seed < 80; ++seed) {
            const RunMap map = plan(found, seed);
            for (std::size_t d = 0; d < map.layers.size(); ++d) {
                for (const RunMapNode& node : map.layers[d]) {
                    if (node.mod_enemy.empty()) continue;
                    CHECK(d > 0);  // never arena 1 (its stage loads before the run: no redirect in time)
                    const auto* mod = c->economy().FindEnemyMod(node.mod_enemy);
                    REQUIRE(mod != nullptr);
                    CHECK(found.installed_mods.count(mod->id) == 1);
                    const MapDef& m = *c->FindMapByStage(node.map_key);
                    CHECK_FALSE(m.boss);
                    if (mod->heavy) {
                        CHECK(band);  // b-mods-late: from the A6 band only
                        ++heavy;
                        // Its base comes as the break-in (a champion node has none here).
                        CHECK(mod->Wears(node.break_in));
                    } else {
                        ++variant;
                        CHECK(std::any_of(mod->bases.begin(), mod->bases.end(), [&](const std::string& b) { return Holds(m, node, b); }));
                    }
                }
            }
        }
    }
    CHECK(heavy > 0);
    CHECK(variant > 0);
}

TEST_CASE("a champion boss's affixes: one from arena 6, two from 10, a band's at least, the same for a seed", "[rosters]") {
    const auto c = Shipped();
    const auto& ch = c->economy().champions;
    CHECK(ChampionBossAffixes(ch, 9, 3, 0).empty());
    CHECK(ChampionBossAffixes(ch, 9, 3, 1).size() == 1);
    CHECK(ChampionBossAffixes(ch, 9, 6, 0).size() == 1);
    CHECK(ChampionBossAffixes(ch, 9, 10, 0).size() == 2);
    CHECK(ChampionBossAffixes(ch, 9, 10, 2).size() == 2);
    CHECK(ChampionBossAffixes(ch, 9, 14, 0) == ChampionBossAffixes(ch, 9, 14, 0));
    const auto two = ChampionBossAffixes(ch, 11, 12, 0);
    REQUIRE(two.size() == 2);
    CHECK(two[0] != two[1]);
}

TEST_CASE("the director: a carrier's plaga is a planned form or none; a variant's fields and weapon; no variant elites",
          "[director]") {
    ArenaThreat threat;
    threat.plaga_forms = {1, 4};
    threat.plaga_chance = 1.0;
    threat.plaga_carriers = {"uEm10"};
    Director d(OneMajiniMap(), 60, 1, 7, threat);
    std::set<int> forms;
    for (const SpawnRequest& r : Spawns(d, 40)) {
        if (r.unit_class == "uEm10") {
            const auto plaga = Field(r.fields, "plaga");
            REQUIRE(plaga.has_value());
            forms.insert(static_cast<int>(*plaga));
            CHECK(r.plaga == static_cast<int>(*plaga));
        } else {
            CHECK_FALSE(Field(r.fields, "plaga").has_value());  // not a carrier: its own
            CHECK(r.plaga == -1);
        }
    }
    CHECK(forms == std::set<int>{1, 4});
    // No chance: none, whatever its profile had.
    threat.plaga_chance = 0.0;
    Director none(OneMajiniMap(), 30, 1, 7, threat);
    for (const SpawnRequest& r : Spawns(none, 20)) {
        if (r.unit_class == "uEm10") CHECK(*Field(r.fields, "plaga") == 0.0);
    }

    ArenaThreat v;
    v.variants = {{"shield", {"uEm10"}, {{"arm", 459104.0}}}};
    v.variant_chance = 1.0;
    Director dv(OneMajiniMap(), 60, 1, 7, v);
    int shields = 0;
    for (const SpawnRequest& r : Spawns(dv, 40)) {
        if (r.unit_class != "uEm10") {
            CHECK(r.variant.empty());
            continue;
        }
        CHECK(r.variant == "shield");
        CHECK(r.arm == 459104);
        CHECK(*Field(r.fields, "arm") == 459104.0);
        ++shields;
    }
    CHECK(shields > 10);
}

TEST_CASE("a Licker pack: kept three at a time, counting once toward the specials", "[director]") {
    MapDef map = OneMajiniMap(12);
    map.special_after = 0.0;
    MapEnemy licker{"uEm32", {}, {}, 1, 1.0};
    licker.special = true;
    licker.max_alive = 3;
    map.roster.push_back(licker);
    Director d(map, 40, 1, 3);
    int lickers = 0;
    double now = 0.0;
    int id = 0;
    for (int i = 0; i < 5; ++i, now += 1.0) {
        for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
            d.Spawned(r.ticket, "u" + std::to_string(++id));
            lickers += r.unit_class == "uEm32" ? 1 : 0;
        }
    }
    CHECK(lickers == 3);
    // One at a time without the pack.
    map.roster.back().max_alive = 1;
    Director one(map, 40, 1, 3);
    lickers = 0;
    now = 0.0;
    for (int i = 0; i < 5; ++i, now += 1.0) {
        for (const SpawnRequest& r : one.Tick(now, std::nullopt)) {
            one.Spawned(r.ticket, "v" + std::to_string(++id));
            lickers += r.unit_class == "uEm32" ? 1 : 0;
        }
    }
    CHECK(lickers == 1);
    // The pack counts once: with room for two specials (tier 2), a Big Man still comes beside the three Lickers, whichever
    // came first (counted one by one, two Lickers would fill the room and keep him out).
    map.roster.back().max_alive = 3;
    MapEnemy bigMan{"uEm13", {}, {}, 1, 1.0};
    bigMan.special = true;
    map.roster.push_back(bigMan);
    int both = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Director two(map, 40, 2, seed);
        int packed = 0, big = 0;
        now = 0.0;
        for (int i = 0; i < 30; ++i, now += 1.0) {
            for (const SpawnRequest& r : two.Tick(now, std::nullopt)) {
                two.Spawned(r.ticket, "x" + std::to_string(++id));
                packed += r.unit_class == "uEm32" ? 1 : 0;
                big += r.unit_class == "uEm13" ? 1 : 0;
            }
        }
        CHECK(packed <= 3);
        CHECK(big <= 1);
        both += packed == 3 && big == 1 ? 1 : 0;
    }
    CHECK(both == 20);
}

TEST_CASE("an enemy's call for help brings regular enemies: the director's add says it was called", "[director]") {
    MapDef map = OneMajiniMap(12);
    Director d(map, 40, 1, 3);
    Director::AddSpec called;
    called.enemy = map.roster.front();
    called.called = true;
    Director::AddSpec boss = called;
    boss.called = false;
    d.AddWave({called, boss}, 0.0);
    int calledSeen = 0, bossSeen = 0, id = 0;
    for (double now = 0.0; now < 5.0; now += 1.0) {
        for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
            d.Spawned(r.ticket, "w" + std::to_string(++id));
            if (!r.add) continue;
            (r.called ? calledSeen : bossSeen) += 1;
        }
    }
    CHECK(calledSeen == 1);
    CHECK(bossSeen == 1);
}

// The Shrieker's call in a regular arena (the user, 2026-12-18: "there's a bunch of enemies and when they died they didn't
// count on the enemy counter, there's more enemies than the counter"): the two it calls are the budget's, not adds.
TEST_CASE("an enemy's call for help in a regular arena joins the budget: at once past the cap, dead as the budget's",
          "[director]") {
    const MapDef map = OneMajiniMap(2);
    Director d(map, 6, 1, 3);
    int id = 0;
    const auto first = d.Tick(0.0, std::nullopt);
    REQUIRE(first.size() == 2);  // the alive cap
    for (const SpawnRequest& r : first) d.Spawned(r.ticket, "u" + std::to_string(++id));
    CHECK(d.CallIn(map.roster.front(), 2, 1.0) == 2);
    CHECK(d.budget() == 8);
    CHECK(d.calls_waiting() == 2);
    CHECK(d.Tick(0.5, std::nullopt).empty());  // not before their time
    const auto called = d.Tick(1.0, std::nullopt);
    REQUIRE(called.size() == 2);  // both at once, past the cap of 2
    for (const SpawnRequest& r : called) {
        CHECK(r.called);
        CHECK_FALSE(r.add);
        CHECK(r.unit_class == "uEm10");
    }
    CHECK(d.calls_waiting() == 0);
    d.Spawned(called[0].ticket, "c1");
    CHECK_FALSE(d.IsAdd("c1"));
    d.SpawnFailed(called[1].ticket);  // its place goes back to the budget: the next spawn takes it
    CHECK(d.Died("c1"));
    CHECK(d.dead() == 1);
    // Everything else until the arena is done: eight deaths, the two called in among them.
    CHECK(d.Died("u1"));
    CHECK(d.Died("u2"));
    int more = 0;
    for (double now = 2.0; now < 300.0 && !d.complete(); now += 5.0) {
        for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
            const std::string unit = "u" + std::to_string(++id);
            d.Spawned(r.ticket, unit);
            CHECK(d.Died(unit));
            ++more;
        }
    }
    CHECK(d.complete());
    CHECK(d.dead() == 8);
    CHECK(more == 5);  // 8 - the first two - the one called in that came

    // A call waiting for its time keeps its places from the other spawns, room under the cap or not.
    const MapDef roomy = OneMajiniMap(12);
    Director w(roomy, 2, 1, 3);
    REQUIRE(w.Tick(0.0, std::nullopt).size() == 2);  // the whole budget out
    CHECK(w.CallIn(roomy.roster.front(), 2, 10.0) == 2);
    CHECK(w.Tick(5.0, std::nullopt).empty());
    const auto late = w.Tick(10.0, std::nullopt);
    REQUIRE(late.size() == 2);
    CHECK(late[0].called);
    CHECK(late[1].called);

    // One still waiting for its time when the director gives up is written off with the rest of the budget.
    Director g(map, 6, 1, 3);
    for (const SpawnRequest& r : g.Tick(0.0, std::nullopt)) g.Spawned(r.ticket, "g" + std::to_string(++id));
    CHECK(g.CallIn(map.roster.front(), 2, 100.0) == 2);
    CHECK(g.GiveUp() == 6);  // 8 - the two out
    CHECK(g.calls_waiting() == 0);
    CHECK(g.Tick(200.0, std::nullopt).empty());
    CHECK(g.CallIn(map.roster.front(), 2, 200.0) == 0);  // nothing more once given up

    // A boss arena clears on its boss: no call joins its budget (the run brings them as its adds).
    MapDef bossMap = OneMajiniMap(2);
    bossMap.boss = MapBoss{"uEm81", "Wesker", 8500};
    Director b(bossMap, 1, 1, 3);
    CHECK(b.CallIn(map.roster.front(), 2, 0.0) == 0);
    CHECK(b.budget() == 1);
}

// The Kijuju Town looks spawned with the descriptor's random look stood still in a T-pose with no lower body (the user,
// 2026-12-14, The Bridge: adapter.log "director: uEm1e still 78 s"): the game's own data names a look for every placement of
// theirs (s100, s102), where every Mercenaries uEm10 has -1 (random). The director now names one from the entry's montages.
TEST_CASE("a Kijuju look spawns with one of the game's own looks; a profile's own look stays; other entries draw none",
          "[director]") {
    MapDef map = OneMajiniMap(12);
    MapEnemy kijuju{"uEm1e", {}, {EnemyProfile{1.0, {{"arm", 459093.0}}}}, 1, 2.0};
    kijuju.look = true;
    kijuju.montages = {0, 1, 2};
    MapEnemy own{"uEm11", {}, {EnemyProfile{1.0, {{"arm", 459093.0}, {"montage", 3.0}}}}, 1, 2.0};
    own.montages = {7};
    map.roster.push_back(kijuju);
    map.roster.push_back(own);
    Director d(map, 200, 1, 11);
    std::set<int> looks;
    int kijujus = 0, owns = 0, others = 0;
    for (const SpawnRequest& r : Spawns(d, 120)) {
        const auto montage = Field(r.fields, "montage");
        if (r.unit_class == "uEm1e") {
            REQUIRE(montage.has_value());
            looks.insert(static_cast<int>(*montage));
            CHECK(*Field(r.fields, "arm") == 459093.0);  // its profile as before
            ++kijujus;
        } else if (r.unit_class == "uEm11") {
            REQUIRE(montage.has_value());
            CHECK(*montage == 3.0);  // the profile's own, not the list's
            CHECK(std::count_if(r.fields.begin(), r.fields.end(), [](const auto& f) { return f.first == "montage"; }) == 1);
            ++owns;
        } else {
            CHECK_FALSE(montage.has_value());  // the regular Majini: the game's random look
            ++others;
        }
    }
    CHECK(kijujus > 10);
    CHECK(owns > 10);
    CHECK(others > 10);
    CHECK(looks == std::set<int>{0, 1, 2});

    // A called Majini (a boss's add, the Shrieker's call) of that look names one too.
    Director adds(map, 40, 1, 3);
    Director::AddSpec called;
    called.enemy = kijuju;
    called.called = true;
    adds.AddWave({called, called, called}, 0.0);
    int addsSeen = 0, id = 0;
    for (double now = 0.0; now < 5.0; now += 1.0) {
        for (const SpawnRequest& r : adds.Tick(now, std::nullopt)) {
            adds.Spawned(r.ticket, "a" + std::to_string(++id));
            if (!r.add) continue;
            const auto montage = Field(r.fields, "montage");
            REQUIRE(montage.has_value());
            CHECK(*montage >= 0.0);
            CHECK(*montage <= 2.0);
            ++addsSeen;
        }
    }
    CHECK(addsSeen == 3);
}

TEST_CASE("the shipped Kijuju looks name the game's own looks, and a look without them is refused", "[content]") {
    int looks = 0;
    for (const MapDef& m : Shipped()->maps()) {
        for (const MapEnemy& e : m.roster) {
            if (!e.look) continue;
            ++looks;
            INFO(m.name << " " << e.unit_class);
            if (e.unit_class == "uEm1e") CHECK(e.montages == std::vector<std::int64_t>{0, 1, 2});
            else if (e.unit_class == "uEm1d") CHECK(e.montages.size() == 28);
            else FAIL("a look of another class");
            // It fights as this Majini, with its motions and sounds (majini_look.h): the map loads that class for itself too.
            const char* fighter = rmre5::LookFighter(e.unit_class);
            REQUIRE(fighter != nullptr);
            CHECK(std::any_of(m.roster.begin(), m.roster.end(), [&](const MapEnemy& o) { return o.unit_class == fighter; }));
        }
    }
    CHECK(looks == 8);
    auto errors = [](const char* maps) {
        ContentSources src = test::FixtureSources();
        src.maps = maps;
        return Content::LoadFromStrings(src).errors;
    };
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true, "montages": [0, 1, 2]}]}]})").empty());
    CHECK(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true, "profiles": [{"fields": {"montage": 1}}]}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true}]}]})").empty());
    // A profile without a look beside one with it: that one would still come out broken.
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true, "profiles": [{"fields": {"montage": 1}}, {"fields": {"arm": 459093}}]}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true, "profiles": [{"fields": {"montage": -1}}]}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10", "montages": []}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true, "montages": [-1]}]}]})").empty());
    CHECK_FALSE(errors(R"({"schema_version": 1, "maps": [{"id": "a", "name": "A", "stage": 1, "points": [[0,0,0]], "roster": [{"class": "uEm10"}, {"class": "uEm1e", "look": true, "montages": "0"}]}]})").empty());
}

// Since 2026-12-23 (desk new-enemies-online) no travelling guest is offline-only: Lost in Nightmares' Executioner travels online
// too (both PCs load an arena's guests with its stage, the intermission view's extras).
TEST_CASE("online run rosters plan the same guests as solo's, the Executioner too", "[rosters]") {
    const auto c = Shipped();
    StringSet offlineGuests;
    for (const auto& [cls, home] : c->economy().run_rosters.guests) {
        if (const auto e = GuestEntry(*c, cls); e && e->offline) offlineGuests.insert(cls);
    }
    CHECK(offlineGuests.empty());
    int offlineSeen = 0, executionerOnline = 0;
    for (std::uint64_t seed = 0; seed < 120; ++seed) {
        Rng route = Rng::Derive(seed, streams::kRoute);
        const RunMap base = GenerateRunMap(*c, route, Rotation(*c), -1);
        RunMap online = base, solo = base;
        Rng a = Rng::Derive(seed, streams::kRoster), b = Rng::Derive(seed, streams::kRoster);
        PlanRunRosters(*c, a, online, true);
        PlanRunRosters(*c, b, solo, false);
        for (const auto& layer : online.layers) {
            for (const RunMapNode& node : layer) {
                for (const std::string& g : node.guests) {
                    CHECK(offlineGuests.count(g) == 0);
                    executionerOnline += g == "uEm27" ? 1 : 0;
                }
            }
        }
        for (const auto& layer : solo.layers) {
            for (const RunMapNode& node : layer) {
                for (const std::string& g : node.guests) offlineSeen += offlineGuests.count(g) != 0 ? 1 : 0;
            }
        }
    }
    CHECK(offlineSeen == 0);
    CHECK(executionerOnline > 0);  // online, the Executioner travels too
}

TEST_CASE("a run plans its new enemies and keeps them through a resume; an online run plans them too", "[run]") {
    const auto c = Shipped();
    test::Harness h(c);
    h.rc.SetArenaPool(Rotation(*c), 0);
    h.rc.SetInstalledEnemyMods({"requiem_licker"});
    REQUIRE(h.rc.StartRun("chris", 17).ok());
    const RunState& s = h.rc.state();
    int plagas = 0, variants = 0;
    for (const auto& layer : s.run_map.layers) {
        for (const RunMapNode& node : layer) {
            plagas += node.plagas.empty() ? 0 : 1;
            variants += node.variants.empty() ? 0 : 1;
        }
    }
    CHECK(plagas > 0);
    CHECK(variants > 0);
    // The resume keeps them.
    RunState copy = s;
    copy.run_map.layers[1][0].mod_enemy = "requiem_licker";
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(copy), back).ok());
    REQUIRE(back.run_map.layers.size() == copy.run_map.layers.size());
    for (std::size_t d = 0; d < copy.run_map.layers.size(); ++d) {
        for (std::size_t n = 0; n < copy.run_map.layers[d].size(); ++n) {
            CHECK(back.run_map.layers[d][n].plagas == copy.run_map.layers[d][n].plagas);
            CHECK(back.run_map.layers[d][n].variants == copy.run_map.layers[d][n].variants);
            CHECK(back.run_map.layers[d][n].mod_enemy == copy.run_map.layers[d][n].mod_enemy);
        }
    }

    // Online too since 2026-12-23 (desk new-enemies-online): the host's run plans them as solo's (both PCs load each arena's with
    // its stage: the intermission view's extras; the host makes only what both hold).
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    options.online = true;
    options.bosses = false;
    options.elites = false;
    options.break_ins = true;  // as HostSession's since 2026-12-23
    RunController online(c, Profile{}, options);
    online.SetArenaPool(Rotation(*c), 0);
    online.SetInstalledEnemyMods({"requiem_licker"});
    REQUIRE(online.StartRun("chris", 17).ok());
    int onlinePlagas = 0, onlineVariants = 0, onlineBreakIns = 0;
    for (const auto& layer : online.state().run_map.layers) {
        for (const RunMapNode& node : layer) {
            onlinePlagas += node.plagas.empty() ? 0 : 1;
            onlineVariants += node.variants.empty() ? 0 : 1;
            onlineBreakIns += node.break_in.empty() ? 0 : 1;
        }
    }
    CHECK(onlinePlagas > 0);
    CHECK(onlineVariants > 0);
    CHECK(onlineBreakIns > 0);
    // An online arena holds the same enemies as solo's: Lost in Nightmares' Executioner since 2026-12-23, the Kijuju looks since
    // 2026-12-28 (their copy on the partner's PC dressed as the host's: test_online_kijuju.cpp).
    for (const int stage : {0, 100}) {
        const std::optional<MapDef> arena = online.ArenaMap(stage);
        REQUIRE(arena);
        for (const MapEnemy& e : arena->roster) CHECK_FALSE(e.offline);
        const std::optional<MapDef> solo = h.rc.ArenaMap(stage);
        REQUIRE(solo);
        CHECK(std::any_of(arena->roster.begin(), arena->roster.end(), [](const MapEnemy& e) { return e.look; }));
        for (const MapEnemy& own : solo->roster) {
            if (!own.look) continue;
            CHECK(std::any_of(arena->roster.begin(), arena->roster.end(), [&](const MapEnemy& e) { return e.unit_class == own.unit_class && e.look; }));
        }
    }
}

TEST_CASE("NEW in ARENA INTEL: a kind is new once for the profile, and the profile file keeps it", "[run]") {
    const auto c = Shipped();
    test::Harness h(c);
    CHECK(h.rc.EnemyNoteFor("uEm27")->name == "Nightmare Executioner");
    CHECK(h.rc.EnemyNoteFor("variant:bomber")->name == "Bomber");
    CHECK(h.rc.EnemyNoteFor("mod:nemesis")->name == "Nemesis");
    CHECK_FALSE(h.rc.EnemyNoteFor("uEm99").has_value());
    CHECK(h.rc.MeetEnemy("plaga:4"));
    CHECK_FALSE(h.rc.MeetEnemy("plaga:4"));
    CHECK(h.rc.MeetEnemy("variant:bomber"));
    CHECK_FALSE(h.rc.MeetEnemy("nothing"));
    const auto parsed = ParseProfile(SerializeProfile(h.rc.profile()));
    REQUIRE(parsed.ok());
    CHECK(parsed->profile.stats.met_enemies == StringSet{"plaga:4", "variant:bomber"});
}

TEST_CASE("a reward offer's own floor: its best at least epic, whatever the rank", "[rewards]") {
    const auto c = Shipped();
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        OfferContext ctx;
        ctx.content = c.get();
        ctx.character = c->FindCharacter("chris");
        ctx.rank_marks = 0;
        ctx.floor = Rarity::Epic;
        Rng rng = Rng::Derive(seed, "floor");
        int next = 0;
        const auto offer = GenerateRewardOffer(rng, ctx, [&] { return "w" + std::to_string(++next); });
        REQUIRE_FALSE(offer.empty());
        Rarity best = Rarity::Common;
        for (const RewardChoice& choice : offer) {
            if (RarityIndex(choice.rarity) > RarityIndex(best)) best = choice.rarity;
        }
        INFO(seed);
        CHECK(RarityIndex(best) >= RarityIndex(Rarity::Epic));
    }
}

TEST_CASE("more flash grenades: the favoured item is drawn by its weight, the rest as before", "[shop]") {
    const auto c = Shipped();
    OfferContext ctx;
    ctx.content = c.get();
    const std::vector<const EquipmentDef*> items = OfferableItems(ctx);
    REQUIRE(items.size() > 2);
    // Without a favoured item: the plain uniform draw.
    Rng a = Rng::Derive(3, "pick");
    Rng b = Rng::Derive(3, "pick");
    for (int i = 0; i < 20; ++i) CHECK(PickItem(a, ctx, items) == b.Index(items.size()));
    ctx.favoured_item = "flash_grenade";
    ctx.favoured_weight = 3.0;
    const auto flash = std::find_if(items.begin(), items.end(), [](const EquipmentDef* e) { return e->id == "flash_grenade"; });
    REQUIRE(flash != items.end());
    Rng r = Rng::Derive(4, "pick");
    int flashes = 0;
    constexpr int kDraws = 6000;
    for (int i = 0; i < kDraws; ++i) flashes += items[PickItem(r, ctx, items)] == *flash ? 1 : 0;
    const double expected = 3.0 / (static_cast<double>(items.size()) - 1.0 + 3.0);
    CHECK(static_cast<double>(flashes) / kDraws == Catch::Approx(expected).margin(0.03));
}
