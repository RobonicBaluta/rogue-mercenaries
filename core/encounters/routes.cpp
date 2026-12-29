#include "rm/routes.h"

#include <algorithm>
#include <random>
#include <set>

#include "rm/content.h"

namespace rm {
namespace {

bool Playable(const RouteDef& r) { return r.enabled && r.enemy_budget > 0; }

// The line a run map's arenas are drawn from (RunMapPlan::fresh, last): the least used on the map so far, then a new one, then
// any, then the last run's.
class ArenaLine {
public:
    explicit ArenaLine(const RunMapPlan& plan) : plan_(plan) {}

    // A random one of the first in line of `pool` that are not in `avoid`; failing those, of all of `pool` (-1 if empty).
    // `offers_new`: this node takes a new map first; any other leaves the new ones for a node that does.
    int Draw(Rng& rng, const std::vector<int>& pool, const std::set<int>& avoid, bool offers_new) {
        std::vector<int> open;
        for (const int key : pool) {
            if (avoid.count(key) == 0) open.push_back(key);
        }
        if (open.empty()) open = pool;
        std::vector<int> first;
        std::pair<int, int> best{};
        for (const int key : open) {
            const std::pair<int, int> place{used_.count(key) != 0 ? used_[key] : 0, Turn(key, offers_new)};
            if (first.empty() || place < best) {
                best = place;
                first.clear();
            }
            if (place == best) first.push_back(key);
        }
        const int key = first.empty() ? -1 : first[rng.Index(first.size())];
        Use(key);
        return key;
    }

    void Use(int key) {
        if (key >= 0) ++used_[key];
    }

private:
    [[nodiscard]] int Turn(int key, bool offers_new) const {
        if (plan_.fresh.count(key) != 0) return offers_new ? 0 : 3;
        return plan_.last.count(key) != 0 ? 2 : 1;
    }

    const RunMapPlan& plan_;
    std::map<int, int> used_;
};

}  // namespace

bool SharesStage(const Content& content, int a, int b) {
    const MapDef* one = content.FindMapByStage(a);
    const MapDef* other = content.FindMapByStage(b);
    return one != nullptr && other != nullptr && one->SharesStage(*other);
}

int ResolveRouteVote(std::span<const int> picks) {
    if (picks.empty() || std::any_of(picks.begin(), picks.end(), [](int pick) { return pick < 0; })) return -1;
    if (std::all_of(picks.begin(), picks.end(), [&](int pick) { return pick == picks.front(); })) return picks.front();
    // Most votes win; a tie is drawn among the tied (the 4 player online workshop, 2026-12-29). Two players who disagree are
    // a tie of one each: drawn as before.
    std::vector<int> tied;
    std::size_t most = 0;
    for (const int pick : picks) {
        if (std::find(tied.begin(), tied.end(), pick) != tied.end()) continue;
        const auto votes = static_cast<std::size_t>(std::count(picks.begin(), picks.end(), pick));
        if (votes > most) {
            most = votes;
            tied.clear();
        }
        if (votes == most) tied.push_back(pick);
    }
    if (tied.size() == 1) return tied.front();
    std::random_device device;
    std::uniform_int_distribution<std::size_t> index(0, tied.size() - 1);
    return tied[index(device)];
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
    // A layer of the given boss arenas (at most `width`, or the plan's boss_width); every node before leads to all of them.
    const std::size_t bossWidth = static_cast<std::size_t>(plan.boss_width > 0 ? plan.boss_width : width);
    auto pushBossLayer = [&](const std::vector<int>& keys) {
        std::vector<RunMapNode> layer;
        for (const int key : keys) {
            if (layer.size() >= bossWidth) break;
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

    ArenaLine line(plan);
    // A fan map and the stage it is made over are two files of one stage, which the game tells apart by the number alone: not
    // within two arenas of each other (a "?" between them loads none), while there is another map.
    const bool fans = std::any_of(normal.begin(), normal.end(), [&](int key) {
        const MapDef* m = content.FindMapByStage(key);
        return m != nullptr && m->fan.has_value();
    });
    auto sharing = [&](std::set<int>& avoid) {
        if (!fans) return;
        for (std::size_t back = 1; back <= 2 && back <= map.layers.size(); ++back)
            for (const RunMapNode& node : map.layers[map.layers.size() - back])
                for (const int key : normal)
                    if (SharesStage(content, node.map_key, key)) avoid.insert(key);
    };
    // A grown endless map's node so far (nullptr: to be drawn).
    auto kept = [&](std::size_t d, std::size_t k) -> const RunMapNode* {
        return plan.kept != nullptr && d < plan.kept->size() && k < (*plan.kept)[d].size() ? &(*plan.kept)[d][k] : nullptr;
    };

    RunMapNode start;
    start.route_id = eco.run.starting_route;
    start.map_key = first >= 0 ? first : line.Draw(rng, fitting(1, start.route_id), {}, true);
    if (first >= 0) line.Use(first);
    map.layers.push_back({start});
    // The node of each layer that offers a new map (RunMapPlan::fresh): one a layer, reached from the layer before's, so a
    // run can fight on each of them.
    int newNode = 0;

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
        if (!plan.fresh.empty() && width > 1) {
            newNode = fanOut ? static_cast<int>(rng.Index(static_cast<std::size_t>(width)))
                             : std::min(newNode, width - 2) + static_cast<int>(rng.Index(2));
        }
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
            sharing(avoid);
            if (const RunMapNode* so_far = kept(static_cast<std::size_t>(d), k)) {
                layer[k].map_key = so_far->map_key;
                line.Use(layer[k].map_key);
                arenas_used.insert(layer[k].map_key);
                continue;
            }
            const auto eligible = fitting(d + 1, layer[k].route_id);
            const bool offersNew = static_cast<int>(k) == newNode;
            // Neighbouring nodes form the two destinations offered from a
            // fork. With just two surveyed maps, forbidding both the parent
            // and the previous node can otherwise roll identical destinations.
            if (k > 0 && normal.size() == 2 && eligible.size() == 2)
                layer[k].map_key = line.Draw(rng, eligible, {layer[k - 1].map_key}, offersNew);
            else
                layer[k].map_key = line.Draw(rng, eligible, avoid, offersNew);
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
