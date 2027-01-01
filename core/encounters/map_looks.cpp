#include "rm/map_looks.h"

#include <algorithm>
#include <vector>

#include "rm/content.h"

namespace rm {

namespace {

bool Fits(const EconomyConfig::MapLooks::Look& look, int map_key) {
    return std::find(look.maps.begin(), look.maps.end(), map_key) != look.maps.end();
}

}  // namespace

void PlanLooks(const Content& content, Rng& rng, RunMap& map, std::size_t from, bool online) {
    const EconomyConfig::MapLooks& cfg = content.economy().map_looks;
    for (std::size_t d = 0; d < map.layers.size(); ++d) {
        for (RunMapNode& node : map.layers[d]) {
            const double comes = rng.NextDouble(), which = rng.NextDouble();
            if (d < from) continue;
            node.look.clear();
            // Use the installed daytime map, retaining its stage key, maker and routes.
            // Keep the existing shared fan map unchanged in online sessions.
            if (cfg.enabled && !online && !node.stop) {
                const MapDef* village = content.FindMapByStage(node.map_key);
                if (village && village->id == "fan_village_by_day" && cfg.Find("night")) {
                    node.look = "night";
                    continue;
                }
            }
            if (!cfg.enabled || comes >= cfg.chance || node.stop) continue;
            const MapDef* m = content.FindMapByStage(node.map_key);
            if (m == nullptr || m->boss) continue;
            double total = 0.0;
            for (const auto& look : cfg.looks) total += Fits(look, node.map_key) ? look.weight : 0.0;
            double at = which * total;
            for (const auto& look : cfg.looks) {
                if (!Fits(look, node.map_key)) continue;
                node.look = look.id;  // the last one that fits when rounding runs past the end
                at -= look.weight;
                if (at < 0.0) break;
            }
        }
    }
}

const EconomyConfig::MapLooks::Look* LookOf(const Content& content, const RunMapNode& node) {
    const EconomyConfig::MapLooks& cfg = content.economy().map_looks;
    if (!cfg.enabled || node.stop) return nullptr;
    // A map always fought in one look (MapDef::look: Nemesis' Public Assembly at night), whatever the plan says.
    if (const MapDef* map = content.FindMapByStage(node.map_key); map != nullptr && !map->look.empty()) return cfg.Find(map->look);
    if (node.look.empty()) return nullptr;
    const auto* look = cfg.Find(node.look);
    if (node.look == "night") {
        const auto* map = content.FindMapByStage(node.map_key);
        if (map && map->id == "fan_village_by_day") return look;
    }
    return look != nullptr && Fits(*look, node.map_key) ? look : nullptr;
}

}  // namespace rm
