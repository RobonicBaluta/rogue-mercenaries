// Nemesis as a boss (desk nemesis-as-a-boss; the user's answers on the workshop, 2026-12-25,
// https://claude.ai/artifact/XozXw3sDXawYUGbiRVD2rR): with his mod found he is one of arena 4's hard bosses once Uroboros is
// beaten, from Ascension 0, alone, online too; his arena the Raccoon City Cemetery where that fan map plays, else Public
// Assembly at night; three acts (knees, supply cases, laser-aimed rockets, the hunt); his Nightmare hunted from the start; his
// achievements. Without the mod nothing changes.
#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/nemesis_fight.h"
#include "../adapters/re5/src/nemesis_rocket.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_start_at.h"
#include "rm/achievements.h"
#include "rm/fan_maps.h"
#include "rm/map_looks.h"
#include "rm/nightmare.h"
#include "rm/profile.h"
#include "rm/run_controller.h"
#include "test_support.h"

using namespace rm;
namespace nem = rmre5::nemesis;
namespace ob = rmre5::online_bosses;
namespace sa = rmre5::online_start_at;
namespace om = rmre5::online_maps;

namespace {

std::shared_ptr<const Content> Shipped() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

// The shipped content with the Raccoon City Cemetery among its fan maps, as AddFanMaps' second load has it.
constexpr int kCemeteryKey = fanmaps::kFirstKey + 5;
std::shared_ptr<const Content> WithCemetery() {
    static const std::shared_ptr<const Content> content = [] {
        ContentSources src = ReadContentSources(test::ConfigDir());
        fanmaps::Entry e;
        e.id = "fan_raccoon_cemetery";
        e.name = "Raccoon City Cemetery";
        e.maker = "WonderBoyCreations";
        e.key = kCemeteryKey;
        e.stage = 2;  // made over the Village
        for (const auto& p : Shipped()->FindMapByStage(2)->points) e.arena.points.push_back(p);
        src.maps = fanmaps::AddMaps(src.maps, {e});
        return test::Load(src);
    }();
    return content;
}

std::vector<int> Pool(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation || m.boss) out.push_back(m.stage);
    }
    return out;
}

const EconomyConfig::Nemesis& Cfg() { return Shipped()->economy().nemesis; }

// A shipped run's controller with the bosses in `beaten` beaten and the Nemesis mod in the mods folder or not.
struct Run {
    test::Harness h;
    Run(std::shared_ptr<const Content> content, bool mod, std::set<std::string> beaten = {"short:easy"})
        : h(content, [&] {
              Profile p;
              for (const std::string& b : beaten) p.stats.bosses_beaten.insert(b);
              return p;
          }()) {
        h.rc.SetArenaPool(Pool(*content), 0);
        if (mod) h.rc.SetInstalledEnemyMods({"nemesis"});
    }
    const std::string who = Shipped()->characters().front().id;
    bool Start(std::uint64_t seed, const char* length = "short") {
        (void)h.rc.AbandonRun(0.0);
        (void)h.rc.EndRun();
        const Status s = h.rc.StartRun(who, seed, "", length);
        UNSCOPED_INFO("seed " << seed << " " << length << ": " << s.message);
        return s.ok();
    }
    const std::vector<std::vector<RunMapNode>>& Layers() { return h.rc.state().run_map.layers; }
};

void GoTo(RunController& rc, std::size_t layer, std::size_t node) {
    RunState& s = const_cast<RunState&>(rc.state());
    s.map_layer = static_cast<int>(layer);
    s.map_node = static_cast<int>(node);
    s.arena_index = static_cast<int>(layer);
    s.phase = Phase::RouteSelection;
    s.route_id = s.run_map.layers[layer][node].route_id;
    s.route_chosen = true;
    rc.SetMapStage(rc.PlannedMapKey());
}

bool Has(const std::vector<RunMapNode>& layer, int key) {
    return std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) { return n.map_key == key; });
}

}  // namespace

TEST_CASE("Nemesis: his arenas are hidden copies, Public Assembly at night and the cemetery where it plays", "[nemesis]") {
    const auto& cfg = Cfg();
    REQUIRE(cfg.enabled);
    CHECK(cfg.mod == "nemesis");
    CHECK(cfg.length == "short");
    // The workshop's numbers: 12,000 health in three lives of 4,000, a knee between them; alone (no adds).
    CHECK(cfg.boss.unit_class == "uEm23");
    CHECK(cfg.boss.hp * static_cast<int>(cfg.boss.phases.size() + 1) == 12000);
    REQUIRE(cfg.boss.phases.size() == 2);
    for (const BossPhase& p : cfg.boss.phases) {
        CHECK(p.adds.empty());
        CHECK(p.hp_fraction == 1.0);
        CHECK(p.down_seconds == 4.0);
    }
    CHECK(cfg.boss.Key() == "boss:uEm23");

    const MapDef* night = Shipped()->FindMapByStage(cfg.key);
    REQUIRE(night != nullptr);
    CHECK(night->LoadedStage() == 114);  // Public Assembly (Campaign)
    CHECK(night->name == "Public Assembly at Night");
    CHECK(night->look == "night");
    CHECK_FALSE(night->rotation);
    REQUIRE(night->boss);
    CHECK(night->boss->unit_class == "uEm23");
    CHECK(night->boss->name == "Nemesis");
    CHECK(night->fan_of == -1);
    // Hidden: no list, rotation or editor shows it; another map's name never (online tells maps by their names).
    for (const MapDef& m : Shipped()->maps()) {
        CHECK(m.stage != cfg.key);
        CHECK(m.name != night->name);
        CHECK(m.stage != cfg.fan_key);
    }
    // A campaign area's number, so online's one-byte key carries it (online_maps::IsCampaign).
    CHECK(cfg.key >= 100);
    CHECK(cfg.key % 100 < 30);
    CHECK(cfg.key / 100 != 4);

    // The cemetery: only with the fan map, on its file, credited to its maker.
    CHECK(Shipped()->FindMapByStage(cfg.fan_key) == nullptr);
    const MapDef* cemetery = WithCemetery()->FindMapByStage(cfg.fan_key);
    REQUIRE(cemetery != nullptr);
    CHECK(cemetery->fan_of == kCemeteryKey);
    CHECK(cemetery->LoadedStage() == 2);
    CHECK(cemetery->name == "Raccoon City Cemetery");
    REQUIRE(cemetery->fan);
    CHECK(cemetery->fan->maker == "WonderBoyCreations");
    CHECK(cemetery->look.empty());  // a night of its own
    REQUIRE(cemetery->boss);
    CHECK(cemetery->boss->unit_class == "uEm23");

    // Both arenas give him his gatling (MrPatriot's report "Nemesis Has no Gatling", 2026-12-28: he came as "uEm23 (arm
    // FFFFFFFFFFFFFFFF, 0 fields)"): the Missile Area's Gatling Majini entry joins each arena's roster, its arm 0x7015D, so
    // the director's boss takes it and the stage loads it (the adapter loads every roster entry's arms); the map's own
    // roster is kept, and the map he is copied from gets nothing.
    const MapDef* missile = Shipped()->FindMapByStage(5);
    REQUIRE(missile != nullptr);
    const auto gatling = [](const MapDef& m) {
        return std::find_if(m.roster.begin(), m.roster.end(), [](const MapEnemy& e) { return e.unit_class == "uEm23"; });
    };
    REQUIRE(gatling(*missile) != missile->roster.end());
    for (const MapDef* arena : {night, cemetery}) {
        INFO(arena->name);
        const auto entry = gatling(*arena);
        REQUIRE(entry != arena->roster.end());
        CHECK(entry->home == -1);
        REQUIRE(entry->profiles.size() == gatling(*missile)->profiles.size());
        bool armed = false;
        for (const EnemyProfile& p : entry->profiles) armed = armed || ProfileArm(p) == 0x7015D;
        CHECK(armed);
        const MapDef* from = arena == night ? Shipped()->FindMapByStage(arena->LoadedStage()) : WithCemetery()->FindMapByStage(kCemeteryKey);
        REQUIRE(from != nullptr);
        CHECK(arena->roster.size() == from->roster.size() + 1);
        CHECK(gatling(*from) == from->roster.end());
        Director d(*arena, 1, 1, 3);
        std::vector<SpawnRequest> r;
        for (double t = 0.0; t < 10.0 && r.empty(); t += 1.0) r = d.Tick(t, std::array<double, 3>{0, 0, 0});
        REQUIRE(r.size() == 1);
        CHECK(r[0].boss);
        CHECK(r[0].unit_class == "uEm23");
        CHECK(r[0].arm == 0x7015D);
    }
}

TEST_CASE("Nemesis: arena 4 offers him once Uroboros is beaten, with his mod only; his Nightmare once he was beaten", "[nemesis][nightmare]") {
    const int key = Cfg().key;
    Run on(Shipped(), true);
    Run off(Shipped(), false);
    Run fresh(Shipped(), true, {});
    std::map<int, int> simple, hard;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        REQUIRE(on.Start(seed));
        REQUIRE(off.Start(seed));
        REQUIRE(fresh.Start(seed));
        const auto& layer = on.Layers()[3];
        REQUIRE(layer.size() == 2);  // the simple boss and the Nightmare
        ++simple[layer[0].map_key];
        ++hard[layer[1].map_key];
        CHECK_FALSE(Has(off.Layers()[3], key));
        CHECK_FALSE(Has(fresh.Layers()[3], key));  // a first run: Uroboros alone
    }
    CHECK(simple[key] > 25);    // about one in four, as U-8 and Popokarimu
    CHECK(hard.count(key) == 0);  // not his Nightmare before he was beaten as he is

    Run beaten(Shipped(), true, {"short:easy", "boss:uEm23"});
    int nightmares = 0;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        REQUIRE(beaten.Start(seed));
        const auto& layer = beaten.Layers()[3];
        if (layer.size() == 2 && layer[1].map_key == key) {
            ++nightmares;
            // His own Nightmare: rockets and the hunt from the first second.
            CHECK(layer[1].nightmare == std::vector<std::string>{std::string(nightmare::kOwn)});
        }
    }
    CHECK(nightmares > 20);
    const auto* own = Shipped()->economy().nightmare.OwnOf("uEm23");
    REQUIRE(own != nullptr);
    CHECK(own->tuning.at("rockets_from") == std::vector<double>{0.0});
    CHECK(own->tuning.at("hunt_from") == std::vector<double>{0.0});

    // Never in a daily run (everyone fights the same map), and the cemetery's key never where fan maps don't play.
    Run daily(Shipped(), true);
    const Status started = daily.h.rc.StartDailyRun("2026-12-25");
    INFO(started.message);
    REQUIRE(started.ok());
    for (const auto& layer : daily.Layers()) CHECK_FALSE(Has(layer, key));
}

TEST_CASE("Nemesis: the test switch makes him arena 4's simple boss whatever was beaten, with his mod", "[nemesis]") {
    const int key = Cfg().key;
    Run run(Shipped(), true, {});
    run.h.rc.SetNemesisTest(true);
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        REQUIRE(run.Start(seed));
        const auto& layer = run.Layers()[3];
        REQUIRE_FALSE(layer.empty());
        CHECK(layer[0].map_key == key);
    }
    Run plain(Shipped(), false, {});
    plain.h.rc.SetNemesisTest(true);
    REQUIRE(plain.Start(1));
    CHECK_FALSE(Has(plain.Layers()[3], key));
}

TEST_CASE("Nemesis: the cemetery is his arena where it plays, Public Assembly at night where it doesn't", "[nemesis]") {
    Run run(WithCemetery(), true, {});
    run.h.rc.SetNemesisTest(true);
    REQUIRE(run.Start(3));
    CHECK(run.Layers()[3][0].map_key == Cfg().fan_key);
    CHECK(run.h.rc.NemesisArena() == Cfg().fan_key);
}

TEST_CASE("Nemesis: his arena is fought at night in his mod's look, his numbers his fight's", "[nemesis]") {
    Run run(Shipped(), true, {});
    RunController& rc = run.h.rc;
    rc.SetNemesisTest(true);
    REQUIRE(run.Start(5));
    GoTo(rc, 3, 0);
    REQUIRE(rc.PlannedMapKey() == Cfg().key);
    const auto* look = rc.PlannedLook();
    REQUIRE(look != nullptr);
    CHECK(look->id == "night");
    const auto* mod = rc.PlannedModEnemy();
    REQUIRE(mod != nullptr);
    CHECK(mod->id == "nemesis");
    REQUIRE(rc.BeginArena(10.0).ok());
    const auto spawns = rc.DirectorTick(11.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);  // alone
    CHECK(spawns[0].unit_class == "uEm23");
    CHECK(spawns[0].boss);
    CHECK(spawns[0].hp == 4000);
    CHECK(spawns[0].mod_enemy.empty());  // the mod's 9,000 health, speed and armor are his champion's, not his
    // His gatling (MrPatriot's report "Nemesis Has no Gatling", 2026-12-28): the Gatling Majini's arm, which his arena's
    // roster gives him from the Missile Area's entry, and the stage loads with it.
    CHECK(spawns[0].arm == 0x7015D);
    CHECK(ProfileArm(EnemyProfile{1.0, spawns[0].fields}) == 0x7015D);

    // Without the mod's files his arena would be a Gatling Majini's: a resumed run goes to another boss of arena 4.
    rc.DirectorSpawned(spawns[0].ticket, "boss");
    KillEvent kill;
    kill.now = 60.0;
    kill.by_player = true;
    kill.enemy_id = "boss";
    kill.target_is_boss = true;
    REQUIRE(rc.OnEnemyKilled(kill).counted);
    REQUIRE(rc.CompleteArena(61.0).ok());
    // The length's win as U-8's or Popokarimu's is: with the Nightmares on, the simple one's ("short:easy"; the Nightmare's
    // opens Long), RunController::RecordBossBeaten.
    CHECK(rc.state().nightmares);
    CHECK(rc.profile().stats.bosses_beaten.count("short:easy") == 1);
    CHECK(rc.profile().stats.bosses_beaten.count("boss:uEm23") == 1);
}

TEST_CASE("Nemesis: a saved run gone on with without his mod or his map fights another boss there", "[nemesis]") {
    const int key = Cfg().key;
    Run run(WithCemetery(), true, {});
    run.h.rc.SetNemesisTest(true);
    REQUIRE(run.Start(7));
    REQUIRE(run.Layers()[3][0].map_key == Cfg().fan_key);
    REQUIRE(run.h.rc.SaveResumePoint("").ok());
    const Profile saved = run.h.rc.profile();
    {  // The cemetery taken out of mods\Maps: Public Assembly at night.
        test::Harness h(Shipped(), saved);
        h.rc.SetArenaPool(Pool(*Shipped()), 0);
        h.rc.SetInstalledEnemyMods({"nemesis"});
        REQUIRE(h.rc.ResumeRun().ok());
        CHECK(h.rc.state().run_map.layers[3][0].map_key == key);
    }
    {  // The mod gone: another of arena 4's bosses.
        test::Harness h(WithCemetery(), saved);
        h.rc.SetArenaPool(Pool(*WithCemetery()), 0);
        REQUIRE(h.rc.ResumeRun().ok());
        const auto& layer = h.rc.state().run_map.layers[3];
        CHECK_FALSE(Has(layer, key));
        CHECK_FALSE(Has(layer, Cfg().fan_key));
        const MapDef* m = Shipped()->FindMapByStage(layer[0].map_key);
        REQUIRE(m != nullptr);
        CHECK(m->boss);
    }
}

TEST_CASE("Nemesis: his achievements, as he is and as a Nightmare", "[nemesis][achievements]") {
    achievements::ArenaFacts f;
    f.boss = true;
    f.boss_key = "boss:uEm23";
    f.character = "chris";
    const StringSet feats = achievements::ArenaFeats(f);
    CHECK(feats.count("boss_beaten:uEm23") == 1);
    CHECK(feats.count("nightmare_boss:uEm23") == 0);
    f.nightmare_class = "uEm23";
    CHECK(achievements::ArenaFeats(f).count("nightmare_boss:uEm23") == 1);
    CHECK(achievements::KnownFeat("boss_beaten:uEm23"));
    CHECK_FALSE(achievements::KnownFeat("boss_beaten:"));
    // Not a boss arena: nothing.
    achievements::ArenaFacts plain;
    plain.boss_key = "boss:uEm23";
    CHECK(achievements::ArenaFeats(plain).count("boss_beaten:uEm23") == 0);
}

TEST_CASE("Nemesis: the loader refuses what would not work", "[nemesis]") {
    const auto with = [](const std::function<void(std::string&)>& change) {
        ContentSources src = ReadContentSources(test::ConfigDir());
        change(src.economy);
        return Content::LoadFromStrings(src);
    };
    const auto refused = [&](const char* from, const char* to, const char* says) {
        const ContentLoadResult r = with([&](std::string& e) {
            const auto at = e.find(from);
            REQUIRE(at != std::string::npos);
            e.replace(at, std::string(from).size(), to);
        });
        INFO(from << " -> " << to);
        REQUIRE_FALSE(r.ok());
        CHECK(std::any_of(r.errors.begin(), r.errors.end(), [&](const std::string& err) { return err.find(says) != std::string::npos; }));
    };
    refused("\"mod\": \"nemesis\"", "\"mod\": \"nobody\"", "no enemy_mods id");
    refused("\"key\": 128", "\"key\": 114", "already a map's");
    refused("\"length\": \"short\"", "\"length\": \"tiny\"", "no ladder length");
    refused("\"arena_name\": \"Public Assembly at Night\"", "\"arena_name\": \"Public Assembly\"", "another map's");
    refused("\"rocket_radius\": 350", "\"rocket_size\": 350", "unknown tuning");
    refused("\"fan_map\": \"fan_raccoon_cemetery\"", "\"fan_map\": \"fan_nowhere\"", "no fan_maps.known id");
    // His gatling is his class's home entry's (run_rosters.guests): without one he would come empty-handed.
    refused("\"uEm23\": 5,", "\"uEm2x\": 5,", "his weapon is its home map's entry's");
}

// ---- his fight (adapters/re5/src/nemesis_fight.h) -----------------------------------------------------------------------

TEST_CASE("Nemesis' fight: three acts by his knees, rockets from the second, the hunt and his rage in the third", "[nemesis]") {
    const MapBoss& boss = Cfg().boss;
    const nem::Tuning t = nem::TuningOf(boss);
    CHECK(t.rocketsFrom == 1);
    CHECK(t.rocketEvery == 10.0);
    CHECK(t.rocketEveryLast == 7.0);
    CHECK(t.aimSeconds == 2.0);
    CHECK(t.lockSeconds == 0.6);
    CHECK(t.huntFrom == 2);
    CHECK(t.huntLostSeconds == 6.0);
    CHECK(t.huntFar == 2000.0);
    CHECK(t.behindNear == 800.0);
    CHECK(t.behindFar == 1200.0);
    CHECK(t.huntEvery == 15.0);
    CHECK(t.rocketKnee);
    CHECK(t.supplyCase);
    CHECK(nem::LastAct(boss) == 2);
    // The act: the one before the knee while he is down on it, the next once he is up.
    CHECK(nem::ActOf(0, true) == 0);
    CHECK(nem::ActOf(0, false) == 1);
    CHECK(nem::ActOf(1, false) == 2);
    CHECK(nem::Armored(t, 0));
    CHECK_FALSE(nem::Armored(t, 1));
    CHECK_FALSE(nem::Rockets(t, 0));
    CHECK(nem::Rockets(t, 1));
    CHECK_FALSE(nem::Hunts(t, 1));
    CHECK(nem::Hunts(t, 2));
    CHECK(nem::Enraged(t, 2));
    CHECK_FALSE(nem::Enraged(t, 1));
    CHECK(nem::ActBanner(t, 0).empty());
    CHECK(nem::ActBanner(t, 1) == "ROCKETS");
    CHECK(nem::ActBanner(t, 2) == "THE HUNT");
    // His Nightmare: both from the start.
    MapBoss hunted = boss;
    for (const auto& [k, v] : Shipped()->economy().nightmare.OwnOf("uEm23")->tuning) hunted.tuning[k] = v;
    const nem::Tuning h = nem::TuningOf(hunted);
    CHECK(nem::Rockets(h, 0));
    CHECK(nem::Hunts(h, 0));
    CHECK(nem::ActBanner(h, 0) == "ROCKETS AND THE HUNT");
}

TEST_CASE("Nemesis' fight: a rocket aims 2 s, the last 0.6 s locked, every 10 s, every 7 s in his last act", "[nemesis]") {
    const nem::Tuning t = nem::TuningOf(Cfg().boss);
    nem::Rocket r;
    // Act 1: none.
    CHECK(nem::Advance(r, t, 0, 2, true, 0.0) == nem::RocketStep::None);
    CHECK(r.aim == nem::Aim::None);
    // Act 2 starts at 100 s: the first aim half a wait in.
    CHECK(nem::Advance(r, t, 1, 2, true, 100.0) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 1, 2, true, 104.9) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 1, 2, true, 105.0) == nem::RocketStep::Aim);
    CHECK(nem::Advance(r, t, 1, 2, true, 106.3) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 1, 2, true, 106.4) == nem::RocketStep::Lock);
    CHECK(nem::Advance(r, t, 1, 2, true, 106.9) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 1, 2, true, 107.0) == nem::RocketStep::Fire);
    // The next aim 10 s after the last began.
    CHECK(nem::Advance(r, t, 1, 2, true, 114.9) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 1, 2, true, 115.0) == nem::RocketStep::Aim);
    // He goes down mid-aim: dropped, and the next act starts its own wait.
    CHECK(nem::Advance(r, t, 1, 2, false, 115.5) == nem::RocketStep::Drop);
    CHECK(nem::Advance(r, t, 1, 2, false, 116.0) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 2, 2, true, 120.0) == nem::RocketStep::None);
    CHECK(nem::Advance(r, t, 2, 2, true, 123.5) == nem::RocketStep::Aim);  // half of 7 s
    CHECK(nem::Advance(r, t, 2, 2, true, 125.5) == nem::RocketStep::Lock);  // one step a tick, however long the tick
    CHECK(nem::Advance(r, t, 2, 2, true, 125.6) == nem::RocketStep::Fire);
    CHECK(nem::Advance(r, t, 2, 2, true, 125.7) == nem::RocketStep::None);
    // The blast: within 3.5 m across and 2.5 m up or down.
    CHECK(nem::BlastShare(t, {0, 0, 0}, {300, 0, 100}) == Catch::Approx(0.3));
    CHECK(nem::BlastShare(t, {0, 0, 0}, {340, 0, 100}) == 0.0);
    CHECK(nem::BlastShare(t, {0, 0, 0}, {100, 260, 0}) == 0.0);
}

TEST_CASE("a guest watching Nemesis or a landing spot counts even when a later guest looks away", "[nemesis][online]") {
    const auto tuning = nem::TuningOf(Cfg().boss);
    const int players = GENERATE(2, 3, 4);
    std::vector<std::uintptr_t> units{10, 20, 30, 40};
    units.resize(players);
    for (int watcher = 1; watcher < players; ++watcher) {
        const auto seen = [&](int looking) {
            return nem::SeenByGuest(units, 10, [&](std::size_t index) { return index == static_cast<std::size_t>(looking); });
        };
        CHECK_FALSE(seen(0)); // host camera checked separately
        nem::Hunt hunt;
        REQUIRE(seen(watcher));
        CHECK_FALSE(nem::HuntDue(hunt, tuning, 2, true, false, false, 1000, 0));
        CHECK_FALSE(nem::HuntDue(hunt, tuning, 2, true, false, seen(watcher), 1000, 6));
        CHECK_FALSE(nem::HuntDue(hunt, tuning, 2, true, false, false, 1000, 7));
        CHECK(nem::HuntDue(hunt, tuning, 2, true, false, false, 1000, 13));
        const std::vector<std::array<double, 3>> points{{0, 0, -1000}, {700, 0, -700}};
        CHECK(nem::BehindPoint(tuning, points, {0, 0, 0}, 0, 1, {!seen(watcher), true}) == 1);
    }
}

TEST_CASE("Nemesis' fight: lost 6 s or 20 m away in his hunt, he comes back behind a player out of view, once in 15 s", "[nemesis]") {
    const nem::Tuning t = nem::TuningOf(Cfg().boss);
    nem::Hunt h;
    // Before the hunt's act nothing, however lost.
    CHECK_FALSE(nem::HuntDue(h, t, 1, true, false, false, 5000.0, 0.0));
    CHECK_FALSE(nem::HuntDue(h, t, 2, true, false, false, 500.0, 10.0));
    CHECK_FALSE(nem::HuntDue(h, t, 2, true, false, false, 500.0, 15.9));
    CHECK(nem::HuntDue(h, t, 2, true, false, false, 500.0, 16.0));
    nem::Came(h, 16.0);
    // Seen again resets the count; far away counts at once, but not within 15 s of the last.
    CHECK_FALSE(nem::HuntDue(h, t, 2, true, false, true, 2500.0, 20.0));
    CHECK(nem::HuntDue(h, t, 2, true, false, true, 2500.0, 31.0));
    CHECK_FALSE(nem::HuntDue(h, t, 2, false, false, false, 2500.0, 60.0));  // down: never
    // His laser on a player holds him back, but the time he has been lost runs on (the second read: in his last act a rocket
    // comes every 7 s with 2 s of aim, so a clock started over by each aim never reached 6 s).
    nem::Hunt b;
    CHECK_FALSE(nem::HuntDue(b, t, 2, true, false, false, 500.0, 100.0));  // lost from 100 s
    CHECK_FALSE(nem::HuntDue(b, t, 2, true, true, false, 500.0, 105.0));   // his aim from 105 s
    CHECK_FALSE(nem::HuntDue(b, t, 2, true, true, false, 500.0, 106.5));   // lost 6.5 s, but aiming
    CHECK(nem::HuntDue(b, t, 2, true, false, false, 500.0, 107.0));        // the rocket gone: now
    CHECK_FALSE(nem::HuntDue(b, t, 2, true, true, false, 5000.0, 200.0));  // far away, but aiming

    // Where: 8 to 12 m from the player, out of view, the most behind them.
    const std::vector<std::array<double, 3>> points{
        {0, 0, 1000},    // straight ahead
        {0, 0, -1000},   // straight behind
        {700, 0, -700},  // behind, to the side
        {0, 0, -500},    // behind, too near
        {0, 500, -1000},  // behind, another floor
    };
    const std::array<float, 3> player{0, 0, 0};
    CHECK(nem::BehindPoint(t, points, player, 0.0f, 1.0f, {true, true, true, true, true}) == 1);
    CHECK(nem::BehindPoint(t, points, player, 0.0f, 1.0f, {true, false, true, true, true}) == 2);  // the one behind is seen
    CHECK(nem::BehindPoint(t, points, player, 0.0f, 1.0f, {true, false, false, true, true}) == -1);
}

TEST_CASE("Nemesis' fight: his act from the run's phases left, his line from his gun to a chest, cover takes the blast, his case beside him",
          "[nemesis]") {
    // Two knees: 0 before the first, still 0 on it, 1 up from it, 1 on the second, 2 up from that.
    CHECK(nem::ActFromLeft(2, 2, false) == 0);
    CHECK(nem::ActFromLeft(2, 1, true) == 0);
    CHECK(nem::ActFromLeft(2, 1, false) == 1);
    CHECK(nem::ActFromLeft(2, 0, true) == 1);
    CHECK(nem::ActFromLeft(2, 0, false) == 2);
    CHECK(nem::ActFromLeft(0, 0, false) == 0);
    CHECK(nem::ActFromLeft(2, 5, false) == 0);  // more left than he has: his first act
    // His gun, toward whom he aims; the line's end on their chest.
    CHECK(nem::GunPoint({0, 0, 0}, {1000, 0, 0}) == std::array<float, 3>{nem::kGunForward, nem::kGunHeight, 0});
    CHECK(nem::GunPoint({5, 0, 5}, {5, 0, 5}) == std::array<float, 3>{5, nem::kGunHeight, 5});
    CHECK(nem::ChestOf({1, 2, 3}) == std::array<float, 3>{1, 2 + nem::kChestHeight, 3});
    // His case: beside his feet, toward the nearest player (none: ahead on +z).
    const std::array<float, 3> player{0, 0, 500};
    CHECK(nem::CaseSpot({0, 0, 0}, &player) == std::array<float, 3>{0, 0, nem::kCaseOut});
    CHECK(nem::CaseSpot({0, 0, 0}, nullptr) == std::array<float, 3>{0, 0, nem::kCaseOut});
    // His armor's share (the shipped tuning): a hit in his first act takes 60%.
    CHECK(nem::TuningOf(Cfg().boss).armorShare == 0.6);
    CHECK(nem::Armored(nem::TuningOf(Cfg().boss), 0));
    CHECK_FALSE(nem::Armored(nem::TuningOf(Cfg().boss), 1));
}

TEST_CASE("Nemesis online: his arena is a key of its own that loads Public Assembly's stage, an online boss, START AT 4 with his mod",
          "[nemesis][online]") {
    const auto content = Shipped();
    om::RegisterCampaignAreas(*content);
    CHECK(om::LoadedStage(Cfg().key) == 114);
    CHECK(std::string(om::Name(Cfg().key)) == "Public Assembly at Night");
    CHECK(om::FromName("Public Assembly at Night") == Cfg().key);
    CHECK(om::FromName("Public Assembly (Campaign)") == 114);  // its own area keeps its name and key
    CHECK(om::FromWire(om::WireCode(Cfg().key)) == Cfg().key);
    CHECK(ob::SupportedOnline(Cfg().key));
    REQUIRE(ob::Find(Cfg().key) != nullptr);
    CHECK(std::string(ob::Find(Cfg().key)->unit_class) == "uEm23");
    const auto& eco = content->economy();
    const auto online = ob::SupportedStages();
    CHECK(sa::Fits(eco, 4, Cfg().key, online));
    CHECK_FALSE(sa::Fits(eco, 8, Cfg().key, online));
    CHECK_FALSE(sa::Fits(eco, 4, Cfg().key, {103, 304}));  // not an online boss there
    const auto has = [](const std::vector<sa::Choice>& cs, sa::Choice c) { return std::count(cs.begin(), cs.end(), c); };
    const auto plain = sa::Choices(eco, online);
    CHECK(has(plain, {4, Cfg().key}) == 0);
    const auto with = sa::Choices(eco, online, true);
    CHECK(has(with, {4, Cfg().key}) == 1);
    CHECK(has(with, {4, Cfg().key, true}) == 1);
    CHECK(with.size() == plain.size() + 2);
}

TEST_CASE("Nemesis online: the host's session opens at him (START AT 4) with his mod, his Nightmare too",
          "[nemesis][online]") {
    const auto content = Shipped();
    om::RegisterCampaignAreas(*content);
    const auto session = [&](bool mod, bool test) {
        auto host = std::make_unique<rmre5::online_run::HostSession>(content, Profile{}, Capabilities::All());
        REQUIRE(host->SetArenaPool(om::ArenaPool(*content)).ok());
        REQUIRE(host->AllowOnlyClasses({"uEm10", "uEm23"}).ok());
        REQUIRE(host->SetChampions(true).ok());
        REQUIRE(host->SetBosses(ob::SupportedStages()).ok());
        if (mod) host->SetInstalledEnemyMods({"nemesis"});
        host->SetNemesisTest(test);
        return host;
    };
    for (const bool nightmare : {false, true}) {
        INFO("nightmare " << nightmare);
        auto host = session(true, true);
        REQUIRE(host->SetStartAt(4, Cfg().key, nightmare).ok());
        const Status started = host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, Cfg().key, 1.0, "short");
        INFO(started.message);
        REQUIRE(started.ok());
        const RunController& run = *host->controller();
        CHECK(run.state().arena_index == 4);
        REQUIRE(host->Boss() != nullptr);
        CHECK(host->Boss()->unit_class == "uEm23");
        CHECK(host->Boss()->hp == 4000);
        REQUIRE(run.PlannedModEnemy() != nullptr);
        CHECK(run.PlannedModEnemy()->id == "nemesis");  // each PC wears his look when its own folder has it
        CHECK((host->Nightmare() != nullptr) == nightmare);
        const nem::Tuning t = nem::TuningOf(*host->Boss());
        CHECK(t.rocketsFrom == (nightmare ? 0 : 1));
        CHECK(t.huntFrom == (nightmare ? 0 : 2));
    }
    // Without the switch too: START AT's plan counts arena 4's easy boss beaten (online_start_at::PlanProfile), so he is offered.
    {
        auto host = session(true, false);
        REQUIRE(host->SetStartAt(4, Cfg().key, false).ok());
        CHECK(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, Cfg().key, 1.0, "short").ok());
    }
    // Without his mod no run opens at him.
    auto bare = session(false, true);
    if (bare->SetStartAt(4, Cfg().key, false).ok())
        CHECK_FALSE(bare->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, Cfg().key, 1.0, "short").ok());
}

TEST_CASE("Nemesis fires beyond a clean dodge until the next player or wall", "[nemesis][flight]") {
    namespace r = rmre5::rocket;
    const r::Point gun{0,100,0}, lock{0,100,1500};
    r::Bodies players{};
    players[0] = r::Point{0,0,1500};
    players[3] = r::Point{0,0,2450};
    auto shot = r::Launch(gun,lock,players);
    CHECK(shot.Next(0) == gun);
    CHECK(shot.Next(0.6f) == lock);
    players[0] = r::Point{90,0,1500};
    CHECK_FALSE(r::Advance(shot,shot.Next(0.3f),players,{}));
    CHECK_FALSE(r::Advance(shot,shot.Next(0.35f),players,{}));
    REQUIRE(shot.active);
    CHECK(shot.nose[2] > lock[2]);
    auto hit = r::Advance(shot,shot.Next(0.4f),players,r::Point{0,100,2600});
    REQUIRE(hit);
    CHECK(hit->seat == 3);
    CHECK(std::fabs(hit->at[2] - (2450-r::kRadius)) < 0.1f);
    CHECK_FALSE(shot.active);
    CHECK_FALSE(r::Advance(shot,shot.Next(0.2f),players,{}));
}

TEST_CASE("Nemesis first contact, frame gaps, cover and missed shots", "[nemesis][flight]") {
    namespace r = rmre5::rocket;
    const r::Point gun{0,100,0}, lock{0,100,1500};
    r::Bodies bodies{};
    bodies[0] = r::Point{0,0,1500};
    bodies[1] = r::Point{0,0,650};
    auto shot = r::Launch(gun,lock,bodies);
    SECTION("standing player closest to the barrel wins even across one long tick") {
        const auto hit = r::Advance(shot, shot.Next(1),bodies,{});
        REQUIRE(hit);
        CHECK(hit->seat == 1);
    }
    SECTION("scenery and the target are on the same step, surface first") {
        CHECK_FALSE(r::Advance(shot,{0,100,595},bodies,{}));
        auto hit = r::Advance(shot,{0,100,750},bodies,r::Point{0,100,598});
        REQUIRE(hit);
        CHECK(hit->seat == -1);
        CHECK(hit->at[2] < 598);
        CHECK(hit->at[2] > 590);
    }
    SECTION("a player can run through the shot between samples") {
        bodies[1] = r::Point{-100,0,125};
        shot = r::Launch(gun,lock,bodies);
        bodies[1] = r::Point{100,0,125};
        auto hit = r::Advance(shot,shot.Next(0.1f),bodies,{});
        REQUIRE(hit);
        CHECK(hit->seat == 1);
    }
    SECTION("no collision on the floor above and no imaginary target at range") {
        bodies[0] = r::Point{0,260,1500};
        bodies[1].reset();
        shot = r::Launch(gun,lock,bodies);
        for (int i=0; i<500 && shot.active; ++i) {
            REQUIRE_FALSE(r::Advance(shot,shot.Next(1.0f/60),bodies,{}));
        }
        CHECK_FALSE(shot.active);
        CHECK(shot.nose[2] >= r::kLimit - 0.1f);
    }
    SECTION("a point-blank body or an overhead strike still counts") {
        const r::Point close{0,100,40};
        const auto muzzle = r::Muzzle(gun,close);
        CHECK(muzzle[2] < close[2]);
        CHECK(r::Launch(muzzle,close,{}).axis[2] > 0.99f);
        CHECK(r::Entry({0,90,0},{0,90,1},{},{}) == 0);
        CHECK(r::Entry({0,210,0},{0,160,0},{},{}) < 1);
        CHECK(r::Entry({33,90,0},{33,90,300},{0,0,160},{0,0,160}) > 1);
    }
}

TEST_CASE("the launch tube and rocket point down the same axis in every quadrant", "[nemesis][flight]") {
    namespace r = rmre5::rocket;
    for (r::Point v : {r::Point{0,0,1},{1,0,0},{0,0,-1},{0,1,0},{-1,2,-3}}) {
        const auto dir = r::Direction({},v);
        const auto [x,y,z,w] = r::Rotation(dir);
        const r::Point nose{2*(x*z+w*y),2*(y*z-w*x),1-2*(x*x+y*y)};
        CHECK(r::Length(r::Minus(nose,dir)) < 0.0001f);
    }
}
