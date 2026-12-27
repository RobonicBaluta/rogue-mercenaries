// Project Bingo (desk project-bingo-re4-enemies, answered 2026-12-15, https://claude.ai/artifact/CfdmXFwtSDQ98E2hLhh3Xd): Los
// Iluminados' arenas, the Bella Sisters breaking in as a pair, and El Gigante as a hard boss of the short length; offline
// runs with the mod there only, and a run without it is what it was.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/bingo_cuts.h"
#include "../adapters/re5/src/bingo_memory.h"
#include "../adapters/re5/src/bingo_versions.h"
#include "../adapters/re5/src/run_map_view.h"
#include "rm/achievements.h"
#include "rm/director.h"
#include "rm/profile.h"
#include "rm/project_bingo.h"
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

std::vector<int> Pool(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation || m.boss) out.push_back(m.stage);
    }
    return out;
}

const StringSet kAllParts{std::string(bingo::kCult), std::string(bingo::kSisters), std::string(bingo::kGiant)};

// A shipped run's controller: the short length's easy boss beaten, the mod running and ready unless said otherwise.
struct Run {
    test::Harness h;
    Run(bool mod, RunControllerOptions* = nullptr, std::set<std::string> beaten = {"short:easy", "short:hard", "long:easy", "long:hard"})
        : h(Shipped(), [&] {
              Profile p;
              for (const std::string& b : beaten) p.stats.bosses_beaten.insert(b);
              return p;
          }()) {
        h.rc.SetArenaPool(Pool(*Shipped()), 0);
        if (!mod) return;
        h.rc.SetProjectBingo(kAllParts);
        h.rc.SetBingoReady(kAllParts);
    }
    const std::string who = Shipped()->characters().front().id;
    bool Start(std::uint64_t seed, const char* length) {
        (void)h.rc.AbandonRun(0.0);
        (void)h.rc.EndRun();
        const Status s = h.rc.StartRun(who, seed, "", length);
        UNSCOPED_INFO("seed " << seed << " " << length << ": " << s.message);
        return s.ok();
    }
    const std::vector<std::vector<RunMapNode>>& Layers() { return h.rc.state().run_map.layers; }
};

// All an arena was planned with.
std::string NodeText(const RunMapNode& n) {
    std::string out = std::to_string(n.map_key) + "/" + n.route_id + "/" + n.break_in + "/" + (n.champion ? "c" : "") + (n.stop ? "s" : "") + n.mod_enemy;
    for (const auto& g : n.guests) out += "+" + g;
    for (const auto& v : n.variants) out += "~" + v;
    for (const int p : n.plagas) out += "p" + std::to_string(p);
    return out + (n.bingo.empty() ? "" : "!" + n.bingo);
}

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

struct Place {
    std::size_t layer = 0, node = 0;
};
// A long run's seed whose arena 8 has El Gigante as its simple boss (node 0; its Nightmare is node 1).
std::uint64_t GiantSeed(Run& run) {
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        if (run.Start(seed, "long") && Shipped()->economy().project_bingo.IsGiant(run.Layers()[7][0].map_key)) return seed;
    }
    FAIL("no seed draws El Gigante");
    return 0;
}

std::optional<Place> Find(const std::vector<std::vector<RunMapNode>>& layers, std::string_view what) {
    for (std::size_t d = 0; d < layers.size(); ++d) {
        for (std::size_t n = 0; n < layers[d].size(); ++n) {
            if (layers[d][n].bingo == what) return Place{d, n};
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("Project Bingo: the shipped numbers are the user's answers", "[project-bingo]") {
    const auto c = Shipped();
    const auto& pb = c->economy().project_bingo;
    REQUIRE(pb.enabled);
    CHECK(pb.drop_folder == "Project Bingo");
    CHECK(pb.author == "Cixon64");
    CHECK(pb.credits == std::vector<std::string>{"Cixon64", "Toukii", "iZacky"});
    // where "arena": from arena 3, pays x1.5; the "Los Iluminados on every map" workshop (2026-12-25): often "more", at most
    // one per three arenas; maps "coin", their own maps half the time; mix "few", 1 in 8 among the Majini; extras "line".
    CHECK(pb.cult.from_arena == 3);
    CHECK(pb.cult.per_arenas == 3);
    CHECK(pb.cult.chance == Catch::Approx(0.75));
    CHECK(pb.cult.reward_mult == Catch::Approx(1.5));
    CHECK(pb.cult.home_chance == Catch::Approx(0.5));
    CHECK(pb.cult.mix_share == Catch::Approx(0.125));
    CHECK(pb.cult.line_away == "You hear chanting. Far from home.");
    // zealots "robes": x1.15 health, the Leader x2, 30% less damage near him.
    CHECK(pb.cult.hp_mult == Catch::Approx(1.15));
    CHECK(pb.cult.leader_hp_mult == Catch::Approx(2.0));
    CHECK(pb.cult.guard_cut == Catch::Approx(0.3));
    // sisters "pair": halfway, 4,000 each, 35% faster; when "any": from threat level 3.
    CHECK(pb.sisters.at == Catch::Approx(0.5));
    CHECK(pb.sisters.hp == 4000);
    CHECK(pb.sisters.enrage_speed == Catch::Approx(1.35));
    CHECK(pb.sisters.from_level == 3);
    // giant "boss"; on Things I've Noticed (2026-12-16) his place "eight", his arena "savanna" and his fight "split".
    CHECK(pb.giant.hp == 15000);
    CHECK(pb.giant.map == 109);
    CHECK(pb.giant.length == "long");
    CHECK(pb.giant.name == "El Gigante");
    CHECK(pb.giant.shot_share == Catch::Approx(0.15));
    CHECK(pb.giant.cut_share == Catch::Approx(0.35));
    CHECK(pb.giant.retry_mult == Catch::Approx(0.5));
    // "less than one AK magazine kills both": 30 rounds at the 88 each one took of them in his fight of 2026-12-16.
    CHECK(2 * ((pb.giant.parasite_hp + 87) / 88) < 30);
    // The lines (pq-lines).
    CHECK(pb.cult.line == "You hear chanting.");
    CHECK(pb.sisters.line == "Two chainsaws start at once.");
    CHECK(pb.giant.line == "The ground shakes.");
    // His arena: the Savanna under a key of its own, found but never listed; no run goes there otherwise.
    const MapDef* arena = c->FindMapByStage(pb.giant.key);
    REQUIRE(arena != nullptr);
    CHECK(arena->LoadedStage() == 109);
    CHECK(arena->name == "Savanna");
    CHECK_FALSE(c->FindMapByStage(109)->rotation);
    CHECK_FALSE(arena->rotation);
    CHECK(arena->NeedsHourglasses());  // a campaign area, whatever its key
    CHECK(arena->start == c->FindMapByStage(109)->start);
    REQUIRE(arena->boss);
    CHECK(arena->boss->Key() == "boss:el_gigante");
    CHECK(arena->special_points == pb.giant.points);
    CHECK(std::none_of(c->maps().begin(), c->maps().end(), [&](const MapDef& m) { return m.stage == pb.giant.key; }));
    CHECK(c->FindMapByStage(109)->LoadedStage() == 109);
    CHECK_FALSE(c->FindMapByStage(109)->boss);
    for (const char* key : {"bingo:zealot", "bingo:leader", "bingo:sisters", "bingo:el_gigante"}) CHECK(c->economy().enemy_notes.count(key) == 1);
}

TEST_CASE("Project Bingo: without the mod a run is what it was; with it only its own nodes change", "[project-bingo]") {
    Run with(true), without(false);
    for (Run* r : {&with, &without}) r->h.rc.SetInstalledEnemyMods({"salvador", "nemesis"});
    int cults = 0, sisters = 0, zealots = 0;
    for (std::uint64_t seed = 1; seed <= 120; ++seed) {
        const char* length = seed % 2 != 0 ? "endless" : "long";
        REQUIRE(with.Start(seed, length));
        REQUIRE(without.Start(seed, length));
        const auto& a = with.Layers();
        const auto& b = without.Layers();
        REQUIRE(a.size() == b.size());
        const auto& pb = Shipped()->economy().project_bingo;
        const int giantArena = Shipped()->economy().ladder.Find(pb.giant.length)->arenas;
        for (std::size_t d = 0; d < a.size(); ++d) {
            // El Gigante's arena draws its two bosses from him too (the Boss Alternative workshop): its nodes may be others.
            CHECK(a[d].size() == b[d].size());
            if (std::string_view(length) != "endless" && static_cast<int>(d) + 1 == giantArena) continue;
            for (std::size_t n = 0; n < b[d].size(); ++n) {
                CHECK(b[d][n].bingo.empty());
                // A marked one still knows what it was.
                RunMapNode was = a[d][n];
                GiveBack(was);
                CHECK(NodeText(was) == NodeText(b[d][n]));
            }
        }
        for (const auto& layer : a) {
            for (const RunMapNode& n : layer) {
                cults += n.bingo == bingo::kCult;
                sisters += n.bingo == bingo::kSisters;
                zealots += n.bingo == bingo::kZealots;
            }
        }
    }
    CHECK(cults > 20);
    CHECK(sisters > 20);
    CHECK(zealots > 200);
}

TEST_CASE("Project Bingo: a game without the room for the Zealots plans the others only", "[project-bingo]") {
    Run all(true), some(true);
    some.h.rc.SetProjectBingo({std::string(bingo::kSisters), std::string(bingo::kGiant)});
    int cults = 0, sisters = 0, giants = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        REQUIRE(all.Start(seed, "long"));
        REQUIRE(some.Start(seed, "long"));
        for (const auto& layer : some.Layers()) {
            for (const RunMapNode& n : layer) {
                CHECK(n.bingo != bingo::kCult);
                CHECK(n.bingo != bingo::kZealots);  // the cult's files: no Zealots among the Majini either
                sisters += n.bingo == bingo::kSisters;
                giants += Shipped()->economy().project_bingo.IsGiant(n.map_key);
            }
        }
        cults += Find(all.Layers(), bingo::kCult).has_value();
    }
    CHECK(cults > 0);
    CHECK(sisters > 0);
    CHECK(giants > 0);
}

TEST_CASE("Project Bingo: the test switch puts the cult in arena 2, the Sisters in 3 and El Gigante at 4 too", "[project-bingo]") {
    Run run(true, nullptr, {});
    run.h.rc.SetProjectBingoTest(true);
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        REQUIRE(run.Start(seed, "short"));
        const auto& layers = run.Layers();
        REQUIRE(layers.size() == 4);
        CHECK(std::any_of(layers[1].begin(), layers[1].end(), [](const RunMapNode& n) { return n.bingo == bingo::kCult; }));
        CHECK(std::any_of(layers[2].begin(), layers[2].end(), [](const RunMapNode& n) { return n.bingo == bingo::kSisters; }));
        CHECK(std::any_of(layers[3].begin(), layers[3].end(), [](const RunMapNode& n) { return Shipped()->economy().project_bingo.IsGiant(n.map_key); }));
        for (const std::size_t d : {std::size_t{0}, std::size_t{3}}) {
            for (const RunMapNode& n : layers[d]) CHECK(n.bingo.empty());
        }
    }
    // Without the switch a short run never meets him, whatever is beaten.
    Run plain(true);
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        REQUIRE(plain.Start(seed, "short"));
        for (const auto& layer : plain.Layers()) {
            for (const RunMapNode& n : layer) CHECK_FALSE(Shipped()->economy().project_bingo.IsGiant(n.map_key));
        }
    }
}

TEST_CASE("Project Bingo: Los Iluminados at most once per three arenas, on a fork, never with a boss, champion or stop", "[project-bingo]") {
    const auto c = Shipped();
    Run run(true);
    int groups = 0, hits = 0;
    const auto per3 = static_cast<std::size_t>(c->economy().project_bingo.cult.per_arenas);
    REQUIRE(per3 == 3);
    for (std::uint64_t seed = 1; seed <= 120; ++seed) {
        REQUIRE(run.Start(seed, "long"));
        const auto& layers = run.Layers();
        std::map<std::size_t, int> per;
        for (std::size_t d = 0; d < layers.size(); ++d) {
            for (const RunMapNode& n : layers[d]) {
                if (n.bingo.empty()) continue;
                const MapDef* m = c->FindMapByStage(n.map_key);
                REQUIRE(m != nullptr);
                CHECK_FALSE(m->boss);
                CHECK_FALSE(n.champion);
                CHECK_FALSE(n.stop);
                CHECK(d >= 1);
                if (n.bingo == bingo::kCult) {
                    ++per[d / per3];
                    CHECK(d + 1 >= 3);
                    CHECK(layers[d].size() > 1);
                    CHECK(n.guests.empty());
                    CHECK(n.plagas.empty());
                    CHECK(n.variants.empty());
                    CHECK(n.break_in.empty());  // no friend's mod is here
                } else if (n.bingo == bingo::kZealots) {
                    CHECK(d + 1 >= 3);
                    CHECK(n.mod_enemy.empty());
                } else {
                    CHECK(n.bingo == bingo::kSisters);
                    CHECK(n.break_in.empty());
                    CHECK(MapSpan(*m) >= c->economy().project_bingo.sisters.min_span);
                }
            }
        }
        for (const auto& [group, count] : per) CHECK(count == 1);
        // Never two in a row (the second read: groups of three let arenas 6 and 7 both be theirs).
        std::vector<std::size_t> at;
        for (std::size_t d = 0; d < layers.size(); ++d)
            for (const RunMapNode& n : layers[d]) if (n.bingo == bingo::kCult) at.push_back(d);
        for (std::size_t i = 1; i < at.size(); ++i) CHECK(at[i] > at[i - 1] + 1);
        // A long run's 8 arenas: 1-3 (arena 3 may), 4-6 (5 and 6: 4 is a boss's), 7-8 (7).
        groups += static_cast<int>((layers.size() + per3 - 1) / per3);
        hits += static_cast<int>(per.size());
    }
    CHECK(hits > groups / 2);
    CHECK(hits < groups);
    // The smallest maps are too small for the two of them; the others are not.
    const double least = c->economy().project_bingo.sisters.min_span;
    for (const int small : {204, 704, 300, 505, 7, 712, 713}) CHECK(MapSpan(*c->FindMapByStage(small)) < least);
    for (const int fine : {0, 2, 3, 4, 5, 6, 714, 715}) CHECK(MapSpan(*c->FindMapByStage(fine)) >= least);
}

TEST_CASE("Project Bingo: a friend whose mod is there may break into the cult's arena", "[project-bingo]") {
    Run run(true);
    run.h.rc.SetInstalledEnemyMods({"salvador", "garrador", "nemesis"});
    std::set<std::string> seen;
    int alone = 0;
    for (std::uint64_t seed = 1; seed <= 150; ++seed) {
        REQUIRE(run.Start(seed, "short"));
        for (const auto& layer : run.Layers()) {
            for (const RunMapNode& n : layer) {
                if (n.bingo == bingo::kSisters) CHECK(n.mod_enemy.empty());
                if (n.bingo != bingo::kCult) continue;
                if (n.mod_enemy.empty()) {
                    CHECK(n.break_in.empty());
                    ++alone;
                    continue;
                }
                seen.insert(n.mod_enemy);
                const auto* mod = Shipped()->economy().FindEnemyMod(n.mod_enemy);
                REQUIRE(mod != nullptr);
                CHECK(mod->Wears(n.break_in));
            }
        }
    }
    CHECK(seen == std::set<std::string>{"salvador", "garrador"});  // found and a friend; Nemesis is none, Verdugo is not here
    CHECK(alone > 0);
}

// The "Los Iluminados on every map" workshop (2026-12-25, https://claude.ai/artifact/NQx2A3e9WmiVB43HPyNAfu), mix "few": "From
// arena 3, about 1 enemy in 8 in ordinary arenas is a Zealot, like the Shield Majini and the Bombers."
TEST_CASE("Los Iluminados on every map: Zealots among the Majini in every ordinary arena from arena 3, nothing of it taken", "[project-bingo]") {
    const auto c = Shipped();
    Run with(true), without(false);
    for (Run* r : {&with, &without}) r->h.rc.SetInstalledEnemyMods({"salvador"});
    const int giantArena = c->economy().ladder.Find(c->economy().project_bingo.giant.length)->arenas;
    int zealots = 0, rich = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        REQUIRE(with.Start(seed, "long"));
        REQUIRE(without.Start(seed, "long"));
        const auto& a = with.Layers();
        const auto& b = without.Layers();
        REQUIRE(a.size() == b.size());
        for (std::size_t d = 0; d < a.size(); ++d) {
            if (static_cast<int>(d) + 1 == giantArena) continue;  // its bosses are drawn with El Gigante among them
            for (std::size_t n = 0; n < a[d].size(); ++n) {
                const RunMapNode& node = a[d][n];
                const MapDef* m = c->FindMapByStage(node.map_key);
                REQUIRE(m != nullptr);
                if (node.bingo == bingo::kZealots) {
                    ++zealots;
                    CHECK(d + 1 >= 3);
                    CHECK_FALSE(m->boss);
                    CHECK_FALSE(node.champion);
                    CHECK_FALSE(node.stop);
                    CHECK(node.mod_enemy.empty());
                    // The arena it would have been, its guests, break-in, plagas and variants with it.
                    CHECK(NodeText(node) == NodeText(b[d][n]) + "!zealots");
                    rich += !node.guests.empty() || !node.break_in.empty() || !node.plagas.empty() || !node.variants.empty();
                } else if (node.bingo.empty()) {
                    // Unmarked: before arena 3, a boss's, a champion's, a stop or a mod's enemy's.
                    CHECK((d + 1 < 3 || m->boss || node.champion || node.stop || !node.mod_enemy.empty()));
                }
            }
        }
    }
    CHECK(zealots > 100);
    CHECK(rich > 20);
    // Where a mod's enemy plays (the mods folder's, or a friend of the cult's) none come: its files are enough.
    {
        REQUIRE(with.Start(3, "long"));
        RunMap map = with.h.rc.state().run_map;
        const std::optional<Place> open = Find(map.layers, bingo::kZealots);
        REQUIRE(open);
        map.layers[open->layer][open->node].mod_enemy = "salvador";
        ProjectBingoContext ctx;
        ctx.zealots = true;
        PlanProjectBingo(*c, 3, map, ctx);
        CHECK(map.layers[open->layer][open->node].bingo.empty());
        int others = 0;
        for (const auto& layer : map.layers)
            for (const RunMapNode& n : layer) others += n.bingo == bingo::kZealots;
        CHECK(others > 3);
        ctx.zealots = false;  // the part not there (the cult's files cannot come): none
        PlanProjectBingo(*c, 3, map, ctx);
        CHECK_FALSE(Find(map.layers, bingo::kZealots));
    }
    // A Zealots node saved and gone on with without the mod: the arena it was.
    REQUIRE(with.Start(7, "long"));
    REQUIRE(Find(with.Layers(), bingo::kZealots));
    REQUIRE(with.h.rc.SaveResumePoint("").ok());
    test::Harness h(Shipped(), with.h.rc.profile());
    h.rc.SetArenaPool(Pool(*Shipped()), 0);
    h.rc.SetInstalledEnemyMods({"salvador"});
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK_FALSE(Find(h.rc.state().run_map.layers, bingo::kZealots));
}

TEST_CASE("Los Iluminados on every map: about 1 in 8 of an ordinary arena's enemies a Zealot, never an elite, plaga or variant", "[project-bingo]") {
    const auto c = Shipped();
    const auto& cfg = c->economy().project_bingo;
    Run run(true, nullptr, {"short:easy", "short:hard", "long:easy", "long:hard", "boss:uEm82"});  // elites unlocked
    int zealots = 0, others = 0, elites = 0, plagas = 0, variants = 0, arenas = 0;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        for (std::size_t layer = 2; layer < 7; ++layer) {
            REQUIRE(run.Start(seed, "long"));
            const auto& layers = run.Layers();
            if (layer >= layers.size()) continue;
            std::optional<std::size_t> at;
            for (std::size_t n = 0; n < layers[layer].size() && !at; ++n)
                if (layers[layer][n].bingo == bingo::kZealots) at = n;
            if (!at) continue;
            RunController& rc = run.h.rc;
            GoTo(rc, layer, *at);
            CHECK(rc.PlannedBingo() == bingo::kZealots);
            run.h.sink.events.clear();
            REQUIRE(rc.BeginArena(10.0).ok());
            ++arenas;
            CHECK_FALSE(rc.CultArena());  // the arena's own pay, no name of theirs
            std::string used;
            for (const Event& e : run.h.sink.events) {
                if (e.type != EventType::ArenaStarted) continue;
                if (const FieldValue* v = e.Find("project_bingo")) used = std::get<std::string>(*v);
            }
            CHECK(used == "zealots");
            std::vector<std::string> who;
            double now = 11.0;
            int id = 0;
            while (!rc.director()->complete() && now < 900.0) {
                for (const SpawnRequest& r : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
                    if (r.form.empty()) {
                        ++others;
                        elites += !r.elite.empty();
                        plagas += r.plaga > 0;
                        variants += !r.variant.empty();
                    } else {
                        ++zealots;
                        CHECK(r.form == bingo::kZealot);  // never their Leader
                        CHECK(r.unit_class == cfg.cult.unit_class);
                        CHECK(r.elite.empty());
                        CHECK(r.variant.empty());
                        CHECK(r.plaga == -1);
                        CHECK(r.mod_enemy.empty());
                        CHECK(r.hp_mult == Catch::Approx(cfg.cult.hp_mult));
                        CHECK(std::find(cfg.cult.arms.begin(), cfg.cult.arms.end(), r.arm) != cfg.cult.arms.end());
                    }
                    const std::string unit = "u" + std::to_string(id++);
                    rc.DirectorSpawned(r.ticket, unit);
                    who.push_back(unit);
                }
                if (!who.empty()) {
                    KillEvent kill;
                    kill.now = now;
                    kill.by_player = true;
                    kill.enemy_id = who.front();
                    (void)rc.OnEnemyKilled(kill);
                    who.erase(who.begin());
                }
                now += 1.0;
            }
        }
    }
    REQUIRE(arenas > 20);
    const double share = static_cast<double>(zealots) / static_cast<double>(zealots + others);
    INFO(zealots << " Zealots of " << zealots + others << " in " << arenas << " arenas");
    CHECK(share > 0.08);
    CHECK(share < 0.18);
    // The others still have theirs.
    CHECK(elites > 0);
    CHECK(plagas + variants > 0);

    // Their files could not be read: the arena as it was, no Zealot.
    Run plain(true);
    plain.h.rc.SetBingoReady({});
    REQUIRE(plain.Start(3, "long"));
    const std::optional<Place> where = Find(plain.Layers(), bingo::kZealots);
    REQUIRE(where);
    GoTo(plain.h.rc, where->layer, where->node);
    REQUIRE(plain.h.rc.BeginArena(10.0).ok());
    for (double t = 11.0; t < 40.0; t += 1.0)
        for (const SpawnRequest& r : plain.h.rc.DirectorTick(t, std::array<double, 3>{0, 0, 0})) CHECK(r.form.empty());
}

TEST_CASE("Los Iluminados on every map: their arena says it is far from home on any map not theirs", "[project-bingo]") {
    const auto c = Shipped();
    const auto& cfg = c->economy().project_bingo.cult;
    CHECK(CultLine(*c, 0) == "You hear chanting. Far from home.");
    CHECK(CultLine(*c, 109) == cfg.line_away);
    // A map of its own (Cult::maps) has the plain line; so does every map when no line away is set.
    const auto with = [](const std::function<void(json&)>& edit) {
        ContentSources src = ReadContentSources(test::ConfigDir());
        json eco = json::parse(src.economy);
        edit(eco["project_bingo"]["cult"]);
        src.economy = eco.dump();
        return test::Load(src);
    };
    const auto own = with([](json& cult) { cult["maps"] = {0}; });
    CHECK(CultLine(*own, 0) == "You hear chanting.");
    CHECK(CultLine(*own, 2) == "You hear chanting. Far from home.");
    const auto none = with([](json& cult) { cult.erase("line_away"); });
    CHECK(CultLine(*none, 2) == "You hear chanting.");
}

// ... extras "feat": "Clear Los Iluminados' arena (Project Bingo) on 5 different maps", solo and online, each player's own.
TEST_CASE("Los Iluminados on every map: MISSIONARIES counts each map their arena was cleared on once", "[project-bingo][achievements]") {
    const auto c = Shipped();
    std::vector<achievements::CharacterName> names;
    for (const CharacterDef& ch : c->characters())
        if (ch.enabled && !ch.tester_only) names.push_back({ch.id, ch.name, ch.short_name});
    std::string error;
    auto cat = achievements::LoadCatalogue(test::ReadText(test::ConfigDir() / "achievements.json"), names, &error);
    INFO(error);
    REQUIRE(cat);
    const auto it = std::find_if(cat->list.begin(), cat->list.end(), [](const auto& d) { return d.id == "feat-missionaries"; });
    REQUIRE(it != cat->list.end());
    CHECK(it->name == "Missionaries");
    CHECK(it->target == 5);
    Profile p;
    p.achievements.counters["cult_maps"] = 4;
    CHECK(achievements::ProgressOf(*cat, *it, p, {}).count == 4);
    CHECK(achievements::NearText({"feat-missionaries", "Missionaries", "cult_maps", 1}) == "1 MAP TO GO");
    CHECK(achievements::Award(*cat, p, {}, {}, "").empty());
    p.achievements.counters["cult_maps"] = 5;
    const auto earned = achievements::Award(*cat, p, {}, {}, "");
    REQUIRE(earned.size() == 1);
    CHECK(earned[0].id == "feat-missionaries");
    const auto shared = std::make_shared<const achievements::Catalogue>(*cat);

    // Solo: each cult arena cleared counts its map, once; an ordinary arena (the Zealots among the Majini's too) none.
    Run run(true);
    run.h.rc.SetAchievements(shared);
    run.h.rc.SetReceiptContext(ReceiptContext{"test", false});
    const auto fight = [](RunController& rc) {
        std::vector<std::string> who;
        double now = 11.0;
        int id = 0;
        while (!rc.director()->complete() && now < 900.0) {
            for (const SpawnRequest& r : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
                const std::string unit = "u" + std::to_string(id++);
                rc.DirectorSpawned(r.ticket, unit);
                who.push_back(unit);
            }
            if (!who.empty()) {
                KillEvent kill;
                kill.now = now;
                kill.by_player = true;
                kill.enemy_id = who.front();
                (void)rc.OnEnemyKilled(kill);
                who.erase(who.begin());
            }
            now += 1.0;
        }
        REQUIRE(rc.director()->complete());
        REQUIRE(rc.CompleteArena(now + 1.0).ok());
    };
    std::map<std::string, int> cleared;  // map id -> cult arenas cleared there
    for (std::uint64_t seed = 1; seed <= 16; ++seed) {
        for (const std::string_view part : {bingo::kCult, bingo::kZealots}) {
            REQUIRE(run.Start(seed, "short"));
            const std::optional<Place> at = Find(run.Layers(), part);
            if (!at) continue;
            GoTo(run.h.rc, at->layer, at->node);
            REQUIRE(run.h.rc.BeginArena(10.0).ok());
            CHECK(run.h.rc.CultArena() == (part == bingo::kCult));
            const MapDef* m = c->FindMapByStage(run.Layers()[at->layer][at->node].map_key);
            REQUIRE(m != nullptr);
            fight(run.h.rc);
            if (part == bingo::kCult) ++cleared[m->id];
        }
    }
    REQUIRE(cleared.size() > 1);
    const auto& counters = run.h.rc.profile().achievements.counters;
    CHECK(counters.at("cult_maps") == static_cast<std::int64_t>(cleared.size()));
    for (const auto& [id, n] : cleared) CHECK(counters.at("cult_map:" + id) == n);

    // Online: this PC's record of the arena says it was theirs (OnlineArenaEarnings::cult); a wipe counts nothing.
    test::Harness h(c);
    h.rc.SetAchievements(shared);
    h.rc.SetClockHour([] { return 12; });
    const auto& credits = c->economy().credits;
    const auto paid = static_cast<std::int64_t>(std::llround(static_cast<double>(credits.per_kill) * 6 +
                                                             static_cast<double>(credits.per_arena_clear) * credits.rating_mult[RatingIndex(Rating::A)]));
    OnlineArenaEarnings a{30, 6, paid, Rating::A, false};
    a.own_kills = 3;
    a.stage = 0;
    a.cult = true;
    const std::string who = names.front().id;
    const auto online = [&] { return h.rc.profile().achievements.counters.count("cult_maps") ? h.rc.profile().achievements.counters.at("cult_maps") : 0; };
    REQUIRE(h.rc.RecordOnlineEarnings(9, who, 1, a).ok());
    CHECK(online() == 1);
    REQUIRE(h.rc.RecordOnlineEarnings(9, who, 2, a).ok());  // the same map again
    CHECK(online() == 1);
    auto plain = a;
    plain.stage = 2;
    plain.cult = false;  // an ordinary arena on another map
    REQUIRE(h.rc.RecordOnlineEarnings(9, who, 3, plain).ok());
    CHECK(online() == 1);
    OnlineArenaEarnings wipe{30, 2, static_cast<std::int64_t>(std::llround(static_cast<double>(credits.per_kill) * 2)), std::nullopt, false};
    wipe.stage = 3;
    wipe.cult = true;
    const Status wiped = h.rc.RecordOnlineEarnings(9, who, 4, wipe);
    INFO(wiped.message);
    REQUIRE(wiped.ok());
    CHECK(online() == 1);
}

TEST_CASE("Project Bingo: the cult's arena is all Zealots with one Leader at a time, and pays x1.5", "[project-bingo]") {
    Run run(true);
    std::uint64_t seed = 1;
    std::optional<Place> at;
    for (; seed < 50 && !at; ++seed) {
        REQUIRE(run.Start(seed, "short"));
        at = Find(run.Layers(), bingo::kCult);
    }
    REQUIRE(at);
    --seed;
    RunController& rc = run.h.rc;
    const auto& cfg = Shipped()->economy().project_bingo;
    GoTo(rc, at->layer, at->node);
    CHECK(rc.PlannedBingo() == bingo::kCult);
    REQUIRE(rc.BeginArena(10.0).ok());
    CHECK(rc.CultArena());
    REQUIRE(rc.director() != nullptr);
    CHECK(rc.director()->map().max_alive <= cfg.cult.max_alive);
    std::map<std::string, int> forms, alive;
    std::map<std::string, std::string> who;
    std::vector<std::int64_t> pays;  // each kill's Naira
    double now = 11.0;
    int id = 0, most = 0;
    while (!rc.director()->complete() && now < 900.0) {
        for (const SpawnRequest& r : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
            CHECK(r.unit_class == "uEm10");
            CHECK(r.elite.empty());
            CHECK(r.variant.empty());
            CHECK(r.plaga == -1);
            CHECK((r.form == bingo::kZealot || r.form == bingo::kLeader));
            CHECK(r.hp_mult == Catch::Approx(r.form == bingo::kLeader ? 2.0 : 1.15));
            CHECK(std::find(cfg.cult.arms.begin(), cfg.cult.arms.end(), r.arm) != cfg.cult.arms.end());
            ++forms[r.form];
            const std::string unit = "u" + std::to_string(id++);
            who[unit] = r.form;
            most = std::max(most, ++alive[r.form] * (r.form == bingo::kLeader));
            rc.DirectorSpawned(r.ticket, unit);
        }
        if (!who.empty()) {
            KillEvent kill;
            kill.now = now;
            kill.by_player = true;
            kill.enemy_id = who.begin()->first;
            pays.push_back(rc.OnEnemyKilled(kill).supplies_awarded);
            --alive[who.begin()->second];
            who.erase(who.begin());
        }
        now += 1.0;
    }
    CHECK(forms[std::string(bingo::kZealot)] > 5);
    REQUIRE(pays.size() > 10);
    CHECK(most <= 1);
    REQUIRE(rc.CompleteArena(now + 1.0).ok());
    // MISSIONARIES (the "Los Iluminados on every map" workshop, 2026-12-25): its map counted once (achievements below).
    CHECK(rc.profile().achievements.counters.count("cult_maps") == 0);  // no catalogue here: nothing counts

    // The same arena where the mod's files could not be read: an ordinary one, at its ordinary pay.
    Run plain(true);
    plain.h.rc.SetBingoReady({});
    REQUIRE(plain.Start(seed, "short"));
    RunController& other = plain.h.rc;
    GoTo(other, at->layer, at->node);
    REQUIRE(other.BeginArena(10.0).ok());
    CHECK_FALSE(other.CultArena());
    std::int64_t cult = 0, ordinary = 0;
    id = 0;
    for (double t = 11.0; id < 10 && t < 200.0; t += 1.0) {
        for (const SpawnRequest& r : other.DirectorTick(t, std::array<double, 3>{0, 0, 0})) {
            CHECK(r.form.empty());
            if (id >= 10) continue;
            const std::string unit = "u" + std::to_string(id);
            other.DirectorSpawned(r.ticket, unit);
            KillEvent kill;
            kill.now = t;
            kill.by_player = true;
            kill.enemy_id = unit;
            ordinary += other.OnEnemyKilled(kill).supplies_awarded;
            cult += pays[static_cast<std::size_t>(id++)];
        }
    }
    REQUIRE(id == 10);
    REQUIRE(ordinary > 0);
    CHECK(static_cast<double>(cult) / static_cast<double>(ordinary) == Catch::Approx(1.5).margin(0.05));
}

// MrPatriot's report of 2026-12-19 ("Los Iluminados" where the map's name goes): the run map names the cult's arena by its map,
// with the cult as a tag on its picture.
TEST_CASE("Project Bingo: the run map names Los Iluminados' arena by its map, the cult a tag", "[project-bingo]") {
    Run run(true);
    std::optional<Place> at;
    for (std::uint64_t seed = 1; seed < 50 && !at; ++seed) {
        REQUIRE(run.Start(seed, "short"));
        at = Find(run.Layers(), bingo::kCult);
    }
    REQUIRE(at);
    const RunSnapshot s = run.h.rc.Snapshot(1.0);
    const auto map = rmre5::runmapview::Make(s.run_map, {}, {});
    const RunMapNode& planned = run.Layers()[at->layer][at->node];
    const MapDef* m = Shipped()->FindMapByStage(planned.map_key);
    REQUIRE(m != nullptr);
    const auto& node = map.layers[at->layer][at->node];
    CHECK(node.name == m->name);
    CHECK(node.name != Shipped()->economy().project_bingo.cult.name);
    CHECK(node.event == "LOS ILUMINADOS");
    for (std::size_t d = 0; d < map.layers.size(); ++d) {
        for (std::size_t n = 0; n < map.layers[d].size(); ++n) {
            if (d != at->layer || n != at->node) CHECK(map.layers[d][n].event.empty());
        }
    }
    // With the mod gone (a saved run gone on with without it), the same run's map has no tag.
    run.h.rc.SetProjectBingo({});
    const auto plain = rmre5::runmapview::Make(run.h.rc.Snapshot(1.0).run_map, {}, {});
    CHECK(plain.layers[at->layer][at->node].event.empty());
    CHECK(plain.layers[at->layer][at->node].name == m->name);
}

TEST_CASE("Project Bingo: an arena whose part does not fit, or whose mod is gone, is the one it would have been", "[project-bingo]") {
    Run with(true), without(false);
    for (Run* r : {&with, &without}) r->h.rc.SetInstalledEnemyMods({"salvador"});
    with.h.rc.SetBingoReady({});
    std::map<std::string, int> tried, rich;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        for (const std::string_view part : {bingo::kCult, bingo::kSisters}) {
            REQUIRE(with.Start(seed, "short"));
            REQUIRE(without.Start(seed, "short"));
            const std::optional<Place> at = Find(with.Layers(), part);
            if (!at) continue;
            ++tried[std::string(part)];
            const RunMapNode& plain = without.Layers()[at->layer][at->node];
            rich[std::string(part)] += !plain.guests.empty() || !plain.break_in.empty() || !plain.variants.empty() || !plain.plagas.empty();
            for (Run* r : {&with, &without}) GoTo(r->h.rc, at->layer, at->node);
            REQUIRE(with.h.rc.PlannedTaken() != nullptr);  // the stage loads both
            CHECK(with.h.rc.PlannedTaken()->break_in == plain.break_in);
            CHECK(without.h.rc.PlannedTaken() == nullptr);
            const auto started = [&](Run& r) {
                REQUIRE(r.h.rc.BeginArena(10.0).ok());
                std::pair<std::string, std::string> out;  // what the arena was made with, what the log says of the mod
                for (const Event& e : r.h.sink.events) {
                    if (e.type != EventType::ArenaStarted) continue;
                    out = {};
                    for (const char* key : {"guests", "break_in"}) out.first += std::get<std::string>(*e.Find(key)) + ";";
                    if (const FieldValue* v = e.Find("project_bingo")) out.second = std::get<std::string>(*v);
                }
                for (const MapEnemy& e : r.h.rc.director()->map().roster) out.first += " " + e.unit_class;
                return out;
            };
            const RunMapNode was = plain;
            const auto a = started(with), b = started(without);
            CHECK(a.first == b.first);
            CHECK(a.second == std::string(part) + "_not_ready");
            CHECK(b.second.empty());
            CHECK(NodeText(with.Layers()[at->layer][at->node]) == NodeText(was));
            CHECK_FALSE(with.h.rc.CultArena());
        }
    }
    for (const std::string_view part : {bingo::kCult, bingo::kSisters}) {
        CHECK(tried[std::string(part)] > 3);
        CHECK(rich[std::string(part)] > 1);
    }
    // Saved with the mod and gone on with without it: every arena of the run.
    int marks = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        REQUIRE(with.Start(seed, "short"));
        REQUIRE(without.Start(seed, "short"));
        for (const auto& layer : with.Layers()) marks += static_cast<int>(std::count_if(layer.begin(), layer.end(), [](const RunMapNode& n) { return !n.bingo.empty(); }));
        REQUIRE(with.h.rc.SaveResumePoint("").ok());
        test::Harness h(Shipped(), with.h.rc.profile());
        h.rc.SetArenaPool(Pool(*Shipped()), 0);
        h.rc.SetInstalledEnemyMods({"salvador"});
        REQUIRE(h.rc.ResumeRun().ok());
        const auto& layers = h.rc.state().run_map.layers;
        for (std::size_t d = 0; d + 1 < layers.size(); ++d) {
            for (std::size_t n = 0; n < layers[d].size(); ++n) CHECK(NodeText(layers[d][n]) == NodeText(without.Layers()[d][n]));
        }
    }
    CHECK(marks > 3);
}

TEST_CASE("Project Bingo: the Bella Sisters come as two, halfway, once", "[project-bingo]") {
    MapDef map;
    map.id = "test";
    map.stage = 4;
    map.max_alive = 3;
    map.min_player_distance = 0.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}, {2000, 0, 2000}, {3000, 0, 0}};
    map.roster = {MapEnemy{"uEm14", {}, {}, 1, 1.0}};
    ArenaThreat threat;
    threat.break_in = SistersBreakIn(Shipped()->economy().project_bingo, 1.0);
    const auto play = [&](int budget, int refusals) {
        Director d(map, budget, 1, 7, threat);
        std::vector<std::pair<int, SpawnRequest>> sisters;  // how many were dead when she came
        int dead = 0, id = 0;
        double now = 0.0;
        while (!d.complete() && now < 400.0) {
            for (const SpawnRequest& r : d.Tick(now, std::array<double, 3>{0, 0, 0})) {
                if (!r.form.empty()) {
                    if (refusals > 0) {
                        --refusals;
                        d.SpawnFailed(r.ticket);
                        continue;
                    }
                    sisters.emplace_back(dead, r);
                }
                const std::string unit = "u" + std::to_string(id++);
                d.Spawned(r.ticket, unit);
                if (d.Died(unit)) ++dead;
            }
            now += 0.25;
        }
        CHECK(d.complete());
        CHECK(dead == budget);
        return sisters;
    };
    const auto two = play(10, 0);
    REQUIRE(two.size() == 2);
    CHECK(two[0].first >= 5);
    CHECK(two[0].second.form == bingo::kSisterA);
    CHECK(two[1].second.form == bingo::kSisterB);
    for (const auto& [dead, r] : two) {
        CHECK(r.unit_class == "uEm22");
        CHECK(r.hp == 4000);
        CHECK(r.break_in);
        CHECK(r.break_in_name == "Bella Sisters");
    }
    CHECK(two[0].second.pos != two[1].second.pos);
    for (const auto& b : {threat.break_in->enemy, *threat.break_in->partner}) CHECK(b.special);  // big ones, for their points
    // Refused spawns are asked for again; both still come.
    CHECK(play(10, 3).size() == 2);
    // The smallest arenas end all the same, with as many of them as there is room for.
    for (const int budget : {1, 2, 3, 4}) CHECK(play(budget, 0).size() == static_cast<std::size_t>(budget < 2 ? 0 : budget < 4 ? 1 : 2));
}

TEST_CASE("Project Bingo: both Sisters come into a full house on a small budget", "[project-bingo]") {
    // Ascension's Crowded and Higher threat on outskirts_patrol: 25 enemies, 12 of them at once, killed one by one.
    MapDef map;
    map.id = "test";
    map.stage = 4;
    map.max_alive = 12;
    map.min_player_distance = 0.0;
    for (int i = 0; i < 30; ++i) map.points.push_back({i * 1000.0, 0, 0});
    map.roster = {MapEnemy{"uEm14", {}, {}, 1, 1.0}};
    ArenaThreat threat;
    threat.break_in = SistersBreakIn(Shipped()->economy().project_bingo, 1.0);
    Director d(map, 25, 1, 7, threat);
    std::vector<std::string> alive;
    int sisters = 0, id = 0, dead = 0, most = 0;
    for (double now = 0.0; !d.complete() && now < 600.0; now += 2.0) {
        for (const SpawnRequest& r : d.Tick(now, std::array<double, 3>{0, 0, 0})) {
            sisters += !r.form.empty();
            // The Sisters last: the regular ones fall first.
            const std::string unit = (r.form.empty() ? "a" : "z") + std::to_string(id++);
            d.Spawned(r.ticket, unit);
            alive.push_back(unit);
        }
        most = std::max(most, static_cast<int>(alive.size()));
        if (alive.empty()) continue;
        const auto next = std::min_element(alive.begin(), alive.end());
        if (d.Died(*next)) ++dead;
        alive.erase(next);
    }
    CHECK(most >= 12);
    CHECK(sisters == 2);
    CHECK(dead == 25);
    CHECK(d.complete());
}

TEST_CASE("Project Bingo: El Gigante is one of arena 8's bosses, not its Nightmare before he was beaten, and his win is its simple one", "[project-bingo]") {
    const int key = Shipped()->economy().project_bingo.giant.key;
    // The Boss Alternative workshop (2026-12-17; t-gig "wait"): as likely as each of the others to be the simple boss, not
    // the Nightmare until he was beaten as he is (the Nightmare El Gigante workshop, 2026-12-23: below), and never without the mod. Before the length's first win its arena has the simple one alone.
    Run fresh(true, nullptr, {"short:easy", "short:hard"});
    REQUIRE(fresh.Start(1, "long"));
    CHECK(fresh.Layers()[3].size() == 2);
    CHECK(fresh.Layers()[7].size() == 1);
    Run off(false, nullptr, {"short:easy", "short:hard", "long:easy"});
    Run on(true, nullptr, {"short:easy", "short:hard", "long:easy"});
    std::map<int, int> simple, hard;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        REQUIRE(on.Start(seed, "long"));
        REQUIRE(off.Start(seed, "long"));
        const auto& layer = on.Layers()[7];
        REQUIRE(layer.size() == 2);
        CHECK(layer[0].map_key != layer[1].map_key);
        CHECK(layer[0].nightmare.empty());
        CHECK_FALSE(layer[1].nightmare.empty());
        ++simple[layer[0].map_key];
        ++hard[layer[1].map_key];
        for (const RunMapNode& n : off.Layers()[7]) CHECK(n.map_key != key);
        for (const RunMapNode& n : on.Layers()[6]) CHECK(n.next == std::vector<int>{0, 1});
    }
    CHECK(simple[key] > 25);  // about one in four
    CHECK(hard.count(key) == 0);

    // Beaten, he is the length's simple win: its Nightmare opens the marathon.
    RunController& rc = on.h.rc;
    REQUIRE(on.Start(GiantSeed(on), "long"));
    GoTo(rc, 7, 0);
    CHECK(rc.PlannedBingo() == bingo::kGiant);
    REQUIRE(rc.BeginArena(10.0).ok());
    const auto spawns = rc.DirectorTick(11.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].unit_class == "uEm45");
    CHECK(spawns[0].form == bingo::kElGigante);
    CHECK(spawns[0].boss);
    CHECK(spawns[0].hp == 19500);  // the long length's bosses have 1.3 times theirs
    // The Savanna has no hourglass of its own: the mod's one near the start; it starts a boss's mission, none that counts on a knife.
    CHECK(rc.director()->hourglasses().size() == 1);
    CHECK(rc.OnBonusTime(11.5, {}) == -1.0);  // waits for him
    rc.DirectorSpawned(spawns[0].ticket, "boss");
    MissionContext card;
    card.boss_here = true;
    REQUIRE(rc.OnBonusTime(20.0, card) == 1.0);
    const MissionDef* mission = Shipped()->missions().Find(rc.state().arenas.back().bonus.id);
    REQUIRE(mission != nullptr);
    CHECK(IsBossKind(mission->kind));
    const auto& unreached = Shipped()->missions().bonus_time.no_melee_bosses;
    CHECK(std::find(unreached.begin(), unreached.end(), "uEm45") != unreached.end());
    KillEvent kill;
    kill.now = 60.0;
    kill.by_player = true;
    kill.enemy_id = "boss";
    REQUIRE(rc.OnEnemyKilled(kill).counted);
    REQUIRE(rc.CompleteArena(61.0).ok());
    CHECK(rc.state().ladder_beaten == std::vector<std::string>{"long:easy"});
    CHECK(rc.profile().stats.bosses_beaten.count("long:hard") == 0);
    CHECK(rc.profile().stats.bosses_beaten.count("boss:el_gigante") == 1);
    CHECK(rc.profile().stats.bosses_beaten.count("boss:uEm45") == 0);
}

// ---- Nightmare El Gigante (the Nightmare El Gigante workshop, desk nightmare-version-of-el-gigante, answered 2026-12-23): his
// Nightmare drawn once he was beaten as he is ("beaten"); two of them ("two"), the second after the first climb ("climb"), with
// 60% of the health and one climb ("part"), ash grey ("ash") ----

namespace {
// A long run's seed whose arena 8 has his Nightmare (node 1).
std::uint64_t GiantNightmareSeed(Run& run) {
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        if (!run.Start(seed, "long")) continue;
        const auto& layer = run.Layers()[7];
        if (layer.size() == 2 && Shipped()->economy().project_bingo.IsGiant(layer[1].map_key) && !layer[1].nightmare.empty()) return seed;
    }
    FAIL("no seed draws his Nightmare");
    return 0;
}

KillEvent KillOf(const std::string& id, double now) {
    KillEvent k;
    k.now = now;
    k.by_player = true;
    k.enemy_id = id;
    k.target_is_boss = true;
    return k;
}
}  // namespace

TEST_CASE("Nightmare El Gigante: drawn for arena 8 only once he was beaten as he is, as likely as the others then", "[project-bingo][nightmare]") {
    const int key = Shipped()->economy().project_bingo.giant.key;
    Run before(true, nullptr, {"short:easy", "short:hard", "long:easy"});
    Run after(true, nullptr, {"short:easy", "short:hard", "long:easy", "boss:el_gigante"});
    Run noMod(false, nullptr, {"short:easy", "short:hard", "long:easy", "boss:el_gigante"});
    std::map<int, int> hard;
    int hardBefore = 0;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        REQUIRE(before.Start(seed, "long"));
        REQUIRE(after.Start(seed, "long"));
        REQUIRE(noMod.Start(seed, "long"));
        hardBefore += before.Layers()[7].back().map_key == key ? 1 : 0;
        const auto& layer = after.Layers()[7];
        REQUIRE(layer.size() == 2);
        CHECK(layer[0].map_key != layer[1].map_key);
        ++hard[layer[1].map_key];
        if (layer[1].map_key == key) CHECK(layer[1].nightmare == std::vector<std::string>{std::string(nightmare::kOwn)});
        for (const RunMapNode& n : noMod.Layers()[7]) CHECK(n.map_key != key);  // without the mod, never
    }
    CHECK(hardBefore == 0);
    CHECK(hard[key] > 25);  // about one in four, as each of the others
    // Swift and Last stand are never his (decided on the page), nor any mutator before the endless run's mix: his own is all.
    const auto& cfg = Shipped()->economy().nightmare;
    for (std::string_view m : {nightmare::kSwift, nightmare::kLastStand, nightmare::kVampiric}) {
        const auto* mut = cfg.Find(m);
        REQUIRE(mut != nullptr);
        CHECK(mut->never.count("uEm45") == 1);
    }
}

TEST_CASE("Nightmare El Gigante: the second walks in only once the first climb is done, at 60%, ash grey; both have to fall", "[project-bingo][nightmare]") {
    const int key = Shipped()->economy().project_bingo.giant.key;
    Run run(true, nullptr, {"short:easy", "short:hard", "long:easy", "boss:el_gigante"});
    REQUIRE(run.Start(GiantNightmareSeed(run), "long"));
    RunController& rc = run.h.rc;
    // The shipped achievements: his win earns his own feat (its key his form's: nightmare_boss:el_gigante).
    std::string achError;
    auto catalogue = achievements::LoadCatalogue(test::ReadText(test::ConfigDir() / "achievements.json"), {}, &achError);
    INFO(achError);
    REQUIRE(catalogue.has_value());
    rc.SetAchievements(std::make_shared<const achievements::Catalogue>(std::move(*catalogue)));
    rc.SetReceiptContext(ReceiptContext{"test", false});
    GoTo(rc, 7, 1);
    REQUIRE(rc.PlannedMapKey() == key);
    REQUIRE(rc.BeginArena(10.0).ok());
    REQUIRE(rc.Nightmare() != nullptr);
    CHECK(rc.Nightmare()->name == "Nightmare El Gigante");
    const auto* own = rc.Nightmare()->own;
    REQUIRE(own != nullptr);
    CHECK(own->second_class == "uEm45");
    CHECK(own->second_name == "Second El Gigante");
    CHECK(own->second_tint == "ash");
    CHECK(own->second_after == "climb");
    CHECK(own->second_line == "The ground shakes again.");
    CHECK(own->SecondTuning("shot_share", 0.0) == Catch::Approx(0.5));
    CHECK(own->SecondTuning("cut_share", 0.0) == Catch::Approx(0.5));
    CHECK(rc.RemainingEnemies() == 2);  // both have to fall
    // The first alone, however long the fight goes without a climb: the second is on call, never written off meanwhile.
    std::vector<SpawnRequest> all;
    for (double now = 11.0; now < 200.0; now += 5.0) {
        for (const SpawnRequest& s : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
            rc.DirectorSpawned(s.ticket, s.boss ? "first" : "second");
            all.push_back(s);
        }
    }
    REQUIRE(all.size() == 1);
    CHECK(all[0].boss);
    CHECK(all[0].form == bingo::kElGigante);
    CHECK(all[0].hp == 19500);
    CHECK(rc.NightmareSecond() == Director::SecondBoss::Coming);
    CHECK(rc.director()->SecondOnCall());
    // The first climb: called once, then he comes, El Gigante himself (his form) at 60% of the first's health.
    CHECK(rc.CallNightmareSecond(200.0));
    CHECK_FALSE(rc.CallNightmareSecond(201.0));
    CHECK_FALSE(rc.director()->SecondOnCall());
    for (double now = 202.0; now < 210.0 && all.size() < 2; now += 1.0) {
        for (const SpawnRequest& s : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
            rc.DirectorSpawned(s.ticket, "second");
            all.push_back(s);
        }
    }
    REQUIRE(all.size() == 2);
    const SpawnRequest& second = all[1];
    CHECK(second.second_boss);
    CHECK(second.unit_class == "uEm45");
    CHECK(second.form == bingo::kElGigante);
    CHECK(second.break_in_name == "Second El Gigante");
    CHECK(second.hp == 11700);  // 60% of 15,000, the long length's x1.3 (the workshop's "11,700 at arena 8")
    CHECK(rc.NightmareSecond() == Director::SecondBoss::Standing);
    REQUIRE(rc.OnEnemyKilled(KillOf("first", 230.0)).counted);
    CHECK_FALSE(rc.IsArenaComplete());
    REQUIRE(rc.OnEnemyKilled(KillOf("second", 260.0)).counted);
    REQUIRE(rc.IsArenaComplete());
    const Result<ArenaResult> r = rc.CompleteArena(261.0);
    REQUIRE(r.ok());
    CHECK(r.value().nightmare == "Nightmare El Gigante");
    CHECK(rc.state().ladder_beaten == std::vector<std::string>{"long:hard"});
    CHECK(rc.profile().stats.bosses_beaten.count("nightmare:uEm45") == 1);  // Sweet Dreams' count (nightmare_bosses)
    const auto earned = rc.TakeAchievements();
    CHECK(std::any_of(earned.begin(), earned.end(), [](const achievements::Earned& e) { return e.id == "feat-nm-gigante"; }));
}

TEST_CASE("Nightmare El Gigante: the first fallen with no climb called (a way round the climb), the second comes all the same", "[project-bingo][nightmare]") {
    Run run(true, nullptr, {"short:easy", "short:hard", "long:easy", "boss:el_gigante"});
    REQUIRE(run.Start(GiantNightmareSeed(run), "long"));
    RunController& rc = run.h.rc;
    GoTo(rc, 7, 1);
    REQUIRE(rc.BeginArena(10.0).ok());
    std::vector<SpawnRequest> all;
    const auto tick = [&](double now) {
        for (const SpawnRequest& s : rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
            rc.DirectorSpawned(s.ticket, s.boss ? "first" : "second");
            all.push_back(s);
        }
    };
    tick(11.0);
    REQUIRE(all.size() == 1);
    REQUIRE(rc.OnEnemyKilled(KillOf("first", 20.0)).counted);
    CHECK_FALSE(rc.IsArenaComplete());  // the arena waits for the second
    for (double now = 21.0; now < 30.0 && all.size() < 2; now += 1.0) tick(now);
    REQUIRE(all.size() == 2);
    CHECK(all[1].second_boss);
    CHECK_FALSE(rc.director()->SecondOnCall());
    REQUIRE(rc.OnEnemyKilled(KillOf("second", 40.0)).counted);
    CHECK(rc.IsArenaComplete());
}

TEST_CASE("Nightmare El Gigante: the test switch makes him arena 4's Nightmare whatever was beaten", "[project-bingo][nightmare]") {
    const int key = Shipped()->economy().project_bingo.giant.key;
    Run run(true, nullptr, {});
    run.h.rc.SetNightmareGiganteTest(true);
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        REQUIRE(run.Start(seed, "short"));
        const auto& layer = run.Layers()[3];
        REQUIRE(layer.size() == 2);
        CHECK(layer[0].map_key != key);
        CHECK(layer[1].map_key == key);
        CHECK(layer[1].nightmare == std::vector<std::string>{std::string(nightmare::kOwn)});
    }
    // Without the mod nothing changes.
    Run plain(false, nullptr, {});
    plain.h.rc.SetNightmareGiganteTest(true);
    REQUIRE(plain.Start(1, "short"));
    for (const RunMapNode& n : plain.Layers()[3]) CHECK(n.map_key != key);
}

TEST_CASE("Project Bingo: El Gigante's files missing at the last moment, the map's heavyweight fights instead", "[project-bingo]") {
    Run run(true, nullptr, {"short:easy", "short:hard", "long:easy"});
    REQUIRE(run.Start(GiantSeed(run), "long"));
    RunController& rc = run.h.rc;
    rc.SetBingoReady({});
    GoTo(rc, 7, 0);
    REQUIRE(rc.BeginArena(10.0).ok());
    const auto spawns = rc.DirectorTick(11.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].unit_class == "uEm20");  // the Savanna's Executioner Majini
    CHECK(spawns[0].form.empty());
    // What the screen calls him (mod.cpp ArenaBossNow): himself, not El Gigante.
    REQUIRE(rc.BossFellBack());
    REQUIRE(rc.director()->map().boss);
    CHECK(rc.director()->map().boss->name == "Executioner Majini");
    rc.DirectorSpawned(spawns[0].ticket, "boss");
    KillEvent kill;
    kill.now = 60.0;
    kill.by_player = true;
    kill.enemy_id = "boss";
    REQUIRE(rc.OnEnemyKilled(kill).counted);
    REQUIRE(rc.CompleteArena(61.0).ok());
    CHECK(rc.profile().stats.bosses_beaten.count("long:hard") == 0);
    CHECK(rc.profile().stats.bosses_beaten.count("boss:el_gigante") == 0);
}

TEST_CASE("Project Bingo: online the host's run plans what both PCs run; never in a daily or a style run", "[project-bingo]") {
    Run run(true);
    run.h.rc.SetInstalledEnemyMods({"salvador"});
    const auto clean = [&] {
        for (const auto& layer : run.Layers()) {
            for (const RunMapNode& n : layer) {
                CHECK(n.bingo.empty());
                CHECK_FALSE(Shipped()->economy().project_bingo.IsGiant(n.map_key));
            }
        }
    };
    RunControllerOptions online;
    online.capabilities = Capabilities::All();
    online.online = true;
    Profile p;
    p.stats.bosses_beaten = {"short:easy", "short:hard"};
    // Online (2026-12-25, desk project-bingo-online): the host's session holds the parts both PCs run, and its run plans them
    // as solo's; El Gigante only among its boss arenas (none here: the online bosses off).
    const auto plan = [&](const StringSet& parts, std::set<std::string>& seen) {
        RunController host(Shipped(), p, online);
        host.SetArenaPool(Pool(*Shipped()), 0);
        host.SetProjectBingo(parts);
        for (std::uint64_t seed = 1; seed <= 30; ++seed) {
            (void)host.AbandonRun(0.0);
            (void)host.EndRun();
            const Status s = host.StartRun(run.who, seed, "", "long");
            INFO(s.message);
            REQUIRE(s.ok());
            for (const auto& layer : host.state().run_map.layers) {
                for (const RunMapNode& n : layer) {
                    if (!n.bingo.empty()) seen.insert(n.bingo);
                    CHECK_FALSE(Shipped()->economy().project_bingo.IsGiant(n.map_key));
                }
            }
        }
    };
    std::set<std::string> both, cultOnly, none;
    plan(kAllParts, both);
    CHECK(both.count(std::string(bingo::kCult)) == 1);
    CHECK(both.count(std::string(bingo::kSisters)) == 1);
    plan({std::string(bingo::kCult)}, cultOnly);  // the partner's PC may not run the Sisters: only the cult (and its Zealots)
    CHECK(cultOnly == std::set<std::string>{std::string(bingo::kCult), std::string(bingo::kZealots)});
    plan({}, none);  // the partner runs none of it (or another version): an online run without it
    CHECK(none.empty());
    // The host's test switch (adapter.json "test_project_bingo") plans as solo's: the cult in arena 2, the Sisters in 3.
    {
        RunController host(Shipped(), p, online);
        host.SetArenaPool(Pool(*Shipped()), 0);
        host.SetProjectBingo(kAllParts);
        host.SetProjectBingoTest(true);
        for (std::uint64_t seed = 1; seed <= 10; ++seed) {
            (void)host.AbandonRun(0.0);
            (void)host.EndRun();
            REQUIRE(host.StartRun(run.who, seed, "", "short").ok());
            const auto& layers = host.state().run_map.layers;
            REQUIRE(layers.size() >= 3);
            CHECK(std::any_of(layers[1].begin(), layers[1].end(), [](const RunMapNode& n) { return n.bingo == bingo::kCult; }));
            CHECK(std::any_of(layers[2].begin(), layers[2].end(), [](const RunMapNode& n) { return n.bingo == bingo::kSisters; }));
        }
    }
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        (void)run.h.rc.AbandonRun(0.0);
        (void)run.h.rc.EndRun();
        const Status s = run.h.rc.StartStyleRun(run.who, seed);
        INFO(s.message);
        REQUIRE(s.ok());
        REQUIRE(run.h.rc.state().style);
        clean();
    }
    for (const char* date : {"2026-12-15", "2026-12-16", "2026-12-17"}) {
        (void)run.h.rc.AbandonRun(0.0);
        (void)run.h.rc.EndRun();
        const Status s = run.h.rc.StartDailyRun(date);
        INFO(s.message);
        REQUIRE(s.ok());
        clean();
    }
}

TEST_CASE("Project Bingo: a saved run keeps its marks, and gone on with without the mod El Gigante becomes another boss", "[project-bingo]") {
    const auto& pb = Shipped()->economy().project_bingo;
    RunState s;
    s.active = true;
    s.run_map.layers = {{RunMapNode{}}, {RunMapNode{}, RunMapNode{}}};
    s.run_map.layers[1][0].bingo = bingo::kCult;
    s.run_map.layers[1][1].bingo = bingo::kSisters;
    s.run_map.layers[1][0].taken = {{"uEm20"}, "uEm24", {1, 4}, {"shield"}};
    ArenaMetrics a;
    a.cult = true;
    s.arenas.push_back(a);
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(s), back).ok());
    CHECK(back.run_map.layers[1][0].bingo == bingo::kCult);
    CHECK(back.run_map.layers[1][1].bingo == bingo::kSisters);
    const RunMapNode::Taken& taken = back.run_map.layers[1][0].taken;
    CHECK(taken.guests == std::vector<std::string>{"uEm20"});
    CHECK(taken.break_in == "uEm24");
    CHECK(taken.plagas == std::vector<int>{1, 4});
    CHECK(taken.variants == std::vector<std::string>{"shield"});
    CHECK(back.arenas.back().cult);

    Run run(true, nullptr, {"short:easy", "short:hard", "long:easy"});
    REQUIRE(run.Start(GiantSeed(run), "long"));
    const std::vector<std::string> traits = run.Layers().back()[1].nightmare;
    REQUIRE_FALSE(traits.empty());
    REQUIRE(run.h.rc.SaveResumePoint("").ok());
    const Profile saved = run.h.rc.profile();
    for (const bool mod : {true, false}) {
        test::Harness h(Shipped(), saved);
        h.rc.SetArenaPool(Pool(*Shipped()), 0);
        h.rc.SetProjectBingo(mod ? kAllParts : StringSet{});
        REQUIRE(h.rc.ResumeRun().ok());
        const auto& bosses = h.rc.state().run_map.layers.back();
        REQUIRE(bosses.size() == 2);
        CHECK(pb.IsGiant(bosses[0].map_key) == mod);
        if (!mod) CHECK(Shipped()->FindMapByStage(bosses[0].map_key)->boss);
        CHECK(bosses[0].map_key != bosses[1].map_key);
        CHECK(bosses[1].nightmare == traits);  // the Nightmare beside him stays as it was
    }
}

TEST_CASE("Nightmare El Gigante: the loader takes his second's tint, wait and climbs, and refuses others", "[project-bingo][nightmare]") {
    ContentSources src;
    for (auto& [name, text] : std::map<std::string, std::string*>{{"perks", &src.perks}, {"weapons", &src.weapons}, {"characters", &src.characters},
                                                                  {"routes", &src.routes}, {"economy", &src.economy}, {"loadouts", &src.loadouts},
                                                                  {"maps", &src.maps}}) {
        *text = test::ReadText(test::ConfigDir() / (name + ".json"));
    }
    // His second's entry, edited; every error of the nightmare's own entries.
    const auto with = [&](const std::function<void(json&)>& edit) {
        ContentSources s = src;
        json eco = json::parse(s.economy);
        for (json& own : eco["nightmare"]["own"]) {
            if (own["boss"] == "uEm45") edit(own["second"]);
        }
        s.economy = eco.dump();
        std::string all;
        for (const std::string& e : Content::LoadFromStrings(s).errors) {
            if (e.find("own") != std::string::npos) all += e + "\n";
        }
        return all;
    };
    CHECK(with([](json&) {}).empty());
    CHECK(with([](json& s) { s["tint"] = true; }).empty());
    CHECK(with([](json& s) { s["tint"] = "violet"; }).find("tint") != std::string::npos);
    CHECK(with([](json& s) { s["tint"] = 3; }).find("tint") != std::string::npos);
    CHECK(with([](json& s) { s["after"] = "later"; }).find("after") != std::string::npos);
    CHECK(with([](json& s) { s.erase("after"); }).empty());
    CHECK(with([](json& s) { s["tuning"]["shot_share"] = 0.0; }).find("shot_share") != std::string::npos);
    CHECK(with([](json& s) { s["tuning"]["cut_share"] = 1.5; }).find("cut_share") != std::string::npos);
    CHECK(with([](json& s) { s["roar"] = true; }).find("roar") != std::string::npos);
}

TEST_CASE("Project Bingo: the loader refuses what would not work", "[project-bingo]") {
    ContentSources src;
    for (auto& [name, text] : std::map<std::string, std::string*>{{"perks", &src.perks}, {"weapons", &src.weapons}, {"characters", &src.characters},
                                                                  {"routes", &src.routes}, {"economy", &src.economy}, {"loadouts", &src.loadouts},
                                                                  {"maps", &src.maps}}) {
        *text = test::ReadText(test::ConfigDir() / (name + ".json"));
    }
    const auto with = [&](const std::function<void(json&)>& edit) {
        ContentSources s = src;
        json eco = json::parse(s.economy);
        edit(eco["project_bingo"]);
        s.economy = eco.dump();
        std::string all;
        for (const std::string& e : Content::LoadFromStrings(s).errors) {
            if (e.find("project_bingo") != std::string::npos) all += e + "\n";
        }
        return all;
    };
    CHECK(with([](json&) {}).empty());
    CHECK(with([](json& p) { p["giant"]["key"] = 2; }).find("key") != std::string::npos);
    CHECK(with([](json& p) { p["giant"]["map"] = 103; }).find("has a boss of its own") != std::string::npos);
    CHECK(with([](json& p) { p["giant"]["length"] = "tiny"; }).find("no ladder length") != std::string::npos);
    CHECK(with([](json& p) { p["giant"]["points"] = {{1, 2, 3}}; }).find("is no point of Savanna") != std::string::npos);
    CHECK(with([](json& p) { p["cult"]["arms"] = {"scythe"}; }).find("no hex id") != std::string::npos);
    CHECK(with([](json& p) { p["cult"]["from_arena"] = 1; }).find("from_arena") != std::string::npos);
    CHECK(with([](json& p) { p["cult"]["friends"] = {"bob"}; }).find("'bob'") != std::string::npos);
    CHECK(with([](json& p) { p["cult"]["home_chance"] = 1.5; }).find("home_chance") != std::string::npos);
    CHECK(with([](json& p) { p["cult"]["mix_share"] = 0.6; }).find("mix_share") != std::string::npos);  // their arena by another name
    CHECK(with([](json& p) { p["cult"]["mix_shares"] = 0.1; }).find("mix_shares") != std::string::npos);
    // Without the new keys: their arena always at home, no Zealots among the Majini, the one line.
    CHECK(with([](json& p) {
              for (const char* key : {"home_chance", "mix_share", "line_away"}) p["cult"].erase(key);
          }).empty());
    CHECK(with([](json& p) { p["sisters"].erase("hp"); }).find("hp") != std::string::npos);
    CHECK(with([](json& p) { p.erase("mod"); }).find("'mod'") != std::string::npos);
}

// ---- Whether they fit in the game's memory (adapters/re5/src/bingo_memory.h) ----

namespace {

using rmre5::bingomemory::Needs;
using rmre5::bingomemory::Room;
using rmre5::bingomemory::Verdict;

// The archives' own numbers (V2 "Build 177"): the biggest file, the textures, what goes in the Resource heap.
const Needs kZealots{79.6, 106.1, 31.1, 16.7, 2};
const Needs kSisters{30.0, 84.5, 7.9, 1.6, 3};
const Needs kGiant{40.8, 40.7, 19.2, 5.2, 1};

// A run's stage on the user's test PC (2 GB): the fullest and the emptiest logged on 2026-12-14.
constexpr Room kTight{2048, 484, 72, 210, 84.5, 171.5};
constexpr Room kEasy{2048, 648, 162, 210, 114, 88};
constexpr Room kPatched{4096, 2300, 1500, 360, 200, 171.5};

}  // namespace

TEST_CASE("Project Bingo: the Zealots ask for the 4GB Patch, the others for the room there is", "[project-bingo]") {
    using rmre5::bingomemory::Judge;
    using rmre5::bingomemory::Possible;
    CHECK_FALSE(Possible(kZealots, 2048));
    CHECK(Possible(kSisters, 2048));
    CHECK(Possible(kGiant, 2048));
    CHECK(Judge(kZealots, kEasy) == Verdict::NeedsPatch);
    CHECK(Judge(kZealots, kPatched) == Verdict::Fits);
    CHECK(Judge(kSisters, kTight) == Verdict::Fits);
    CHECK(Judge(kGiant, kTight) == Verdict::Fits);
    // Both in one session of a full 2 GB game: the heap's fullest moment has the Sisters in it by then.
    Room after = kTight;
    after.heapPeakMb += kSisters.heapMb;
    CHECK(Judge(kGiant, after) == Verdict::NoRoom);
    // No piece big enough for the file, too little left for Direct3D, a heap without one block for the biggest sound.
    Room r = kPatched;
    r.largestFreeMb = 80;
    CHECK(Judge(kZealots, r) == Verdict::NoRoom);
    r = kPatched;
    r.freeMb = 380;
    CHECK(Judge(kZealots, r) == Verdict::NoRoom);
    r = kPatched;
    r.heapLargestMb = 17;
    CHECK(Judge(kZealots, r) == Verdict::NoRoom);
    // The 4GB Patch with a heap that stayed 210 MB (another program changed the start-up).
    r = kPatched;
    r.heapMb = 210;
    CHECK(Judge(kZealots, r) == Verdict::NoRoom);
}

TEST_CASE("Project Bingo: an archive's header says what it takes", "[project-bingo]") {
    std::vector<std::uint8_t> arc(8 + 80 * 2, 0);
    std::memcpy(arc.data(), "ARC\0\x07\0\x02\0", 8);
    const auto entry = [&](std::size_t i, std::uint32_t type, std::uint32_t size) {
        std::memcpy(arc.data() + 8 + i * 80 + 64, &type, 4);
        std::memcpy(arc.data() + 8 + i * 80 + 72, &size, 4);
    };
    entry(0, rmre5::bingomemory::kTextureType, (8u << 20) | 0x40000000u);  // the size's top bits are flags
    entry(1, 0x7E33A16C, 3u << 20);
    Needs n;
    REQUIRE(rmre5::bingomemory::Add(n, arc.data(), arc.size(), 5u << 20));
    CHECK(n.archives == 1);
    CHECK(n.texturesMb == Catch::Approx(8));
    CHECK(n.heapMb == Catch::Approx(3));
    CHECK(n.biggestInHeapMb == Catch::Approx(3));
    CHECK(n.biggestFileMb == Catch::Approx(5));
    CHECK_FALSE(rmre5::bingomemory::Add(n, arc.data(), 80, 80));  // cut short
    arc[0] = 'P';
    CHECK_FALSE(rmre5::bingomemory::Add(n, arc.data(), arc.size(), arc.size()));
}

// ---- El Gigante's fight (adapters/re5/src/bingo_cuts.h): "split", 15 percent by shots and 35 by a climb, twice ----

namespace {

namespace cuts = rmre5::bingocuts;

cuts::Rules ShippedRules(int maxHp) {
    const auto& g = Shipped()->economy().project_bingo.giant;
    return {maxHp, g.shot_share, g.cut_share, g.kneel_mult, g.retry_mult, g.parasite_hp};
}

// He, the parasite on his back and the mod's own rule for a press: 100 of its health, 2,000 in a climb at most.
struct Fight {
    cuts::Climbs c;
    cuts::Shooting s;
    int hp = 0;
    int parasite = 2000;  // the mod's own
    int was = 2000;
    bool died = false;
    explicit Fight(int maxHp = 19500) : hp(maxHp) {
        c.rules = ShippedRules(maxHp);
        s.Begin(c.rules);
        (void)Tick(false);
    }
    cuts::Step Tick(bool onBack) {
        const cuts::Step step = cuts::Tick(c, onBack, hp, parasite, was);
        hp -= step.damage;
        if (step.parasite >= 0) parasite = step.parasite;
        was = parasite;
        return step;
    }
    // One hit of `damage` on his body: true when it brings him down.
    bool Shoot(double damage, bool rocket = false) {
        const auto t = s.Take(damage, hp, rocket);
        hp -= t.health;
        return t.kneels;
    }
    // Shots of `damage` until he kneels: how many.
    int ShootDown(double damage) {
        for (int n = 1; n < 100000; ++n)
            if (Shoot(damage)) return n;
        return -1;
    }
    // A climb of `presses` and, unless it killed him, his getting up. True when the parasite emptied under the knife.
    bool Climb(int presses) {
        (void)Tick(true);
        for (int i = 0; i < std::min(presses, 20); ++i) {
            parasite = std::max(0, parasite - 100);
            if (parasite == 0) return died = true;
            (void)Tick(true);
        }
        const bool cut = Tick(false).cutDone;
        Rise(cut);
        return false;
    }
    // He is up again (GiantTick's): after a Cut, the next round.
    void Rise(bool cut) {
        s.Rise(cut);
        if (cut) c.NextRound();
    }
    // One hit of `damage` at his open back from the ground (shots, the flame) while nobody climbs.
    cuts::GroundStep Ground(double damage, bool rocket = false) {
        const cuts::GroundStep g = cuts::Ground(c, hp, damage, rocket);
        hp -= g.damage;
        if (g.kills) died = true;
        return g;
    }
    // Hits of `damage` at his open back until this round's Cut is whole or he dies: how many.
    int GroundCut(double damage) {
        for (int n = 1; n < 100000; ++n) {
            const cuts::GroundStep g = Ground(damage);
            if (g.cutDone || g.kills) return n;
        }
        return -1;
    }
    double Share() const { return static_cast<double>(hp) / c.rules.maxHp; }
};

}  // namespace

TEST_CASE("Project Bingo: El Gigante's whole fight: shots 15, a climb 35, shots 15, and the second climb ends him", "[project-bingo]") {
    for (const int maxHp : {15000, 19500, 22500, 32767, 1001}) {
        INFO(maxHp << " health");
        Fight f(maxHp);
        const int first = f.ShootDown(90);
        CHECK(std::abs(first - static_cast<int>(std::ceil(maxHp * f.c.rules.kneel / 90))) <= 1);
        CHECK(f.Share() == Catch::Approx(0.85).margin(0.002));
        // However big the gun, his bar stands until somebody has climbed.
        for (int i = 0; i < 50; ++i) CHECK_FALSE(f.Shoot(5000));
        CHECK(f.Share() == Catch::Approx(0.85).margin(0.002));
        CHECK_FALSE(f.Climb(20));  // every press: the mod alone would have killed him here
        CHECK(f.Share() == Catch::Approx(0.50).margin(0.002));
        CHECK(std::abs(f.ShootDown(90) - first) <= 1);
        CHECK(f.Share() == Catch::Approx(0.35).margin(0.002));
        CHECK(f.Climb(20));
        CHECK(f.hp >= 1);  // the mod's own death takes his last
    }
}

TEST_CASE("Project Bingo: his bar moves with every shot, never past its mark", "[project-bingo]") {
    Fight f;
    const double step = f.c.rules.maxHp * f.c.rules.shot / (f.s.need / 500.0);
    int was = f.hp;
    for (int i = 0; i < 10; ++i) {
        REQUIRE_FALSE(f.Shoot(500));
        CHECK(was - f.hp == Catch::Approx(step).margin(1.5));
        was = f.hp;
    }
    // Small ones count too, whatever rounds away.
    Fight many;
    for (int i = 0; i < 3000; ++i) CHECK_FALSE(many.Shoot(1));
    Fight one;
    CHECK_FALSE(one.Shoot(3000));
    CHECK(many.hp == one.hp);
    // A gun that would take all of him takes him to the mark.
    Fight big;
    CHECK(big.Shoot(30000));
    CHECK(big.Share() == Catch::Approx(0.85).margin(0.002));
}

TEST_CASE("Project Bingo: a missed climb brings him down again after half as much, without taking more of his health", "[project-bingo]") {
    Fight f;
    const int first = f.ShootDown(90);
    const int at = f.hp;
    SECTION("nobody climbed") { f.s.Rise(false); }
    SECTION("a climb without a press is no Cut") { CHECK_FALSE(f.Climb(0)); }
    CHECK(f.hp == at);
    const int again = f.ShootDown(90);
    CHECK(std::abs(2 * again - first) <= 2);
    CHECK(f.hp == at);
    CHECK_FALSE(f.Climb(4));  // thrown off early: a Cut is a whole one
    CHECK(f.Share() == Catch::Approx(0.50).margin(0.002));
    CHECK(std::abs(f.ShootDown(90) - first) <= 1);  // and the next round is a whole one
}

TEST_CASE("Project Bingo: a rocket is all the shooting at once, and the parasite on his back is full again each tick", "[project-bingo]") {
    Fight f;
    CHECK(f.Shoot(1, true));
    CHECK(f.Share() == Catch::Approx(0.85).margin(0.002));
    CHECK_FALSE(f.Shoot(9000, true));  // down already
    CHECK(f.Share() == Catch::Approx(0.85).margin(0.002));
    f.parasite -= 10000;  // shots at the parasite while nobody climbs: the ground's to count (Ground), not the tick's
    (void)f.Tick(false);
    CHECK(f.Share() == Catch::Approx(0.85).margin(0.002));
    CHECK(f.parasite == cuts::kParasite);
    CHECK_FALSE(f.Climb(20));
    CHECK(f.Shoot(1, true));
    CHECK(f.Share() == Catch::Approx(0.35).margin(0.002));
}

TEST_CASE("Project Bingo: shots and the flame at his open back cut him from the ground, as far as a climb's Cut goes", "[project-bingo]") {
    // The user, 2026-12-17: "it should also count as the cut, till' the marked hp".
    for (const int maxHp : {15000, 19500, 32767, 1001}) {
        INFO(maxHp << " health");
        Fight f(maxHp);
        const int first = f.ShootDown(90);
        const int cut = f.GroundCut(90);
        CHECK(std::abs(cut - first) <= 2);  // a whole Cut for as much as the shooting that brought him down
        CHECK(f.Share() == Catch::Approx(0.50).margin(0.002));
        CHECK(f.c.done == 1);
        CHECK(f.Ground(90).damage == 0);  // whole: no more this round
        f.Rise(true);
        CHECK(f.c.ground == 0);
        CHECK(std::abs(f.ShootDown(90) - first) <= 1);
        CHECK(f.Share() == Catch::Approx(0.35).margin(0.002));
        CHECK(std::abs(f.GroundCut(90) - first) <= 2);
        CHECK(f.died);
        CHECK(f.hp == 1);  // the parasite's death takes his last
    }
}

TEST_CASE("Project Bingo: what the ground took stays, and a climb then takes only the rest", "[project-bingo]") {
    Fight f;
    const int first = f.ShootDown(90);
    for (int i = 0; i < first / 2; ++i) CHECK_FALSE(f.Ground(90).cutDone);
    CHECK(f.Share() == Catch::Approx(0.85 - 0.35 / 2).margin(0.01));
    f.Rise(false);  // up again, no Cut: his back closed
    const int at = f.hp;
    CHECK(f.ShootDown(90) > 0);
    CHECK(f.hp == at);
    SECTION("the ground again") {
        CHECK(std::abs(f.GroundCut(90) - (first - first / 2)) <= 2);
        f.Rise(true);
    }
    SECTION("a whole climb") {
        CHECK_FALSE(f.Climb(20));
    }
    SECTION("a climb thrown off early: a Cut is a whole one") {
        CHECK_FALSE(f.Climb(3));
    }
    CHECK(f.Share() == Catch::Approx(0.50).margin(0.002));
    CHECK(f.c.done == 1);
    CHECK(f.c.ground == 0);
}

TEST_CASE("Project Bingo: the ground's small hits add up, a big one stops where the Cut does, and a climb is no ground", "[project-bingo]") {
    Fight many, one, big, climbing;
    for (Fight* f : {&many, &one, &big, &climbing}) (void)f->ShootDown(90);
    for (int i = 0; i < 4000; ++i) (void)many.Ground(1);
    (void)one.Ground(4000);
    CHECK(std::abs(many.hp - one.hp) <= 1);
    CHECK(one.Share() < 0.85 - 0.05);
    CHECK(big.Ground(30000).cutDone);
    CHECK(big.Share() == Catch::Approx(0.50).margin(0.002));
    (void)climbing.Tick(true);
    const int at = climbing.hp;
    CHECK(climbing.Ground(5000).damage == 0);
    CHECK(climbing.hp == at);
}

TEST_CASE("Project Bingo: a rocket at his open back is the whole Cut, as a rocket is all the shooting", "[project-bingo]") {
    for (const int maxHp : {15000, 19500, 32767, 1001}) {
        INFO(maxHp << " health");
        Fight f(maxHp);
        (void)f.ShootDown(90);
        f.Ground(90);  // some of it before
        const auto g = f.Ground(1000, true);  // a blow at his back is 1,000 at most (ParasiteHitDetour)
        CHECK(g.cutDone);
        CHECK(f.Share() == Catch::Approx(0.50).margin(0.002));
        CHECK(f.c.done == 1);
        f.Rise(true);
        CHECK(f.Shoot(90, true));
        CHECK(f.Share() == Catch::Approx(0.35).margin(0.002));
        CHECK(f.Ground(1000, true).kills);
        CHECK(f.died);
        CHECK(f.hp == 1);
    }
}

TEST_CASE("Project Bingo: a climb begun as the ground's Cut ends takes nothing and is no Cut", "[project-bingo]") {
    Fight f;
    (void)f.ShootDown(90);
    CHECK(f.GroundCut(90) > 0);
    const int at = f.hp;
    (void)f.Tick(true);
    for (int i = 0; i < 20; ++i) {
        f.parasite -= 100;
        CHECK(f.Tick(true).damage == 0);
    }
    CHECK_FALSE(f.Tick(false).cutDone);
    CHECK(f.hp == at);
    CHECK(f.c.done == 1);
    f.Rise(true);
    SECTION("the next round's climb cuts as ever") {
        (void)f.ShootDown(90);
        CHECK(f.Share() == Catch::Approx(0.35).margin(0.002));
        CHECK(f.Climb(20));
    }
}

TEST_CASE("Project Bingo: thrown off in the last climb he keeps what is left, and the next one ends him", "[project-bingo]") {
    Fight f;
    (void)f.ShootDown(90);
    (void)f.Climb(20);
    (void)f.ShootDown(90);
    CHECK_FALSE(f.Climb(12));
    CHECK(f.hp > 1);
    CHECK(f.Share() == Catch::Approx(0.35 * 8 / 20).margin(0.01));
    CHECK(f.c.done == 1);  // not a Cut yet
    const int at = f.hp;
    CHECK(f.ShootDown(90) > 0);
    CHECK(f.hp == at);
    CHECK_FALSE(f.Climb(7));
    CHECK(f.ShootDown(90) > 0);
    CHECK(f.Climb(1));
}

TEST_CASE("Project Bingo: the marks on his bar are where it stops", "[project-bingo]") {
    const auto marks = cuts::Marks(ShippedRules(19500));
    CHECK(marks[0] == Catch::Approx(0.85f));
    CHECK(marks[1] == Catch::Approx(0.35f));
    CHECK(marks[2] < 0.0f);
    CHECK(marks[3] < 0.0f);
    Fight f;
    for (const float mark : {marks[0], marks[1]}) {
        (void)f.ShootDown(90);
        CHECK(f.Share() == Catch::Approx(mark).margin(0.002));
        (void)f.Climb(20);
    }
}

TEST_CASE("Nightmare El Gigante: his second's bar has one mark at half, and one climb from there ends him", "[project-bingo][nightmare]") {
    // The workshop's "part" (2026-12-23): the second's own tuning over project_bingo.giant's (project_bingo_runtime.inc).
    const auto* own = Shipped()->economy().nightmare.OwnOf("uEm45");
    REQUIRE(own != nullptr);
    cuts::Rules r = ShippedRules(11700);
    r.shot = own->SecondTuning("shot_share", r.shot);
    r.cut = own->SecondTuning("cut_share", r.cut);
    const auto marks = cuts::Marks(r);
    CHECK(marks[0] == Catch::Approx(0.5f));
    CHECK(marks[1] < 0.0f);
    Fight f(11700);
    f.c.rules = r;
    f.s.Begin(r);
    (void)f.ShootDown(90);
    CHECK(f.Share() == Catch::Approx(0.5).margin(0.002));
    CHECK(f.c.Last(f.hp));
    CHECK(f.Climb(20));  // the parasite empties under the knife: Project Bingo's own death ends him
}

TEST_CASE("Project Bingo: what kills his parasites at once, by the hit's attack class", "[project-bingo]") {
    for (const std::uint32_t item : {0x106u, 0x107u, 0x108u, 0x10Au, 0x10Du, 0x138u, 0x125u, 0x126u, 0x13Au})
        CHECK(cuts::KillsParasites(cuts::WeaponOf(0x07000000u | (item << 8))));
    for (const std::uint32_t item : {0x11Du, 0x120u, 0x102u, 0x122u}) CHECK_FALSE(cuts::KillsParasites(cuts::WeaponOf(0x07000000u | (item << 8))));
    CHECK(cuts::WeaponOf(0x03001100u) == 0u);  // a Majini's blow
    CHECK_FALSE(cuts::KillsParasites(0));
    CHECK(cuts::IsRocket(cuts::WeaponOf(0x07010D00u)));
    CHECK_FALSE(cuts::IsRocket(cuts::WeaponOf(0x07010600u)));
    // The blast that brought him down does not count for the parasites that are not out yet; one a second later does.
    CHECK_FALSE(cuts::CountsForLater(0.1));
    CHECK(cuts::CountsForLater(1.0));
}

// ---- Which versions' El Gigante this mod knows (adapters/re5/src/bingo_versions.h; the Project Bingo V3 workshop,
// 2026-12-18: "V2 and V3", and a version not checked keeps him out) ----

TEST_CASE("Project Bingo: V2 and V3 are known, each by its own header, with the places read from its DLL", "[project-bingo]") {
    namespace bv = rmre5::bingoversions;
    const bv::Version* v2 = bv::Find(0x6B2021A0, 0x163000);
    REQUIRE(v2 != nullptr);
    CHECK(std::string(v2->name) == "V2 \"Build 177\"");
    CHECK(v2->climbCheck == 0x12D90);
    CHECK(v2->parasiteHit == 0x5390);
    CHECK(v2->parasiteTable == 0x120620);
    CHECK(v2->activeMount == 0x121A1C);
    CHECK(v2->giantVtable == 0x127B80);
    CHECK(v2->farLimit == 0x40F54);
    CHECK(v2->selectPlayer == 0x10BE0);
    CHECK(v2->giantDraw == 0x1A3B0);  // _gigante_palette (Discord "Random Crash", 2026-12-25)
    const bv::Version* v3 = bv::Find(0x6B24F0A2, 0x169000);
    REQUIRE(v3 != nullptr);
    CHECK(std::string(v3->name) == "V3");
    CHECK(v3->climbCheck == 0x12A80);
    CHECK(v3->parasiteHit == 0x5510);
    CHECK(v3->parasiteTable == 0x124720);
    CHECK(v3->activeMount == 0x125D84);
    CHECK(v3->giantVtable == 0x12CE00);
    CHECK(v3->farLimit == 0x4315C);
    CHECK(v3->selectPlayer == 0x11E60);
    CHECK(v3->giantDraw == 0x1C0A0);
    CHECK(std::string(v3->selectPlayerBytes) == v2->selectPlayerBytes);  // the same function in both
    // V3's climb check begins otherwise (three registers kept, the climber's seat read): V2's bytes are not V3's.
    CHECK(std::string(v3->climbCheckBytes) != v2->climbCheckBytes);
}

TEST_CASE("Project Bingo: a version not checked is not known, even with a known version's stamp or size", "[project-bingo]") {
    namespace bv = rmre5::bingoversions;
    CHECK(bv::Find(0x6B24F0A2, 0x163000) == nullptr);  // V3's stamp, V2's size
    CHECK(bv::Find(0x6B2021A0, 0x169000) == nullptr);  // V2's stamp, V3's size
    CHECK(bv::Find(0x6B2A0000, 0x170000) == nullptr);  // a V4
    CHECK(bv::Find(0, 0) == nullptr);
}

TEST_CASE("Project Bingo: every known version's places lie in its module and its climb check's bytes are whole", "[project-bingo]") {
    namespace bv = rmre5::bingoversions;
    std::set<std::uint32_t> stamps;
    for (const bv::Version& v : bv::kKnown) {
        INFO(v.name);
        CHECK(stamps.insert(v.stamp).second);
        for (const std::uintptr_t at :
             {v.climbCheck, v.parasiteHit, v.parasiteTable, v.activeMount, v.giantVtable, v.farLimit, v.selectPlayer, v.giantDraw}) {
            CHECK(at > 0x1000);
            CHECK(at < v.image);
        }
        CHECK(v.farLimit % 4 == 0);
        CHECK(v.activeMount % 4 == 0);
        // "AB CD ...": pairs of hex digits, one space between (bingo_units.cpp gives them to BytesMatch).
        for (const std::string bytes : {std::string(v.climbCheckBytes), std::string(v.selectPlayerBytes)}) {
            REQUIRE(bytes.size() >= 14);  // five bytes at least: MinHook's jump
            CHECK((bytes.size() + 1) % 3 == 0);
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                if (i % 3 == 2) CHECK(bytes[i] == ' ');
                else CHECK(std::isxdigit(static_cast<unsigned char>(bytes[i])) != 0);
            }
        }
    }
}
