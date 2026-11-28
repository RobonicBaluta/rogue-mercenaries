#include "rm/routes.h"

#include <algorithm>
#include <random>
#include <set>

#include "rm/content.h"

namespace rm {
namespace {

bool Playable(const RouteDef& r) { return r.enabled && r.enemy_budget > 0; }

// A random element of `pool` that is not in `avoid`; failing that, any element (-1 if empty).
int DrawArena(Rng& rng, const std::vector<int>& pool, const std::set<int>& avoid) {
    std::vector<int> fresh;
    for (const int key : pool) {
        if (avoid.count(key) == 0) fresh.push_back(key);
    }
    const std::vector<int>& from = fresh.empty() ? pool : fresh;
    return from.empty() ? -1 : from[rng.Index(from.size())];
}

}  // namespace

int ResolveRouteVote(std::span<const int> picks) {
    if (picks.empty() || std::any_of(picks.begin(), picks.end(), [](int pick) { return pick < 0; })) return -1;
    if (std::all_of(picks.begin(), picks.end(), [&](int pick) { return pick == picks.front(); })) return picks.front();
    std::random_device device;
    std::uniform_int_distribution<std::size_t> index(0, picks.size() - 1);
    return picks[index(device)];
}

RunMap GenerateRunMap(const Content& content, Rng& rng, const std::vector<int>& arenas, int first) {
    return GenerateRunMap(content, rng, arenas, first, RunMapPlan{std::max(1, content.economy().run.arena_count), {}, -1});
}

RunMap GenerateRunMap(const Content& content, Rng& rng, const std::vector<int>& arenas, int first, const RunMapPlan& plan) {
    const EconomyConfig& eco = content.economy();
    RunMap map;
    std::set<int> tier_set;
    for (const RouteDef& r : content.routes()) {
        if (Playable(r)) tier_set.insert(r.difficulty_tier);
    }
    const std::vector<int> tiers(tier_set.begin(), tier_set.end());
    const int layers = std::max(1, plan.layers);
    const int width = std::max(1, eco.run_map.width);
    // Boss arenas only end a run; the other layers draw from the rest.
    std::vector<int> bosses;
    std::vector<int> normal;
    for (const int key : arenas) {
        const MapDef* m = content.FindMapByStage(key);
        (m != nullptr && m->boss ? bosses : normal).push_back(key);
    }
    if (normal.empty()) normal = arenas;
    // A ladder length names its bosses (in order) and maybe a finale after them.
    const bool planned = !plan.bosses.empty();
    if (planned) bosses = plan.bosses;
    const bool finale = plan.finale >= 0 && !bosses.empty() && layers >= 3;
    const bool bossLayer = !bosses.empty() && layers >= 2;
    const int fought = layers - (bossLayer ? 1 : 0) - (finale ? 1 : 0);  // layers before the boss
    // With enemy threat levels a node only gets a map that can field enemies at its level (the
    // first arena: the mildest); failing that, any map.
    auto fitting = [&](int arena, const std::string& route_id) {
        const RouteDef* route = content.FindRoute(route_id);
        const int level = eco.enemy_threat.Level(arena, route != nullptr ? route->difficulty_tier : 1);
        if (level <= 0) return normal;
        std::vector<int> out;
        for (const int key : normal) {
            const MapDef* m = content.FindMapByStage(key);
            if (m == nullptr || eco.enemy_threat.table.Lowest(*m) <= level) out.push_back(key);
        }
        return out.empty() ? normal : out;
    };

    // Boss layers are fought as a route of the highest tier.
    std::vector<const RouteDef*> hardest;
    for (const RouteDef& r : content.routes()) {
        if (Playable(r) && !tiers.empty() && r.difficulty_tier == tiers.back()) hardest.push_back(&r);
    }
    auto hardestRoute = [&]() { return hardest.empty() ? eco.run.starting_route : hardest[rng.Index(hardest.size())]->id; };
    // A layer of the given boss arenas (at most `width`); every node before leads to all of them.
    auto pushBossLayer = [&](const std::vector<int>& keys) {
        std::vector<RunMapNode> layer;
        for (const int key : keys) {
            if (layer.size() >= static_cast<std::size_t>(width)) break;
            RunMapNode node;
            node.map_key = key;
            node.route_id = hardestRoute();
            layer.push_back(std::move(node));
        }
        for (RunMapNode& p : map.layers.back()) {
            p.next.clear();
            for (std::size_t k = 0; k < layer.size(); ++k) p.next.push_back(static_cast<int>(k));
        }
        map.layers.push_back(std::move(layer));
    };

    RunMapNode start;
    start.route_id = eco.run.starting_route;
    start.map_key = first >= 0 ? first : DrawArena(rng, fitting(1, start.route_id), {});
    map.layers.push_back({start});

    bool fanOut = true;  // the previous layer (the start, a boss layer) leads to every node of the next
    for (int d = 1; d < fought; ++d) {
        // A boss layer inside the run (a shorter length's bosses at their arena).
        if (const auto earlier = plan.earlier_bosses.find(d + 1); earlier != plan.earlier_bosses.end() && !earlier->second.empty()) {
            pushBossLayer(earlier->second);
            fanOut = true;
            continue;
        }
        std::vector<RunMapNode> layer(static_cast<std::size_t>(width));
        // Links into this layer: the start (or a boss) reaches every node; node j of a wider layer
        // reaches j and j+1 (the last one its left neighbour and itself).
        std::vector<RunMapNode>& prev = map.layers.back();
        for (std::size_t j = 0; j < prev.size(); ++j) {
            if (fanOut || width == 1) {
                for (int k = 0; k < (fanOut ? width : 1); ++k) prev[j].next.push_back(k);
            } else {
                const int a = std::min(static_cast<int>(j), width - 2);
                prev[j].next = {a, a + 1};
            }
        }
        // Tiers: neighbours alternate between the layer's lower and higher tier.
        const int low = tiers.empty() ? 1 : tiers[static_cast<std::size_t>(std::min<int>(d - 1, static_cast<int>(tiers.size()) - 1))];
        const int high = tiers.empty() ? 1 : tiers[static_cast<std::size_t>(std::min<int>(d, static_cast<int>(tiers.size()) - 1))];
        const std::size_t phase = rng.Index(2);
        std::set<std::string> routes_used;
        std::set<int> arenas_used;
        for (std::size_t k = 0; k < layer.size(); ++k) {
            const int tier = (k + phase) % 2 == 0 ? low : high;
            std::vector<const RouteDef*> pool;
            std::vector<const RouteDef*> fresh;
            for (const RouteDef& r : content.routes()) {
                if (!Playable(r) || r.difficulty_tier != tier) continue;
                pool.push_back(&r);
                if (routes_used.count(r.id) == 0) fresh.push_back(&r);
            }
            const std::vector<const RouteDef*>& from = fresh.empty() ? pool : fresh;
            if (!from.empty()) layer[k].route_id = from[rng.Index(from.size())]->id;
            routes_used.insert(layer[k].route_id);

            std::set<int> avoid = arenas_used;
            for (const RunMapNode& p : prev) {
                if (std::find(p.next.begin(), p.next.end(), static_cast<int>(k)) != p.next.end()) avoid.insert(p.map_key);
            }
            const auto eligible = fitting(d + 1, layer[k].route_id);
            // Neighbouring nodes form the two destinations offered from a
            // fork. With just two surveyed maps, forbidding both the parent
            // and the previous node can otherwise roll identical destinations.
            if (k > 0 && normal.size() == 2 && eligible.size() == 2)
                layer[k].map_key = DrawArena(rng, eligible, {layer[k - 1].map_key});
            else
                layer[k].map_key = DrawArena(rng, eligible, avoid);
            arenas_used.insert(layer[k].map_key);
        }
        map.layers.push_back(std::move(layer));
        fanOut = false;
    }

    if (bossLayer) {
        // The last layer: distinct boss arenas, every node before leads to all of them.
        std::vector<int> pool = bosses;
        if (!planned) rng.Shuffle(pool);
        pushBossLayer(pool);
        if (finale) {
            // One more arena after the boss: the finale's boss alone, reached from every boss.
            RunMapNode node;
            node.map_key = plan.finale;
            node.route_id = hardestRoute();
            for (RunMapNode& p : map.layers.back()) p.next = {0};
            map.layers.push_back({node});
        }
    }
    return map;
}

void RollRouteCurses(const Content& content, Rng& rng, std::vector<RouteChoice>& choices,
                     const std::function<bool(const PerkDef&)>& curse_allowed) {
    StringSet curses_used;
    for (RouteChoice& choice : choices) {
        const RouteDef* r = content.FindRoute(choice.route_id);
        if (r == nullptr || r->curse_chance <= 0.0 || !rng.Chance(r->curse_chance)) continue;
        std::vector<const PerkDef*> curses;
        for (const PerkDef& p : content.perks()) {
            if (p.IsCurse() && curses_used.find(p.id) == curses_used.end() && (!curse_allowed || curse_allowed(p))) {
                curses.push_back(&p);
            }
        }
        if (!curses.empty()) {
            const PerkDef* curse = curses[rng.Index(curses.size())];
            choice.curse_perk_id = curse->id;
            curses_used.insert(curse->id);
        }
    }
}

}  // namespace rm
