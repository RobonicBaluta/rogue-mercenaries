// Nightmare bosses (rm/nightmare.h, EconomyConfig::Nightmare; the Boss Alternative workshop, desk boss-alternative, answered
// 2026-12-17, https://claude.ai/artifact/6J56GRnUe4pR9QsgNJAEgo): each boss arena of an offline run offers two different
// bosses of its length, drawn alike, one as it is and one a Nightmare (its own difficulty or a mutator). The Nightmare shows
// once the arena's boss was beaten, and is the length's hard win; it pays more, a key and a pick of run-only perks.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/achievements.h"
#include "rm/director.h"
#include "rm/nightmare.h"
#include "rm/run_controller.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;

namespace {

std::shared_ptr<const Content> Shipped() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

std::vector<int> Pool(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation || m.boss) out.push_back(m.stage);
    }
    return out;
}

const char* kWho = "chris";
// No player position: a boss that waits for the player near its spawn (Uroboros Mkono's) comes at once.
const std::optional<std::array<double, 3>> kNoOne;

struct Run {
    test::Harness h;
    explicit Run(std::set<std::string> beaten, RunControllerOptions* online = nullptr)
        : h(Shipped(), [&] {
              Profile p;
              for (const std::string& b : beaten) p.stats.bosses_beaten.insert(b);
              return p;
          }()) {
        (void)online;
        h.rc.SetArenaPool(Pool(*Shipped()), 0);
    }
    bool Start(std::uint64_t seed, const char* length) {
        (void)h.rc.AbandonRun(0.0);
        (void)h.rc.EndRun();
        const Status s = h.rc.StartRun(kWho, seed, "", length);
        UNSCOPED_INFO("seed " << seed << " " << length << ": " << s.message);
        return s.ok();
    }
    const std::vector<std::vector<RunMapNode>>& Layers() { return h.rc.state().run_map.layers; }
};

// Sends the run to the node (layer, index) as if it had been chosen on the way there.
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

// A run's seed whose boss arena at `layer` has the Nightmare `pick` accepts (node 1, or node 0 when it stands alone).
template <typename Pick>
std::uint64_t SeedWhere(Run& run, const char* length, std::size_t layer, Pick pick) {
    for (std::uint64_t seed = 1; seed <= 600; ++seed) {
        if (!run.Start(seed, length)) continue;
        const auto& nodes = run.Layers()[layer];
        const RunMapNode& n = nodes.back();
        if (!n.nightmare.empty() && pick(n)) return seed;
    }
    FAIL("no seed fits");
    return 0;
}

int ClassKey(const char* unit_class) {
    for (const MapDef& m : Shipped()->maps()) {
        if (m.boss && m.boss->unit_class == unit_class) return m.stage;
    }
    return -1;
}

// Plays the regular arena of `layer` (a node of it that is no "?" stop) and goes to the route choice after it.
void PlayRegular(RunController& rc, std::size_t layer, double t) {
    const auto& nodes = rc.state().run_map.layers[layer];
    std::size_t n = 0;
    while (n + 1 < nodes.size() && nodes[n].stop) ++n;
    GoTo(rc, layer, n);
    rc.SetMapStage(-1);  // no director: its kills count as they come
    REQUIRE(rc.BeginArena(t).ok());
    test::KillN(rc, rc.RemainingEnemies(), t + 1.0);
    REQUIRE(rc.CompleteArena(t + 30.0).ok());
    REQUIRE(rc.ContinueToRewards().ok());
    REQUIRE(rc.ChooseReward(0).ok());
    REQUIRE(rc.LeaveShop().ok());
    REQUIRE(rc.phase() == Phase::RouteSelection);
}

struct Fight {
    std::vector<SpawnRequest> spawns;  // all it asked for
    Result<ArenaResult> result = Result<ArenaResult>(Status::Error(ErrorCode::WrongPhase, "not played"));
};

// Plays the boss arena at (layer, node): each boss and second boss killed as it comes (its crew, escort and hunter left
// standing), then the arena completed.
Fight PlayBoss(RunController& rc, std::size_t layer, std::size_t node, double t, const std::set<std::string>& missing = {}) {
    GoTo(rc, layer, node);
    REQUIRE(rc.BeginArena(t).ok());
    for (const std::string& c : missing) rc.DirectorClassUnavailable(c);
    Fight f;
    for (int tick = 0; tick < 40 && !rc.IsArenaComplete(); ++tick) {
        const double now = t + 1.0 + tick;
        for (const SpawnRequest& r : rc.DirectorTick(now, kNoOne)) {
            const std::string id = "u" + std::to_string(r.ticket);
            rc.DirectorSpawned(r.ticket, id);
            f.spawns.push_back(r);
            if (!r.boss && !r.second_boss) continue;
            KillEvent kill;
            kill.now = now + 0.5;
            kill.by_player = true;
            kill.enemy_id = id;
            kill.target_is_boss = true;
            REQUIRE(rc.OnEnemyKilled(kill).counted);
        }
    }
    REQUIRE(rc.IsArenaComplete());
    f.result = rc.CompleteArena(t + 60.0);
    REQUIRE(f.result.ok());
    return f;
}

}  // namespace

TEST_CASE("Nightmares: the shipped numbers are the user's answers", "[nightmare]") {
    const auto c = Shipped();
    const EconomyConfig::Nightmare& n = c->economy().nightmare;
    REQUIRE(n.enabled);
    CHECK(n.name == "Nightmare");  // name "nightmare"
    std::vector<std::string> ids;
    for (const auto& m : n.mutators) ids.push_back(m.id);
    // m-swift, m-burn, m-vamp, m-escort, m-rage, m-hunt yes; m-dark, m-armor, m-regen no.
    CHECK(ids == std::vector<std::string>{"swift", "burning", "vampiric", "escort", "last_stand", "hunter"});
    CHECK(n.Find("swift")->never.count("uEm42") == 1);  // never on Aheri
    CHECK(n.swift_speed == Catch::Approx(1.35));
    CHECK(n.burn_seconds == Catch::Approx(3.0));
    CHECK(n.escort_count == 4);
    CHECK(n.escort_at == std::vector<double>{0.66, 0.33});
    CHECK(n.last_stand_at == Catch::Approx(0.33));
    CHECK(n.last_stand_speed == Catch::Approx(1.35));
    CHECK(n.hunter_class == "uEm20");
    // t-u8 lickers, t-pop pair, t-ahe crew, cwho gunner, cweak q75, cend both, t-uwe second; t-uro and t-mko a mutator.
    const auto* u8 = n.OwnOf("uEm43");
    REQUIRE(u8 != nullptr);
    CHECK(u8->crew_class == "uEm32");
    // The Nightmare U-8 rework workshop (2026-12-28): clock, two, full health (the game's), U-8 fights on, nothing more; their
    // ammo, and a pounce that can't finish you.
    CHECK(u8->crew_alive == 2);
    CHECK(u8->crew_packs);
    CHECK(u8->crew_first == Catch::Approx(40.0));
    CHECK(u8->crew_refill == Catch::Approx(40.0));
    CHECK(u8->crew_paid == 12);
    CHECK(u8->crew_line == "Something crawls in the vents.");
    CHECK(u8->crew_warn == Catch::Approx(5.0));
    CHECK_FALSE(u8->crew_finish);
    const auto* pop = n.OwnOf("uEm44");
    REQUIRE(pop != nullptr);
    CHECK(pop->second_class == "uEm44");
    CHECK(pop->second_hp == Catch::Approx(0.6));
    CHECK(pop->left_speed == Catch::Approx(1.0));
    const auto* aheri = n.OwnOf("uEm42");
    REQUIRE(aheri != nullptr);
    CHECK(aheri->crew_class == "uEm14");
    CHECK(aheri->crew_alive == 4);
    CHECK(aheri->crew_ammo == Catch::Approx(0.5));  // "drop ammo"
    CHECK_FALSE(aheri->crew_packs);  // one back 8 s after one falls, as before
    CHECK(aheri->crew_finish);
    CHECK(u8->crew_ammo == Catch::Approx(0.5));  // p-ammo "do": half a shop bundle, as Aheri's
    const auto* jill = n.OwnOf("uEm84");
    REQUIRE(jill != nullptr);
    CHECK(jill->second_class == "uEm83");
    CHECK(jill->second_hp == Catch::Approx(0.75));
    CHECK(jill->second_damage == Catch::Approx(0.75));
    CHECK(jill->left_speed == Catch::Approx(1.35));
    CHECK(jill->second_tint == "clone");  // the config's `true`: violet
    CHECK(jill->second_after.empty());     // with her
    CHECK(pop->second_tint.empty());
    // The Nightmare Jill workshop (2026-12-18): flinch "jill" (her rule for the clone too), role "gunner", every team move "do".
    CHECK(jill->SecondTuning("flinch_only_explosives", 0.0) == 1.0);
    CHECK(jill->SecondTuning("armor_every", 0.0) == 3.0);
    CHECK(jill->SecondTuning("gunner", 0.0) == 1.0);
    CHECK(jill->SecondTuning("range_near", 0.0) == 600.0);
    CHECK(jill->SecondTuning("range_far", 0.0) == 1200.0);
    CHECK(jill->SecondTuning("kick_range", 0.0) == 200.0);
    CHECK(jill->SecondTuning("fire_every", 0.0) == 1.5);  // the pause after each burst: a burst every 2 s or so
    CHECK(jill->SecondTuning("idle_max", 0.0) == 1.5);
    for (const char* team : {"cover_every", "finisher_range", "guard_every", "crossfire_every", "split_players", "pincer_every"}) {
        INFO(team);
        CHECK(jill->SecondTuning(team, 0.0) > 0.0);
    }
    CHECK(jill->SecondTuning("crossfire_every", 0.0) == 20.0);
    CHECK(pop->second_tuning.empty());  // the second Popokarimu: the game's own
    const auto* wesker = n.OwnOf("uEm82");
    REQUIRE(wesker != nullptr);
    CHECK(wesker->tuning.at("second_form_at") == std::vector<double>{1.0});
    CHECK(wesker->tuning.at("rage_every") == std::vector<double>{30.0});
    CHECK(n.OwnOf("uEm40") == nullptr);
    CHECK(n.OwnOf("uEm41") == nullptr);
    // El Gigante (the Nightmare El Gigante workshop, 2026-12-23): "two", "climb", "part" (60%, one mark at half, one climb),
    // "ash".
    const auto* giant = n.OwnOf("uEm45");
    REQUIRE(giant != nullptr);
    CHECK(giant->second_class == "uEm45");
    CHECK(giant->second_hp == Catch::Approx(0.6));
    CHECK(giant->second_tint == "ash");
    CHECK(giant->second_after == "climb");
    CHECK(giant->SecondTuning("shot_share", 0.0) == Catch::Approx(0.5));
    CHECK(giant->SecondTuning("cut_share", 0.0) == Catch::Approx(0.5));
    CHECK(giant->crew_class.empty());
    // pay "perk": epic or better, x1.5 Naira, a key, three run-only perks; stack "endless"; p-late from 24.
    CHECK(n.pay.reward_mult == Catch::Approx(1.5));
    CHECK(n.pay.floor == "epic");
    CHECK(n.pay.keys == 1);
    CHECK(n.pay.run_perks == 3);
    CHECK(n.mixed_after == 13);
    CHECK(n.only_from == 24);
}

TEST_CASE("Nightmares: a boss arena offers two different bosses of its length, each as likely, the Nightmare once its boss fell",
          "[nightmare]") {
    // Nothing beaten: one boss at arena 4, any of the three.
    Run fresh({});
    std::map<int, int> alone;
    for (std::uint64_t seed = 1; seed <= 300; ++seed) {
        REQUIRE(fresh.Start(seed, "short"));
        REQUIRE(fresh.Layers()[3].size() == 1);
        CHECK(fresh.Layers()[3][0].nightmare.empty());
        ++alone[fresh.Layers()[3][0].map_key];
    }
    CHECK(alone.size() == 3);
    for (const int key : {103, 304, 108}) CHECK(alone[key] > 70);
    // Its boss beaten once (any of them, or a hard one before there were Nightmares): two, the second a Nightmare.
    for (const char* beaten : {"short:easy", "short:hard"}) {
        Run open({beaten});
        std::map<int, int> simple, hard;
        for (std::uint64_t seed = 1; seed <= 300; ++seed) {
            REQUIRE(open.Start(seed, "short"));
            const auto& layer = open.Layers()[3];
            REQUIRE(layer.size() == 2);
            CHECK(layer[0].map_key != layer[1].map_key);
            CHECK(layer[0].nightmare.empty());
            REQUIRE_FALSE(layer[1].nightmare.empty());
            ++simple[layer[0].map_key];
            ++hard[layer[1].map_key];
            // Its own difficulty, else one mutator (no second one before arena 14 of an endless run), one it can have.
            const MapDef* m = Shipped()->FindMapByStage(layer[1].map_key);
            const auto* own = Shipped()->economy().nightmare.OwnOf(m->boss->unit_class);
            CHECK(layer[1].nightmare == (own != nullptr ? std::vector<std::string>{"own"} : layer[1].nightmare));
            CHECK(layer[1].nightmare.size() == 1);
            for (const RunMapNode& n : open.Layers()[2]) CHECK(n.next == std::vector<int>{0, 1});
        }
        for (const int key : {103, 304, 108}) {
            CHECK(simple[key] > 70);
            CHECK(hard[key] > 70);
        }
    }
    // The same seed, the same arena.
    Run a({"short:easy"}), b({"short:easy"});
    REQUIRE(a.Start(77, "short"));
    REQUIRE(b.Start(77, "short"));
    CHECK(a.Layers()[3][0].map_key == b.Layers()[3][0].map_key);
    CHECK(a.Layers()[3][1].nightmare == b.Layers()[3][1].nightmare);
}

TEST_CASE("Nightmares: what makes one is drawn for its boss: never two speed-ups, never one it can't have", "[nightmare]") {
    const EconomyConfig::Nightmare& cfg = Shipped()->economy().nightmare;
    std::map<std::string, int> seen;
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        Rng rng(seed);
        const auto uro = nightmare::DrawTraits(cfg, rng, "uEm40", false);
        REQUIRE(uro.size() == 1);
        ++seen[uro[0]];
        // Past arena 13 of an endless run, a mutator more (stack "endless"): never Swift and Last stand together.
        const auto mixed = nightmare::DrawTraits(cfg, rng, "uEm41", true);
        REQUIRE(mixed.size() == 2);
        CHECK(mixed[0] != mixed[1]);
        CHECK_FALSE((nightmare::Has(mixed, "swift") && nightmare::Has(mixed, "last_stand")));
        const auto wesker = nightmare::DrawTraits(cfg, rng, "uEm82", true);
        REQUIRE(wesker.size() == 2);
        CHECK(wesker[0] == "own");
        CHECK(wesker[1] != "escort");  // the Volcano has one spawn point
        CHECK(wesker[1] != "hunter");
        CHECK(nightmare::DrawTraits(cfg, rng, "uEm84", false) == std::vector<std::string>{"own"});
    }
    CHECK(seen.size() == 6);
    for (const auto& [id, n] : seen) CHECK(n > 30);
    // Its words.
    CHECK(nightmare::Name(cfg, "Jill") == "Nightmare Jill");
    CHECK(nightmare::Text(cfg, "uEm84", {"own"}) == "A clone fights beside her, and both have to fall. The one left goes 35% faster.");
    CHECK(nightmare::MutatorNames(cfg, {"own", "burning"}) == std::vector<std::string>{"Burning"});
    CHECK(nightmare::Classes(cfg, "uEm84", {"own"}) == std::vector<std::string>{"uEm83"});
    CHECK(nightmare::Classes(cfg, "uEm40", {"escort", "hunter"}) == std::vector<std::string>{"uEm10", "uEm20"});
    // From arena 24 of an endless run only the Nightmare (p-late): one of those that can be one.
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        Rng rng(seed);
        const nightmare::Offer o = nightmare::DrawOffer(rng, {103, 506, 304}, {103, 304}, true, true);
        CHECK(o.simple == -1);
        CHECK((o.hard == 103 || o.hard == 304));
    }
}

TEST_CASE("Nightmares: the daily offers both to everyone, the same for all", "[nightmare][daily]") {
    Run nobody({});
    int bossLayers = 0;
    for (const char* date : {"2026-12-17", "2026-12-18", "2026-12-19", "2026-12-20"}) {
        (void)nobody.h.rc.AbandonRun(0.0);
        (void)nobody.h.rc.EndRun();
        const Status s = nobody.h.rc.StartDailyRun(date);
        INFO(s.message);
        REQUIRE(s.ok());
        for (const auto& layer : nobody.Layers()) {
            const MapDef* m = Shipped()->FindMapByStage(layer.front().map_key);
            if (m == nullptr || !m->boss) continue;
            ++bossLayers;
            REQUIRE(layer.size() == 2);
            CHECK_FALSE(layer[1].nightmare.empty());
        }
    }
    CHECK(bossLayers >= 4);
}

TEST_CASE("Nightmares: beaten, it is the length's hard win and pays more; any other boss is its easy one", "[nightmare]") {
    // A simple U-8 (a hard boss before) is the easy win now.
    {
        Run run({"short:easy", "short:hard"});
        std::uint64_t seed = 0;
        for (std::uint64_t s = 1; s <= 300 && seed == 0; ++s) {
            if (run.Start(s, "long") && run.Layers()[3][0].map_key == 304) seed = s;
        }
        REQUIRE(seed != 0);
        REQUIRE(run.Start(seed, "long"));
        const Fight f = PlayBoss(run.h.rc, 3, 0, 10.0);
        CHECK(f.result.value().nightmare.empty());
        CHECK(run.h.rc.state().ladder_beaten == std::vector<std::string>{"short:easy"});
        CHECK(run.h.rc.state().nightmare_owed == 0);
    }
    // Nightmare Uroboros (a mutator): short:hard, its key, a pick of run-only perks after an Epic-or-better reward.
    Run longRun({"short:easy", "short:hard"});
    const std::uint64_t s2 = SeedWhere(longRun, "long", 3, [](const RunMapNode& n) {
        return n.map_key == 103 && !nightmare::Has(n.nightmare, nightmare::kHunter) && !nightmare::Has(n.nightmare, nightmare::kEscort);
    });
    REQUIRE(longRun.Start(s2, "long"));
    RunController& rc = longRun.h.rc;
    const int keysBefore = rc.state().keys;
    GoTo(rc, 3, 1);
    REQUIRE(rc.BeginArena(10.0).ok());
    REQUIRE(rc.Nightmare() != nullptr);
    CHECK(rc.Nightmare()->name == "Nightmare Uroboros");
    CHECK(rc.Nightmare()->mutators.size() == 1);
    CHECK(rc.RemainingEnemies() == 1);
    const auto spawns = rc.DirectorTick(11.0, kNoOne);
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].boss);
    rc.DirectorSpawned(spawns[0].ticket, "boss");
    KillEvent kill;
    kill.now = 20.0;
    kill.by_player = true;
    kill.enemy_id = "boss";
    kill.target_is_boss = true;
    const KillOutcome paid = rc.OnEnemyKilled(kill);
    REQUIRE(paid.counted);
    const Result<ArenaResult> r = rc.CompleteArena(60.0);
    REQUIRE(r.ok());
    CHECK(r.value().nightmare == "Nightmare Uroboros");
    CHECK(rc.state().ladder_beaten == std::vector<std::string>{"short:hard"});
    CHECK(rc.profile().stats.bosses_beaten.count("nightmare:uEm40") == 1);
    CHECK(rc.state().keys == keysBefore + 1);
    // Its reward: the best at least Epic.
    REQUIRE(rc.ContinueToRewards().ok());
    const auto& offer = rc.state().reward_offer;
    REQUIRE_FALSE(offer.empty());
    const auto best = std::max_element(offer.begin(), offer.end(), [](const RewardChoice& a, const RewardChoice& b) {
        return RarityIndex(a.rarity) < RarityIndex(b.rarity);
    });
    CHECK(RarityIndex(best->rarity) >= RarityIndex(Rarity::Epic));
    REQUIRE(rc.ChooseReward(0).ok());
    // Then three run-only perks to pick from, not rerolled, kept in the save.
    REQUIRE(rc.phase() == Phase::RewardSelection);
    CHECK(rc.Snapshot(61.0).nightmare_pick);
    REQUIRE(rc.state().reward_offer.size() == 3);
    for (const RewardChoice& c : rc.state().reward_offer) {
        REQUIRE(c.kind == RewardKind::Perk);
        const PerkDef* p = Shipped()->FindPerk(c.perk_id);
        REQUIRE(p != nullptr);
        CHECK(p->run_only);
    }
    const_cast<RunState&>(rc.state()).reroll_tokens = 3;
    CHECK_FALSE(rc.RerollReward().ok());
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(rc.state()), back).ok());
    CHECK(back.nightmares);
    CHECK(back.nightmare_picking == 1);
    CHECK(back.results.back().nightmare == "Nightmare Uroboros");
    CHECK(back.run_map.layers[3][1].nightmare == rc.state().run_map.layers[3][1].nightmare);
    const std::string perk = rc.state().reward_offer[0].perk_id;
    const Status chose = rc.ChooseReward(0);
    INFO(chose.message);
    REQUIRE(chose.ok());
    CHECK(rc.state().perks.count(perk) == 1);
    CHECK(rc.phase() == Phase::Shop);
    CHECK(rc.state().nightmare_picking == 0);
    CHECK(rc.state().nightmare_owed == 0);
}

TEST_CASE("Nightmares: on the run's last arena it pays the run's Credits half again, as no reward follows", "[nightmare]") {
    Run run({"short:easy"});
    const std::uint64_t seed = SeedWhere(run, "short", 3, [](const RunMapNode& n) { return n.map_key == 103; });
    REQUIRE(run.Start(seed, "short"));
    RunController& rc = run.h.rc;
    const int keys = rc.state().keys;
    const Fight f = PlayBoss(rc, 3, 1, 10.0);
    const ArenaResult& r = f.result.value();
    REQUIRE_FALSE(r.nightmare.empty());
    REQUIRE(r.nightmare_credits > 0);
    const double before = static_cast<double>(rc.state().credits_pending - r.nightmare_credits);
    CHECK(static_cast<double>(r.nightmare_credits) == Catch::Approx(before * 0.5).margin(1.0));
    CHECK(rc.state().keys == keys);
    CHECK(rc.state().nightmare_owed == 0);
    CHECK(rc.state().ladder_beaten == std::vector<std::string>{"short:hard"});
}

TEST_CASE("Nightmare Jill: her clone beside her at 75% of her health, both have to fall; one that can't come is written off",
          "[nightmare]") {
    for (const bool missing : {false, true}) {
        Run run({"short:easy", "short:hard", "long:easy"});
        const std::uint64_t seed = SeedWhere(run, "long", 7, [](const RunMapNode& n) { return n.map_key == 309; });
        REQUIRE(run.Start(seed, "long"));
        RunController& rc = run.h.rc;
        GoTo(rc, 7, 1);
        REQUIRE(rc.BeginArena(10.0).ok());
        REQUIRE(rc.Nightmare() != nullptr);
        CHECK(rc.Nightmare()->name == "Nightmare Jill");
        REQUIRE(rc.Nightmare()->own != nullptr);
        CHECK(rc.RemainingEnemies() == 2);
        CHECK(rc.PlannedNightmareClasses() == std::vector<std::string>{"uEm83"});
        if (missing) rc.DirectorClassUnavailable("uEm83");
        std::vector<SpawnRequest> all;
        for (int tick = 0; tick < 4; ++tick) {
            for (const SpawnRequest& s : rc.DirectorTick(11.0 + tick, kNoOne)) {
                rc.DirectorSpawned(s.ticket, s.boss ? "jill" : "clone");
                all.push_back(s);
            }
        }
        if (missing) {
            REQUIRE(all.size() == 1);
            CHECK(rc.NightmareSecond() == Director::SecondBoss::Gone);
            CHECK(rc.RemainingEnemies() == 1);
        } else {
            REQUIRE(all.size() == 2);
            const auto clone = std::find_if(all.begin(), all.end(), [](const SpawnRequest& s) { return s.second_boss; });
            REQUIRE(clone != all.end());
            CHECK(clone->unit_class == "uEm83");
            CHECK(clone->break_in_name == "Jill's Clone");
            CHECK(clone->hp == static_cast<int>(std::lround(11250 * 1.3)));  // 75% of 15,000, the long length's x1.3
            CHECK(rc.director()->SecondBossHp() == clone->hp);
            CHECK(rc.NightmareSecond() == Director::SecondBoss::Standing);
            // The clone first: Jill still stands.
            KillEvent k;
            k.now = 20.0;
            k.by_player = true;
            k.enemy_id = "clone";
            REQUIRE(rc.OnEnemyKilled(k).counted);
            CHECK_FALSE(rc.IsArenaComplete());
            CHECK(rc.NightmareSecond() == Director::SecondBoss::Fallen);
        }
        KillEvent k;
        k.now = 30.0;
        k.by_player = true;
        k.enemy_id = "jill";
        REQUIRE(rc.OnEnemyKilled(k).counted);
        REQUIRE(rc.IsArenaComplete());
        const Result<ArenaResult> r = rc.CompleteArena(60.0);
        REQUIRE(r.ok());
        CHECK(r.value().nightmare == "Nightmare Jill");
        CHECK(rc.state().ladder_beaten == std::vector<std::string>{"long:hard"});
    }
}

TEST_CASE("Nightmares: its pay is its own arena's, not a \"?\" stop's right after it", "[nightmare]") {
    Run run({"short:easy", "short:hard"});
    const std::uint64_t seed = SeedWhere(run, "long", 3, [](const RunMapNode&) { return true; });
    REQUIRE(run.Start(seed, "long"));
    RunController& rc = run.h.rc;
    const Fight f = PlayBoss(rc, 3, run.Layers()[3].size() - 1, 10.0);
    REQUIRE_FALSE(f.result.value().nightmare.empty());
    CHECK(rc.NightmareNow());  // its results
    REQUIRE(rc.ContinueToRewards().ok());
    CHECK(rc.NightmareNow());  // its reward
    // The route chosen to the next layer's node (a stop pays there before it counts as an arena: the arena still the
    // Nightmare's, its result the last).
    GoTo(rc, 4, 0);
    REQUIRE(rc.state().arena_index == f.result.value().arena);
    CHECK_FALSE(rc.NightmareNow());
}

// The Nightmare U-8 rework workshop (desk nightmare-u-8-is-just-too-annoying-licke, answered 2026-12-28; the ask: "Nightmare
// U-8 is just too annoying, lickers instantly spawn and give you no room to breath"): packs on a clock, two a pack, none at the
// start, the first 40 s in, the next 40 s after the last of a pack fell, for as long as U-8 stands.
namespace {
// A Nightmare with its own crew, at the long run's boss arena `layer` on the map of stage `mapKey`.
struct CrewFight {
    Run run;
    RunController& rc;
    std::string crewClass, bossId;
    std::vector<std::string> crew;
    CrewFight(std::set<std::string> beaten, std::size_t layer, int mapKey, std::string cls, std::string boss)
        : run(std::move(beaten)), rc(run.h.rc), crewClass(std::move(cls)), bossId(std::move(boss)) {
        const std::uint64_t seed = SeedWhere(run, "long", layer, [mapKey](const RunMapNode& n) { return n.map_key == mapKey; });
        REQUIRE(run.Start(seed, "long"));
        GoTo(rc, layer, 1);
    }
    int Tick(double now) {
        int came = 0;
        for (const SpawnRequest& s : rc.DirectorTick(now, kNoOne)) {
            const std::string id = s.boss ? bossId : "crew" + std::to_string(s.ticket);
            rc.DirectorSpawned(s.ticket, id);
            if (!s.crew) continue;
            CHECK(s.unit_class == crewClass);
            crew.push_back(id);
            ++came;
        }
        return came;
    }
    int Until(double from, double to) {  // ticks of half a second
        int came = 0;
        for (double t = from; t < to - 0.001; t += 0.5) came += Tick(t);
        return came;
    }
    KillOutcome Kill(double now) {
        KillEvent k;
        k.now = now;
        k.by_player = true;
        k.enemy_id = crew.front();
        crew.erase(crew.begin());
        const KillOutcome o = rc.OnEnemyKilled(k);
        REQUIRE(o.counted);
        return o;
    }
};
struct U8Fight : CrewFight {
    U8Fight() : CrewFight({"short:easy", "short:hard"}, 3, 304, "uEm32", "u8") {}
};
// Nightmare Aheri (Uroboros Aheri's Nightmare at arena 8): her crew one by one as before the U-8 rework.
struct AheriFight : CrewFight {
    AheriFight() : CrewFight({"short:easy", "short:hard", "long:easy"}, 7, 511, "uEm14", "aheri") {}
};
}  // namespace

TEST_CASE("Nightmare U-8: no Licker with U-8, two 40 s after it comes, two more 40 s after both fell; only 12 pay", "[nightmare]") {
    U8Fight f;
    RunController& rc = f.rc;
    REQUIRE(rc.BeginArena(10.0).ok());
    CHECK(rc.RemainingEnemies() == 1);
    CHECK(f.Tick(11.0) == 0);  // U-8 comes alone; its clock starts as it is out (the next tick)
    CHECK(f.Until(11.5, 46.5) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(46.0));
    CHECK(rc.NightmareCrewSoon(46.5));  // 5 s before: the line
    CHECK(f.Until(46.5, 51.5) == 0);
    CHECK(f.Until(51.5, 52.0) == 2);  // 40 s after U-8 came
    CHECK_FALSE(rc.NightmareCrewSoon(52.0));
    CHECK(rc.NightmareCrewPacks() == 1);
    // One falls: nobody takes its place, however long the other stands.
    (void)f.Kill(60.0);
    CHECK(f.Until(60.0, 140.0) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(140.0));
    // The other falls at 140: the next pair 40 s on.
    (void)f.Kill(140.0);
    CHECK(f.Until(140.0, 180.0) == 0);
    CHECK(f.Until(180.0, 180.5) == 2);
    CHECK(rc.NightmareCrewPacks() == 2);
    // 13 more of them over the fight (15 in all): the first 12 pay, then none (no farm with U-8 left standing).
    double t = 190.0;
    std::int64_t paidFirst = -1, paidLast = -1;
    for (int k = 1; k <= 13; ++k) {
        const int playerKills = rc.state().arenas.back().player_kills;
        const KillOutcome o = f.Kill(t);
        if (k == 1) paidFirst = o.supplies_awarded;  // the 3rd of the fight
        if (k == 11) {
            paidLast = o.supplies_awarded;  // the 13th of the fight
            CHECK(rc.state().arenas.back().player_kills == playerKills);
            CHECK(o.score_gained == 0);
        }
        if (f.crew.empty()) {
            CHECK(f.Until(t, t + 40.0) == 0);
            CHECK(f.Until(t + 40.0, t + 40.5) == 2);
            t += 41.0;
        } else {
            t += 1.0;
        }
    }
    CHECK(paidFirst > 0);
    CHECK(paidLast == 0);
    CHECK(rc.RemainingEnemies() == 1);  // the crew is no part of the arena's count
}

// The user, 2026-12-20: "Lickers keep spawning and they still don't stay still when something else happens, like when the U-8
// goes to the ceiling and you can't do much". The pack's clock stands still with it (the rework workshop, "U-8 fights on; the
// Lickers still freeze during its trips and scenes").
TEST_CASE("Nightmare U-8: the Lickers' clock stands still while U-8 is out of reach, and no pack comes then", "[nightmare]") {
    U8Fight f;
    RunController& rc = f.rc;
    rc.HoldNightmareAdds(true);  // left over from a fight before: a new arena starts without it
    REQUIRE(rc.BeginArena(10.0).ok());
    CHECK(f.Tick(11.0) == 0);
    CHECK(f.Until(11.5, 30.0) == 0);
    // Up on the ceiling for 20 s, with 21.5 s of the clock left: the pack comes 20 s later than it would have.
    rc.HoldNightmareAdds(true);
    CHECK(f.Until(30.0, 50.0) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(49.5));
    rc.HoldNightmareAdds(false);
    CHECK(f.Until(50.0, 71.5) == 0);
    CHECK(f.Until(71.5, 72.0) == 2);
    // Both fall at 80 (the next due at 120); U-8 goes up at 110 for 30 s: no line and no pack meanwhile, the pack at 150.
    (void)f.Kill(80.0);
    (void)f.Kill(80.0);
    CHECK(f.Until(80.0, 110.0) == 0);
    rc.HoldNightmareAdds(true);
    CHECK(f.Until(110.0, 140.0) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(139.5));
    rc.HoldNightmareAdds(false);
    CHECK(f.Until(140.0, 145.0) == 0);
    CHECK(rc.NightmareCrewSoon(145.0));
    CHECK(f.Until(145.0, 150.0) == 0);
    CHECK(f.Until(150.0, 150.5) == 2);
}

// The second read of the rework (2026-12-28): the line once a pack. Online the host's session ticks DriveNightmare a second or so
// apart while the line is asked every frame: a hold's clock stands still between ticks too, and once said the line stays said.
TEST_CASE("Nightmare U-8: the line once a pack, a hold at the edge of its five seconds or inside them", "[nightmare]") {
    U8Fight f;
    RunController& rc = f.rc;
    REQUIRE(rc.BeginArena(10.0).ok());
    CHECK(f.Tick(11.0) == 0);
    CHECK(f.Until(11.5, 46.0) == 0);
    CHECK(f.Tick(46.0) == 0);  // the pack due at 51.5: 5.5 s left
    CHECK(rc.NightmareCrewDueIn(46.0) == Catch::Approx(5.5));
    // U-8 goes up between two ticks: 1.4 s later the clock still says 5.5 s, not 4.1 (no line yet).
    rc.HoldNightmareAdds(true);
    CHECK(rc.NightmareCrewDueIn(47.4) == Catch::Approx(5.5));
    CHECK_FALSE(rc.NightmareCrewSoon(47.4));
    CHECK(f.Tick(47.5) == 0);
    CHECK(f.Until(48.0, 60.0) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(59.9));
    rc.HoldNightmareAdds(false);
    CHECK(rc.NightmareCrewSoon(60.0));  // 5 s left once it is back
    CHECK(f.Until(60.0, 65.0) == 0);
    CHECK(f.Until(65.0, 65.5) == 2);
    CHECK_FALSE(rc.NightmareCrewSoon(65.5));
    // Both fall at 70: the next due at 110. A tick at 104.7 (5.3 s left), the line asked between two ticks at 105.1 (4.9 s
    // left); U-8 goes up before the next tick, its clock back at the last tick's 5.3 s for 20 s: the line said stays said (one
    // rising edge for the guest), the pack 5.3 s after it is back.
    (void)f.Kill(70.0);
    (void)f.Kill(70.0);
    CHECK(f.Until(70.0, 104.5) == 0);
    CHECK(f.Tick(104.7) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(104.7));
    CHECK(rc.NightmareCrewSoon(105.1));
    rc.HoldNightmareAdds(true);
    CHECK(rc.NightmareCrewDueIn(105.15) == Catch::Approx(5.3));
    for (double t = 105.2; t < 125.2 - 0.001; t += 0.5) {
        CHECK(f.Tick(t) == 0);
        CHECK(rc.NightmareCrewSoon(t + 0.25));
    }
    CHECK(rc.NightmareCrewDueIn(124.95) == Catch::Approx(5.3));
    rc.HoldNightmareAdds(false);
    CHECK(f.Until(125.2, 130.0) == 0);
    CHECK(rc.NightmareCrewSoon(129.5));
    CHECK(f.Until(130.0, 130.5) == 2);
    CHECK_FALSE(rc.NightmareCrewSoon(130.5));
    CHECK(rc.NightmareCrewDueIn(130.5) < 0.0);  // a pack out: none on the clock
}

TEST_CASE("Nightmare U-8: once U-8 fell no pack comes, and none is said to come", "[nightmare]") {
    U8Fight f;
    RunController& rc = f.rc;
    REQUIRE(rc.BeginArena(10.0).ok());
    CHECK(f.Tick(11.0) == 0);
    CHECK(f.Until(11.5, 48.0) == 0);
    REQUIRE(rc.NightmareCrewSoon(48.0));
    KillEvent k;
    k.now = 48.0;
    k.by_player = true;
    k.enemy_id = "u8";
    k.target_is_boss = true;
    REQUIRE(rc.OnEnemyKilled(k).counted);
    REQUIRE(rc.IsArenaComplete());
    CHECK_FALSE(rc.NightmareCrewSoon(48.5));
    CHECK(f.Until(48.0, 120.0) == 0);
}

// Her crew kept the one-by-one refill the U-8 rework took off U-8 (these were U-8's tests before it, with its 3 and 12).
TEST_CASE("Nightmare Aheri: Armed Majini hold the deck with her, 4 at a time, back 8 s after one falls; only 20 of them pay",
          "[nightmare]") {
    AheriFight f;
    RunController& rc = f.rc;
    REQUIRE(rc.BeginArena(10.0).ok());
    REQUIRE(rc.Nightmare() != nullptr);
    REQUIRE(rc.Nightmare()->own != nullptr);
    CHECK_FALSE(rc.Nightmare()->own->crew_packs);
    CHECK(rc.RemainingEnemies() == 1);
    CHECK(f.Tick(11.0) == 4);
    CHECK(f.Tick(12.0) == 0);
    CHECK_FALSE(rc.NightmareCrewSoon(12.0));  // no packs: no line
    CHECK(rc.NightmareCrewDueIn(12.0) < 0.0);
    double t = 13.0;
    std::int64_t paidFirst = -1, paidLast = -1;
    for (int k = 1; k <= 21; ++k) {
        const int playerKills = rc.state().arenas.back().player_kills, otherKills = rc.state().arenas.back().non_player_kills;
        const KillOutcome o = f.Kill(t);
        if (k == 1) {
            paidFirst = o.supplies_awarded;
            CHECK(rc.state().arenas.back().player_kills == playerKills + 1);
        }
        if (k == 21) {
            paidLast = o.supplies_awarded;
            // past those that pay: no player kill either (nothing to farm), nor counted as another's
            CHECK(rc.state().arenas.back().player_kills == playerKills);
            CHECK(rc.state().arenas.back().non_player_kills == otherKills);
            CHECK(o.score_gained == 0);
        }
        CHECK(f.Tick(t + 1.0) == 0);  // not before its 8 s
        CHECK(f.Tick(t + 9.5) == 1);  // then one back
        t += 10.0;
    }
    CHECK(paidFirst > 0);
    CHECK(paidLast == 0);
    CHECK(rc.RemainingEnemies() == 1);  // the crew is no part of the arena's count
}

TEST_CASE("Nightmare Aheri: none of her crew comes while she is held, and the wait for one stands still", "[nightmare]") {
    AheriFight f;
    RunController& rc = f.rc;
    rc.HoldNightmareAdds(true);  // left over from a fight before: a new arena starts without it
    REQUIRE(rc.BeginArena(10.0).ok());
    REQUIRE(f.Tick(11.0) == 4);
    // One falls at 12 (its place 8 s from the next tick); she is held at 15, with 5 s of it left, for 20 s.
    (void)f.Kill(12.0);
    CHECK(f.Until(12.0, 15.0) == 0);
    rc.HoldNightmareAdds(true);
    CHECK(f.Until(15.0, 25.0) == 0);
    // Another falls while she is held: its place waits too.
    (void)f.Kill(25.0);
    CHECK(f.Until(25.0, 35.0) == 0);
    CHECK(rc.director()->CrewOut() == 2);
    // Let go at 35: the first place has some 5 s left, the second its whole 8.
    rc.HoldNightmareAdds(false);
    CHECK(f.Until(35.0, 39.0) == 0);
    CHECK(f.Until(39.0, 41.5) == 1);
    CHECK(f.Until(41.5, 42.0) == 0);
    CHECK(f.Until(42.0, 44.5) == 1);
    CHECK(rc.director()->CrewOut() == 4);
    // One asked for as the hold began (its place due that very moment) waits for its end, and comes then.
    (void)f.Kill(50.0);
    CHECK(f.Until(50.0, 57.5) == 0);
    rc.HoldNightmareAdds(true);
    CHECK(f.Until(57.5, 70.0) == 0);
    rc.HoldNightmareAdds(false);
    CHECK(f.Until(70.0, 72.0) == 1);
    // One already asked of the game whose spawn fails is asked for again a second later: not while held.
    (void)f.Kill(80.0);
    CHECK(f.Until(80.0, 88.0) == 0);
    std::vector<SpawnRequest> asked;
    for (double t = 88.0; t < 90.0 && asked.empty(); t += 0.5) asked = rc.DirectorTick(t, kNoOne);
    REQUIRE(asked.size() == 1);
    rc.DirectorSpawnFailed(asked.front().ticket);
    rc.HoldNightmareAdds(true);
    CHECK(f.Until(90.0, 100.0) == 0);
    rc.HoldNightmareAdds(false);
    CHECK(f.Until(100.0, 101.0) == 1);
}

TEST_CASE("Nightmare U-8's test switch: arena 4 offers it as the Nightmare, whatever was beaten", "[nightmare]") {
    const int u8 = ClassKey("uEm43");
    REQUIRE(u8 >= 0);
    // Nothing beaten (a short run: no Nightmare at all without the switch), and a long run's arena 4 once its short was won.
    for (const char* length : {"short", "long"}) {
        Run run(std::string(length) == "short" ? std::set<std::string>{} : std::set<std::string>{"short:easy", "short:hard"});
        run.h.rc.SetNightmareU8Test(true);
        for (std::uint64_t seed = 1; seed <= 12; ++seed) {
            REQUIRE(run.Start(seed, length));
            const auto& nodes = run.Layers()[3];
            REQUIRE(nodes.size() == 2);
            CHECK(nodes[0].nightmare.empty());
            CHECK(nodes[0].map_key != u8);
            CHECK(nodes[1].map_key == u8);
            CHECK(nodes[1].nightmare == std::vector<std::string>{std::string(nightmare::kOwn)});
        }
    }
}

TEST_CASE("Nightmare crews: packs' keys are checked", "[nightmare][content]") {
    const auto load = [](const nlohmann::json& crew) {
        std::vector<std::string> errors;
        ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
        REQUIRE(errors.empty());
        nlohmann::json eco = nlohmann::json::parse(src.economy);
        for (nlohmann::json& o : eco["nightmare"]["own"]) {
            if (o["boss"] == "uEm43") o["crew"] = crew;
        }
        src.economy = eco.dump();
        return Content::LoadFromStrings(src);
    };
    const auto has = [](const ContentLoadResult& r, const std::string& what) {
        return std::any_of(r.errors.begin(), r.errors.end(), [&](const std::string& e) { return e.find(what) != std::string::npos; });
    };
    const nlohmann::json ok = {{"class", "uEm32"}, {"alive", 2}, {"refill", 40}, {"packs", true}, {"first", 40}, {"line", "Hm."}, {"warn", 5},
                               {"finish", false}};
    CHECK(load(ok).ok());
    nlohmann::json noPacks = ok;
    noPacks.erase("packs");
    CHECK(has(load(noPacks), "first, line and warn are for packs"));
    nlohmann::json noLine = ok;
    noLine.erase("line");
    CHECK(has(load(noLine), "warn needs a line"));
    nlohmann::json late = ok;
    late["warn"] = 31;
    CHECK_FALSE(load(late).ok());
    nlohmann::json typo = ok;
    typo["pack"] = true;
    CHECK_FALSE(load(typo).ok());
}

TEST_CASE("Nightmares: an escort called while the boss is out of reach comes once it is back; a second boss is never held", "[nightmare]") {
    Run run({"short:easy", "short:hard"});
    const std::uint64_t seed = SeedWhere(run, "long", 3, [](const RunMapNode& n) { return nightmare::Has(n.nightmare, nightmare::kEscort); });
    REQUIRE(run.Start(seed, "long"));
    RunController& rc = run.h.rc;
    GoTo(rc, 3, 1);
    REQUIRE(rc.BeginArena(10.0).ok());
    const auto adds = [&](double now) {
        int came = 0;
        for (const SpawnRequest& s : rc.DirectorTick(now, kNoOne)) {
            rc.DirectorSpawned(s.ticket, "unit" + std::to_string(s.ticket));
            came += s.add && !s.crew && !s.break_in ? 1 : 0;
        }
        return came;
    };
    for (double t = 10.5; t < 13.0; t += 0.5) (void)adds(t);
    rc.HoldNightmareAdds(true);
    REQUIRE(rc.NightmareHealth(0.6, 13.0) == 4);
    CHECK(adds(13.5) == 0);
    CHECK(adds(20.0) == 0);
    rc.HoldNightmareAdds(false);
    CHECK(adds(20.5) == 4);

    // A second boss asked for while held comes all the same: the arena waits for it.
    Run two({"short:easy", "short:hard", "long:easy"});
    const std::uint64_t jill = SeedWhere(two, "long", 7, [](const RunMapNode& n) { return n.map_key == 309; });
    REQUIRE(two.Start(jill, "long"));
    RunController& pair = two.h.rc;
    GoTo(pair, 7, 1);
    REQUIRE(pair.BeginArena(10.0).ok());
    pair.HoldNightmareAdds(true);
    for (int i = 0; i < 4; ++i) {
        for (const SpawnRequest& s : pair.DirectorTick(11.0 + i, kNoOne)) pair.DirectorSpawned(s.ticket, s.boss ? "jill" : "clone");
    }
    CHECK(pair.NightmareSecond() == Director::SecondBoss::Standing);
}

TEST_CASE("Nightmares: an escort calls 4 Majini at two thirds and one third of its health", "[nightmare]") {
    Run run({"short:easy", "short:hard"});
    const std::uint64_t seed = SeedWhere(run, "long", 3, [](const RunMapNode& n) { return nightmare::Has(n.nightmare, nightmare::kEscort); });
    REQUIRE(run.Start(seed, "long"));
    RunController& rc = run.h.rc;
    GoTo(rc, 3, 1);
    REQUIRE(rc.BeginArena(10.0).ok());
    CHECK(rc.NightmareHealth(0.9, 11.0) == 0);
    CHECK(rc.NightmareHealth(0.6, 12.0) == 4);
    CHECK(rc.NightmareHealth(0.5, 13.0) == 0);
    CHECK(rc.NightmareHealth(0.2, 14.0) == 4);
    CHECK(rc.NightmareHealth(0.1, 15.0) == 0);
}

TEST_CASE("Nightmares: endless has the same two every 4 arenas, a mutator more past 13, the Nightmare alone from 24",
          "[nightmare][endless]") {
    Run run({"short:easy", "short:hard", "long:easy", "long:hard", "marathon:easy", "finale"});
    REQUIRE(run.Start(11, "endless"));
    RunController& rc = run.h.rc;
    double t = 10.0;
    for (int arena = 4; arena <= 24; arena += 4) {
        const auto layer = static_cast<std::size_t>(arena - 1);
        REQUIRE(run.Layers().size() > layer);
        const auto& nodes = run.Layers()[layer];
        INFO("arena " << arena);
        if (arena >= 24) {
            REQUIRE(nodes.size() == 1);
            CHECK(nodes[0].map_key != 506);  // Midnight Wesker is nobody's Nightmare
        } else if (nodes.size() == 1) {
            CHECK(nodes[0].map_key == 506);  // his own turn: himself alone
        } else {
            REQUIRE(nodes.size() == 2);
            // Uroboros Wesker alone at his length's turn: himself, and his Nightmare.
            CHECK((nodes[0].map_key != nodes[1].map_key || nodes[0].map_key == 508));
        }
        const RunMapNode& hard = nodes.back();
        if (hard.map_key != 506) CHECK(hard.nightmare.size() == (arena > 13 ? 2u : 1u));
        PlayBoss(rc, layer, nodes.size() - 1, t);
        t += 100.0;
    }
}

TEST_CASE("Nightmares online (2026-12-23, desk nightmare-online): with its real bosses on, each offer drawn from them alone",
          "[nightmare][online]") {
    RunControllerOptions online;
    online.capabilities = Capabilities::All();
    online.online = true;
    online.champions = true;
    online.boss_stages = {103, 304, 308, 309, 508};  // Aheri (511) and Popokarimu (108) left out
    Profile p;
    p.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy"};
    std::set<int> seen8;
    int nightmares8 = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        RunController host(Shipped(), p, online);
        host.SetArenaPool(Pool(*Shipped()), 0);
        REQUIRE(host.StartRun(kWho, seed, "", "long").ok());
        CHECK(host.NightmareRuns());
        CHECK(host.state().nightmares);
        const auto& layers = host.state().run_map.layers;
        REQUIRE(layers.size() >= 8);
        for (const std::size_t layer : {std::size_t{3}, std::size_t{7}}) {
            const auto& nodes = layers[layer];
            REQUIRE(nodes.size() == 2);  // the boss as it is, and a Nightmare
            CHECK(nodes[0].nightmare.empty());
            CHECK_FALSE(nodes[1].nightmare.empty());
            for (const RunMapNode& n : nodes) {
                INFO("seed " << seed << " arena " << layer + 1 << " stage " << n.map_key);
                CHECK(std::find(online.boss_stages.begin(), online.boss_stages.end(), n.map_key) != online.boss_stages.end());
                if (layer == 7) seen8.insert(n.map_key);
            }
            if (layer == 7) ++nightmares8;
        }
    }
    CHECK(seen8 == std::set<int>{308, 309});  // never Aheri
    CHECK(nightmares8 == 30);
    // The boss probe (every boss its champion): none.
    RunControllerOptions probe = online;
    probe.boss_champion = Shipped()->economy().champions.classes.front();
    RunController probed(Shipped(), p, probe);
    probed.SetArenaPool(Pool(*Shipped()), 0);
    REQUIRE(probed.StartRun(kWho, 5, "", "long").ok());
    CHECK_FALSE(probed.state().nightmares);
}

TEST_CASE("Nightmares: online without its real bosses, and a run saved before them, keep the bosses as they were", "[nightmare]") {
    RunControllerOptions online;
    online.capabilities = Capabilities::All();
    online.online = true;
    Profile p;
    p.stats.bosses_beaten = {"short:easy"};
    RunController host(Shipped(), p, online);
    host.SetArenaPool(Pool(*Shipped()), 0);
    REQUIRE(host.StartRun(kWho, 5, "", "short").ok());
    CHECK_FALSE(host.state().nightmares);
    CHECK_FALSE(host.NightmareRuns());
    for (const auto& layer : host.state().run_map.layers) {
        for (const RunMapNode& n : layer) CHECK(n.nightmare.empty());
    }
    // A save without the field: its bosses by who they are.
    RunState old;
    old.active = true;
    old.run_map.layers = {{RunMapNode{}}};
    nlohmann::json j = nlohmann::json::parse(SerializeRunResume(old));
    j.erase("nightmares");
    RunState back;
    REQUIRE(ParseRunResume(j.dump(), back).ok());
    CHECK_FALSE(back.nightmares);
}

TEST_CASE("Nightmares: a length's first boss beaten opens its Nightmare; the poster's lines", "[nightmare]") {
    Run run({});
    REQUIRE(run.Start(3, "short"));
    RunController& rc = run.h.rc;
    // To arena 4's choice: arena 3 played.
    PlayRegular(rc, 2, 10.0);
    const auto offers = rc.Snapshot(50.0).route_offers;
    REQUIRE(offers.size() == 1);
    CHECK(offers[0].boss);
    CHECK_FALSE(offers[0].nightmare);
    CHECK(offers[0].pays == "The end of the run");
    CHECK(offers[0].leads == "Opens this arena's Nightmare");
    PlayBoss(rc, 3, 0, 100.0);
    REQUIRE(rc.ContinueToRewards().ok());
    const Result<RunSummary> s = rc.EndRun();
    REQUIRE(s.ok());
    const auto& unlocks = s.value().ladder_unlocks;
    CHECK(std::any_of(unlocks.begin(), unlocks.end(), [](const LadderUnlock& u) {
        return u.kind == LadderUnlock::Kind::Nightmare && u.length_id == "short" && u.arenas == 4;
    }));
    CHECK(std::none_of(unlocks.begin(), unlocks.end(), [](const LadderUnlock& u) { return u.kind == LadderUnlock::Kind::HardBoss; }));
    const auto lengths = rc.LadderLengths();
    REQUIRE_FALSE(lengths.empty());
    CHECK(lengths[0].nightmares);
    CHECK(lengths[0].hard_open);

    // A marathon's arena 4: the Nightmare is the way to Midnight Wesker, the simple one closes it.
    Run climb({"short:easy", "short:hard", "long:easy", "long:hard"});
    REQUIRE(climb.Start(3, "marathon"));
    RunController& m = climb.h.rc;
    PlayRegular(m, 2, 10.0);
    const auto two = m.Snapshot(50.0).route_offers;
    REQUIRE(two.size() == 2);
    CHECK_FALSE(two[0].nightmare);
    REQUIRE(two[1].nightmare);
    CHECK(two[1].title.rfind("Nightmare ", 0) == 0);
    CHECK_FALSE(two[1].does.empty());
    CHECK(two[1].leads == "The way to Wesker, 1 of 2");
    CHECK(two[0].leads == "Closes the way to Wesker");
    CHECK(two[1].pays.rfind("Naira x", 0) == 0);
    CHECK(two[1].pays.find(", a reward Epic or better, a key, and one of 3 run perks") != std::string::npos);
    CHECK(two[0].pays.find("and your reward") != std::string::npos);
    CHECK(two[1].detail.find("Nightmare boss") != std::string::npos);
}

TEST_CASE("Nightmares: an achievement for each Nightmare boss beaten, one for eight of them", "[nightmare][achievements]") {
    achievements::ArenaFacts f;
    f.character = "chris";
    f.boss = true;
    f.boss_key = "boss:uEm84";
    f.nightmare_class = "uEm84";
    CHECK(achievements::ArenaFeats(f).count("nightmare_boss:uEm84") == 1);
    f.nightmare_class.clear();
    CHECK(achievements::ArenaFeats(f).count("nightmare_boss:uEm84") == 0);
    CHECK(achievements::KnownFeat("nightmare_boss:uEm40"));
    CHECK_FALSE(achievements::KnownFeat("nightmare_boss:"));
    CHECK(achievements::KnownCounter("nightmare_bosses"));
    Profile p;
    p.stats.bosses_beaten = {"boss:uEm40", "nightmare:uEm40", "nightmare:uEm84", "short:hard"};
    CHECK(achievements::CounterValue(p, "nightmare_bosses", {}) == 2);
    // The catalogue: eight gold feats, one per boss that can be a Nightmare, and the platinum one at 8 (El Gigante counts: the
    // Nightmare El Gigante workshop's p-sweet "do", 2026-12-23).
    std::string error;
    const auto loaded = achievements::LoadCatalogue(test::ReadText(test::ConfigDir() / "achievements.json"), {}, &error);
    INFO(error);
    REQUIRE(loaded);
    const achievements::Catalogue& cat = *loaded;
    int each = 0;
    // El Gigante's by his form: his win's key is "boss:el_gigante" (MapBoss::Key), so his feat is nightmare_boss:el_gigante.
    for (const char* cls : {"uEm40", "uEm43", "uEm44", "uEm41", "uEm42", "uEm84", "uEm82", "el_gigante"}) {
        const auto found = std::find_if(cat.list.begin(), cat.list.end(), [&](const achievements::Def& d) {
            return d.feat == std::string("nightmare_boss:") + cls;
        });
        each += found != cat.list.end();
    }
    CHECK(each == 8);
    const achievements::Def* all = cat.Find("feat-nm-all");
    REQUIRE(all != nullptr);
    CHECK(all->count == "nightmare_bosses");
    CHECK(all->target == 8);
    // Nine since Nightmare Nemesis (his mod's): eight of them, whichever (desk nemesis-as-a-boss).
    CHECK(all->text == "Beat eight different Nightmare bosses.");
}
