#include "rm/stops.h"

#include <algorithm>

#include "rm/content.h"

namespace rm {

namespace {

bool BossNode(const Content& content, const RunMapNode& node) {
    const MapDef* map = content.FindMapByStage(node.map_key);
    return map != nullptr && map->boss.has_value();
}

}  // namespace

void MarkStops(const Content& content, const StopsConfig& config, std::uint64_t seed, RunMap& map, std::size_t from) {
    if (!config.enabled || config.stops.empty() || config.layer_chance <= 0.0) return;
    auto& layers = map.layers;
    // A stop's own fight never has a planned break-in (the planning runs again as an endless map grows).
    for (auto& layer : layers) {
        for (RunMapNode& n : layer) {
            if (n.stop) n.break_in.clear();
        }
    }
    const auto hasStop = [&](std::size_t d) {
        return std::any_of(layers[d].begin(), layers[d].end(), [](const RunMapNode& n) { return n.stop; });
    };
    for (std::size_t d = std::max<std::size_t>(1, from); d < layers.size(); ++d) {
        std::vector<RunMapNode>& layer = layers[d];
        if (layer.size() < 2 || hasStop(d)) continue;
        if (std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) { return BossNode(content, n); })) continue;
        bool near = false;
        const int gap = std::max(1, config.min_gap);
        for (int k = 1; k < gap && !near; ++k) {
            if (d >= static_cast<std::size_t>(k) && hasStop(d - static_cast<std::size_t>(k))) near = true;
        }
        if (near) continue;
        Rng rng = Rng::Derive(seed, "stops_" + std::to_string(d));
        if (rng.NextDouble() >= config.layer_chance) continue;
        std::vector<std::size_t> open;
        for (std::size_t n = 0; n < layer.size(); ++n) {
            if (!layer[n].champion) open.push_back(n);
        }
        if (open.empty()) continue;
        RunMapNode& node = layer[open[rng.Index(open.size())]];
        node.stop = true;
        node.break_in.clear();  // a stop's own fight never has a planned break-in
    }
}

const StopDef* DrawStop(const StopsConfig& config, std::uint64_t seed, int layer, const std::vector<std::string>& met) {
    if (config.stops.empty()) return nullptr;
    std::vector<const StopDef*> pool;
    for (const StopDef& s : config.stops) {
        if (s.weight > 0.0 && std::find(met.begin(), met.end(), s.id) == met.end()) pool.push_back(&s);
    }
    if (pool.empty()) {
        for (const StopDef& s : config.stops) {
            if (s.weight > 0.0) pool.push_back(&s);
        }
    }
    if (pool.empty()) return nullptr;
    std::vector<double> weights;
    for (const StopDef* s : pool) weights.push_back(s->weight);
    Rng rng = Rng::Derive(seed, "stop_" + std::to_string(layer));
    return pool[rng.WeightedIndex(weights)];
}

bool RollStopChoice(const StopChoice& choice, std::uint64_t seed, int layer) {
    if (choice.chance >= 1.0) return true;
    if (choice.chance <= 0.0) return false;
    Rng rng = Rng::Derive(seed, "stop_roll_" + std::to_string(layer));
    return rng.NextDouble() < choice.chance;
}

}  // namespace rm
