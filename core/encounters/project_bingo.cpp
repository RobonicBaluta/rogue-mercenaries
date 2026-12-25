#include "rm/project_bingo.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "rm/content.h"
#include "rm/new_enemies.h"
#include "rm/rng.h"
#include "rm/rosters.h"

namespace rm {

namespace {

// A node one of the two may take: a known map without a boss, no champion fight, no stop.
bool Open(const Content& content, const RunMapNode& node) {
    const MapDef* m = content.FindMapByStage(node.map_key);
    return m != nullptr && !m->boss && !node.champion && !node.stop;
}

bool BossLayer(const Content& content, const std::vector<RunMapNode>& layer) {
    return std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) {
        const MapDef* m = content.FindMapByStage(n.map_key);
        return m != nullptr && m->boss.has_value();
    });
}

// Marks a node, what it had kept beside it (RunMapNode::taken). The cult's arena has none of it, the Sisters' no break-in, and
// the Zealots among the Majini take nothing.
void Mark(RunMapNode& node, std::string_view part) {
    node.taken = {node.guests, node.break_in, node.plagas, node.variants};
    node.bingo = part;
    if (part == bingo::kZealots) return;
    node.break_in.clear();
    if (part != bingo::kCult) return;
    node.guests.clear();
    node.plagas.clear();
    node.variants.clear();
}

// The class a friend of the cult breaks in as: one of its mod's that breaks into arenas and travels; empty: none.
std::string FriendClass(const Content& content, const EconomyConfig::EnemyMod& mod) {
    const std::vector<std::string>& classes = content.economy().break_ins.classes;
    for (const std::string& base : mod.bases) {
        if (std::find(classes.begin(), classes.end(), base) != classes.end() && GuestEntry(content, base)) return base;
    }
    return {};
}

void PlanCult(const Content& content, std::uint64_t seed, RunMap& map, const ProjectBingoContext& ctx) {
    const EconomyConfig::ProjectBingo::Cult& cfg = content.economy().project_bingo.cult;
    const auto per = static_cast<std::size_t>(std::max(1, cfg.per_arenas));
    std::size_t last = map.layers.size();  // the layer of the group before's arena (none yet)
    for (std::size_t first = 0; first < map.layers.size(); first += per) {
        // The same draws whatever the arenas hold.
        Rng rng = Rng::Derive(seed, "project_bingo_cult_" + std::to_string(first / per));
        const bool hit = rng.Chance(cfg.chance);
        const std::uint64_t where = rng.Next(), onto = rng.Next(), who = rng.Next();
        const double comes = rng.NextDouble();
        const double home = rng.NextDouble();  // after the others: they draw as they did before home_chance
        std::vector<std::pair<std::size_t, std::size_t>> open;
        for (std::size_t d = first; d < std::min(first + per, map.layers.size()); ++d) {
            // Never arena 1: its stage loads before the run is made. A choice only where there is another road.
            const std::vector<RunMapNode>& layer = map.layers[d];
            if (d == 0 || static_cast<int>(d) + 1 < cfg.from_arena || layer.size() < 2 || BossLayer(content, layer)) continue;
            // Never right after the group before's: two of their arenas in a row are the workshop's "loose", not its "more".
            if (last < map.layers.size() && d == last + 1) continue;
            for (std::size_t n = 0; n < layer.size(); ++n) {
                if (layer[n].mod_enemy.empty() && Open(content, layer[n])) open.emplace_back(d, n);
            }
        }
        if (!hit || open.empty()) continue;
        const auto [d, n] = open[static_cast<std::size_t>(where % open.size())];
        last = d;
        RunMapNode& node = map.layers[d][n];
        Mark(node, bingo::kCult);
        // Its own maps, when the run has one that no other node of the layer is on.
        // The RE4 fan maps are the cult's too (MapDef::Fan::cult), but for one whose stage another file of it is fought on within
        // two arenas (routes.cpp, the run map's own rule).
        std::vector<int> homes = cfg.maps;
        for (const int key : ctx.pool) {
            const MapDef* m = content.FindMapByStage(key);
            if (m != nullptr && m->fan && m->fan->cult && std::find(homes.begin(), homes.end(), key) == homes.end()) homes.push_back(key);
        }
        std::vector<int> own;
        for (const int key : homes) {
            const MapDef* m = std::find(ctx.pool.begin(), ctx.pool.end(), key) != ctx.pool.end() ? content.FindMapByStage(key) : nullptr;
            const bool taken = std::any_of(map.layers[d].begin(), map.layers[d].end(), [&](const RunMapNode& o) { return o.map_key == key; });
            bool near_it = false;
            for (std::size_t l = d >= 2 ? d - 2 : 0; l < std::min(d + 3, map.layers.size()); ++l)
                for (const RunMapNode& o : map.layers[l]) near_it = near_it || (l != d && SharesStage(content, o.map_key, key));
            if (m != nullptr && !m->boss && !taken && !near_it) own.push_back(key);
        }
        // The "Los Iluminados on every map" workshop's "coin" (2026-12-25): one of them by home_chance, else the node's own map.
        if (!own.empty() && home < cfg.home_chance) node.map_key = own[static_cast<std::size_t>(onto % own.size())];
        // A friend breaking in (pq-friends), when its mod is there too.
        std::vector<std::pair<std::string, std::string>> friends;  // mod, class
        for (const std::string& id : cfg.friends) {
            const EconomyConfig::EnemyMod* mod = ctx.installed_mods.count(id) != 0 ? content.economy().FindEnemyMod(id) : nullptr;
            if (mod == nullptr) continue;
            if (std::string as = FriendClass(content, *mod); !as.empty()) friends.emplace_back(id, std::move(as));
        }
        if (!friends.empty() && comes < cfg.friend_chance) {
            const auto& [id, as] = friends[static_cast<std::size_t>(who % friends.size())];
            node.mod_enemy = id;
            node.break_in = as;
        }
    }
}

void PlanSisters(const Content& content, std::uint64_t seed, RunMap& map, const ProjectBingoContext& ctx) {
    const EconomyConfig::ProjectBingo::Sisters& cfg = content.economy().project_bingo.sisters;
    for (std::size_t d = 1; d < map.layers.size(); ++d) {
        for (std::size_t n = 0; n < map.layers[d].size(); ++n) {
            RunMapNode& node = map.layers[d][n];
            if (!node.bingo.empty() || !node.mod_enemy.empty() || !Open(content, node)) continue;
            const int level = NodeLevel(content, node, static_cast<int>(d) + 1, ctx.threat_add);  // 0: threat levels off
            if (level > 0 && level < cfg.from_level) continue;
            if (MapSpan(*content.FindMapByStage(node.map_key)) < cfg.min_span) continue;
            Rng rng = Rng::Derive(seed, "project_bingo_sisters_" + std::to_string(d) + "_" + std::to_string(n));
            if (!rng.Chance(cfg.chance)) continue;
            Mark(node, bingo::kSisters);
        }
    }
}

// A few Zealots among the Majini (Cult::mix_share; the "Los Iluminados on every map" workshop's "few", 2026-12-25): every
// ordinary node from from_arena on that nothing else of the mod's took and no mod's enemy plays in.
void PlanZealots(const Content& content, RunMap& map) {
    const EconomyConfig::ProjectBingo::Cult& cfg = content.economy().project_bingo.cult;
    for (std::size_t d = 1; d < map.layers.size(); ++d) {
        if (static_cast<int>(d) + 1 < cfg.from_arena) continue;
        for (RunMapNode& node : map.layers[d]) {
            if (node.bingo.empty() && node.mod_enemy.empty() && Open(content, node)) Mark(node, bingo::kZealots);
        }
    }
}

}  // namespace

double MapSpan(const MapDef& map) {
    if (map.points.empty()) return 0.0;
    double lo[2] = {map.points.front()[0], map.points.front()[2]};
    double hi[2] = {lo[0], lo[1]};
    for (const auto& p : map.points) {
        lo[0] = std::min(lo[0], p[0]);
        hi[0] = std::max(hi[0], p[0]);
        lo[1] = std::min(lo[1], p[2]);
        hi[1] = std::max(hi[1], p[2]);
    }
    return std::hypot(hi[0] - lo[0], hi[1] - lo[1]);
}

void PlanProjectBingo(const Content& content, std::uint64_t seed, RunMap& map, const ProjectBingoContext& ctx) {
    for (auto& layer : map.layers) {
        for (RunMapNode& node : layer) {
            node.bingo.clear();
            node.taken = {};
        }
    }
    if (!content.economy().project_bingo.enabled) return;
    if (ctx.test) {
        const auto mark = [&](std::size_t d, std::string_view part) {
            if (d >= map.layers.size()) return;
            for (RunMapNode& node : map.layers[d]) {
                if (!Open(content, node)) continue;
                node.mod_enemy.clear();
                Mark(node, part);
            }
        };
        if (ctx.cult) mark(1, bingo::kCult);
        if (ctx.sisters) mark(2, bingo::kSisters);
        if (ctx.zealots && content.economy().project_bingo.cult.mix_share > 0.0) PlanZealots(content, map);  // the rest as ever
        return;
    }
    if (ctx.cult) PlanCult(content, seed, map, ctx);
    if (ctx.sisters) PlanSisters(content, seed, map, ctx);
    if (ctx.zealots && content.economy().project_bingo.cult.mix_share > 0.0) PlanZealots(content, map);
}

void GiveBack(RunMapNode& node) {
    if (node.bingo.empty()) return;
    node.guests = std::move(node.taken.guests);
    node.break_in = std::move(node.taken.break_in);
    node.plagas = std::move(node.taken.plagas);
    node.variants = std::move(node.taken.variants);
    node.mod_enemy.clear();  // a friend of the cult's
    node.bingo.clear();
    node.taken = {};
}

std::vector<MapEnemy> CultRoster(const EconomyConfig::ProjectBingo& cfg) {
    MapEnemy zealot;
    zealot.unit_class = cfg.cult.unit_class;
    zealot.arms = cfg.cult.arms;
    zealot.form = bingo::kZealot;
    zealot.hp_mult = cfg.cult.hp_mult;
    std::vector<MapEnemy> out{zealot};
    if (cfg.cult.leader_weight > 0.0) {
        MapEnemy leader = std::move(zealot);
        leader.form = bingo::kLeader;
        leader.hp_mult = cfg.cult.leader_hp_mult;
        leader.weight = cfg.cult.leader_weight;
        leader.max_alive = 1;
        out.push_back(std::move(leader));
    }
    return out;
}

void MixZealots(std::vector<MapEnemy>& roster, const EconomyConfig::ProjectBingo& cfg) {
    const double share = cfg.cult.mix_share;
    const bool regular = std::any_of(roster.begin(), roster.end(), [](const MapEnemy& e) { return !e.special && e.form.empty() && e.weight > 0.0; });
    if (share <= 0.0 || share >= 1.0 || !regular) return;
    // Its share of the picks the director makes beside the others it may field then (MapEnemy::share), whatever their
    // weights, the threat level or their caps leave of them.
    MapEnemy zealot = CultRoster(cfg).front();
    zealot.weight = 1.0;
    zealot.share = share;
    roster.push_back(std::move(zealot));
}

const std::string& CultLine(const Content& content, int stage) {
    const EconomyConfig::ProjectBingo::Cult& cfg = content.economy().project_bingo.cult;
    const MapDef* m = content.FindMapByStage(stage);
    const bool home = (m != nullptr && m->fan && m->fan->cult) || std::find(cfg.maps.begin(), cfg.maps.end(), stage) != cfg.maps.end();
    return home || cfg.line_away.empty() ? cfg.line : cfg.line_away;
}

ArenaThreat::BreakIn SistersBreakIn(const EconomyConfig::ProjectBingo& cfg, double hp_mult) {
    ArenaThreat::BreakIn b;
    b.enemy.unit_class = cfg.sisters.unit_class;
    b.enemy.form = bingo::kSisterA;
    b.enemy.special = true;    // a big one: never moved to a point only the small enemies use
    b.enemy.max_alive = 0;
    MapEnemy other = b.enemy;
    other.form = bingo::kSisterB;
    b.partner = std::move(other);
    b.hp = std::clamp(static_cast<int>(std::lround(cfg.sisters.hp * hp_mult)), 1, 32000);
    b.at = cfg.sisters.at;
    b.name = cfg.sisters.name;
    return b;
}

MapDef GiantMap(const EconomyConfig::ProjectBingo& cfg, const MapDef& on) {
    MapDef map = on;
    map.id = "project_bingo_giant";
    map.loads = on.LoadedStage();
    map.stage = cfg.giant.key;
    map.rotation = false;
    if (!cfg.giant.points.empty()) map.special_points = cfg.giant.points;  // a boss comes at one of them
    MapBoss boss;
    boss.unit_class = cfg.giant.unit_class;
    boss.form = bingo::kElGigante;
    boss.name = cfg.giant.name;
    boss.article = cfg.giant.article;
    boss.hp = cfg.giant.hp;
    boss.music = cfg.giant.music;
    map.boss = std::move(boss);
    return map;
}

}  // namespace rm
