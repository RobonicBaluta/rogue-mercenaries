#include "rm/new_enemies.h"

#include <algorithm>

#include "rm/content.h"
#include "rm/rosters.h"

namespace rm {

namespace {

bool Holds(const MapDef& map, const RunMapNode& node, const std::string& unit_class) {
    return std::any_of(map.roster.begin(), map.roster.end(), [&](const MapEnemy& e) { return e.unit_class == unit_class; }) ||
           std::find(node.guests.begin(), node.guests.end(), unit_class) != node.guests.end();
}

// The classes a node fields as regular enemies: its map's own normal entries and its normal guests'.
StringSet NormalClasses(const Content& content, const MapDef& map, const RunMapNode& node) {
    StringSet out;
    for (const MapEnemy& e : map.roster) {
        if (!e.special && e.weight > 0.0) out.insert(e.unit_class);
    }
    for (const std::string& g : node.guests) {
        if (const std::optional<MapEnemy> e = GuestEntry(content, g); e && !e->special) out.insert(g);
    }
    return out;
}

bool Allowed(const EconomyConfig::EnemyMod& mod, const NewEnemyContext& ctx) {
    return ctx.installed_mods.count(mod.id) != 0 && ctx.ascension >= mod.from_ascension && !mod.bases.empty() &&
           (!mod.heavy || ctx.mod_heavyweights);
}

}  // namespace

int NodeLevel(const Content& content, const RunMapNode& node, int arena, int threat_add) {
    const RouteDef* route = content.FindRoute(node.route_id);
    return content.economy().enemy_threat.Level(arena, std::max(1, (route != nullptr ? route->difficulty_tier : 1) + threat_add));
}

void PlanPlagas(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx) {
    const EconomyConfig::Plagas& cfg = content.economy().plagas;
    for (std::size_t d = 0; d < map.layers.size(); ++d) {
        for (RunMapNode& node : map.layers[d]) {
            node.plagas.clear();
            // Never in arena 1: its stage loads before the run is made, so no form it plans would be in memory.
            if (d == 0 || !cfg.enabled || cfg.forms.empty() || cfg.carriers.empty()) continue;
            const MapDef* m = content.FindMapByStage(node.map_key);
            if (m == nullptr || m->boss) continue;
            const int arena = static_cast<int>(d) + 1;
            const int level = std::max(1, NodeLevel(content, node, arena, ctx.threat_add));
            node.plagas.push_back(cfg.forms.front().type);
            std::vector<int> others;
            for (std::size_t i = 1; i < cfg.forms.size(); ++i) {
                if (cfg.forms[i].from_level <= level) others.push_back(cfg.forms[i].type);
            }
            // An Ascension band's common form (b-elites' band: "common Kipepeo") first, from threat 2.
            int left = std::max(0, cfg.extra_forms);
            if (ctx.common_plaga > 0 && level >= 2 && left > 0 && cfg.FindType(ctx.common_plaga) != nullptr &&
                std::find(node.plagas.begin(), node.plagas.end(), ctx.common_plaga) == node.plagas.end()) {
                node.plagas.push_back(ctx.common_plaga);
                others.erase(std::remove(others.begin(), others.end(), ctx.common_plaga), others.end());
                --left;
            }
            // Drawn without repeats: a shuffle of the others (the same draws whatever is kept).
            for (std::size_t i = others.size(); i > 1; --i) std::swap(others[i - 1], others[rng.Index(i)]);
            for (std::size_t i = 0; i < others.size() && left > 0; ++i, --left) node.plagas.push_back(others[i]);
        }
    }
}

void PlanVariants(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx) {
    const EconomyConfig::Variants& cfg = content.economy().variants;
    for (std::size_t d = 0; d < map.layers.size(); ++d) {
        for (RunMapNode& node : map.layers[d]) {
            node.variants.clear();
            if (!cfg.enabled || cfg.kinds.empty()) continue;
            const int arena = static_cast<int>(d) + 1;
            const MapDef* m = content.FindMapByStage(node.map_key);
            if (arena < cfg.from_arena || m == nullptr || m->boss || node.champion) continue;
            const int level = std::max(1, NodeLevel(content, node, arena, ctx.threat_add));
            const StringSet fielded = NormalClasses(content, *m, node);
            std::vector<const EconomyConfig::Variants::Kind*> fits;
            for (const EconomyConfig::Variants::Kind& k : cfg.kinds) {
                if (k.from_level > level) continue;
                if (std::any_of(k.classes.begin(), k.classes.end(), [&](const std::string& c) { return fielded.count(c) != 0; })) fits.push_back(&k);
            }
            for (std::size_t i = fits.size(); i > 1; --i) std::swap(fits[i - 1], fits[rng.Index(i)]);
            const int want = cfg.KindsAt(level);
            for (std::size_t i = 0; i < fits.size() && static_cast<int>(i) < want; ++i) node.variants.push_back(fits[i]->id);
        }
    }
}

void PlanHeavySpecials(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx) {
    if (ctx.heavy_specials.empty()) return;
    const int from = std::max(2, content.economy().run_rosters.from_arena);
    for (std::size_t d = 0; d < map.layers.size(); ++d) {
        for (RunMapNode& node : map.layers[d]) {
            const int arena = static_cast<int>(d) + 1;
            const MapDef* m = content.FindMapByStage(node.map_key);
            if (arena < from || m == nullptr || m->boss || node.champion) continue;
            std::vector<std::string> picks;
            bool fields = false;
            for (const std::string& c : ctx.heavy_specials) {
                if (Holds(*m, node, c)) fields = true;
                else if (GuestEntry(content, c)) picks.push_back(c);
            }
            const std::size_t i = rng.Index(std::max<std::size_t>(1, picks.size()));  // one draw a node whatever it holds
            if (!fields && i < picks.size()) node.guests.push_back(picks[i]);
        }
    }
}

void PlanEnemyMods(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx) {
    const EconomyConfig& eco = content.economy();
    for (std::size_t d = 0; d < map.layers.size(); ++d) {
        for (RunMapNode& node : map.layers[d]) {
            node.mod_enemy.clear();
            const MapDef* m = content.FindMapByStage(node.map_key);
            // Never in arena 1: its stage loads before the run is made, so the mod's look could not be redirected in time.
            if (d == 0 || m == nullptr || m->boss || ctx.installed_mods.empty()) continue;
            // Each mod that fits this node, and the base it takes here (a break-in's may become one of its bases).
            struct Fit {
                const EconomyConfig::EnemyMod* mod;
                std::string break_in;  // not empty: the node's break-in becomes this class
            };
            std::vector<Fit> fits;
            const auto* champion = node.champion ? eco.champions.For(*m) : nullptr;
            for (const EconomyConfig::EnemyMod& mod : eco.enemy_mods) {
                if (!Allowed(mod, ctx)) continue;
                if (mod.heavy) {
                    if (champion != nullptr && mod.Wears(champion->unit_class)) {
                        fits.push_back({&mod, ""});
                        continue;
                    }
                    if (!node.break_in.empty()) {
                        if (mod.Wears(node.break_in)) {
                            fits.push_back({&mod, ""});
                            continue;
                        }
                        // Another of the break-in classes it wears, that this node may field instead (not held, travelling).
                        std::string other;
                        for (const std::string& base : mod.bases) {
                            const bool breaksIn = std::find(eco.break_ins.classes.begin(), eco.break_ins.classes.end(), base) != eco.break_ins.classes.end();
                            if (breaksIn && !Holds(*m, node, base) && GuestEntry(content, base)) {
                                other = base;
                                break;
                            }
                        }
                        if (!other.empty()) {
                            fits.push_back({&mod, other});
                            continue;
                        }
                    }
                    for (const std::string& g : node.guests) {
                        const bool heavy = std::find(ctx.heavy_specials.begin(), ctx.heavy_specials.end(), g) != ctx.heavy_specials.end();
                        if (heavy && mod.Wears(g)) {
                            fits.push_back({&mod, ""});
                            break;
                        }
                    }
                } else {
                    for (const std::string& base : mod.bases) {
                        if (Holds(*m, node, base)) {
                            fits.push_back({&mod, ""});
                            break;
                        }
                    }
                }
            }
            if (fits.empty()) continue;
            const Fit& pick = fits[rng.Index(fits.size())];
            if (!rng.Chance(pick.mod->chance)) continue;
            node.mod_enemy = pick.mod->id;
            if (!pick.break_in.empty()) node.break_in = pick.break_in;
        }
    }
}

std::vector<std::string> ChampionBossAffixes(const EconomyConfig::Champions& champions, std::uint64_t seed, int arena, int at_least) {
    const EconomyConfig::Champions::Boss& b = champions.boss;
    int count = 0;
    for (const int from : b.affix_arenas) count += arena >= from ? 1 : 0;
    count = std::min(std::max(count, at_least), static_cast<int>(b.affixes.size()));
    std::vector<std::string> pool = b.affixes;
    Rng rng = Rng::Derive(seed, "champion_boss_" + std::to_string(arena));
    for (std::size_t i = pool.size(); i > 1; --i) std::swap(pool[i - 1], pool[rng.Index(i)]);
    pool.resize(static_cast<std::size_t>(std::max(0, count)));
    return pool;
}

}  // namespace rm
