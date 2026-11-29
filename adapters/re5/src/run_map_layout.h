// NEXT ROUTE's run map (Route C, the canvas "Your picks, refined", 2026-11-29): where each arena of the run sits on the
// panel. Layers left to right (arena 1 first), a layer's nodes spread top to bottom; under the map the chosen arena's
// details. The same boxes draw the map and take the mouse.
#pragma once

#include <algorithm>
#include <vector>

#include "intermission_layout.h"
#include "native_menu.h"

namespace rmre5::runmaplayout {

using intermissionlayout::Rect;

struct NodeBox {
    Rect rect;
    int layer = 0, index = 0;
};

struct Layout {
    Rect legend;    // the tiers' key and the roads' lines
    Rect labels;    // the arena numbers over the columns
    Rect map;       // the nodes
    Rect details;   // the chosen arena's picture and words
    float nodeW = 0.0f, nodeH = 0.0f, pictureH = 0.0f;
    std::vector<NodeBox> nodes;
};

// The panel's area for the map: the list and help columns together, between the header and the footer.
inline Layout Make(const intermissionlayout::Layout& panel, const nativemenu::RunMap& map, bool compact) {
    Layout l;
    const float left = panel.list.left, right = panel.help.right;
    const float top = panel.list.top, bottom = panel.footer.top - panel.gap;
    const float legendH = compact ? 14.0f : 20.0f, labelsH = compact ? 13.0f : 18.0f, gap = compact ? 4.0f : 8.0f;
    l.legend = {left, top, right, top + legendH};
    l.labels = {left, l.legend.bottom + gap, right, l.legend.bottom + gap + labelsH};
    const float mapTop = l.labels.bottom + gap * 0.5f;
    const float mapH = std::max(0.0f, (bottom - mapTop) * (compact ? 0.62f : 0.6f));
    l.map = {left, mapTop, right, mapTop + mapH};
    l.details = {left, l.map.bottom + gap * 1.5f, right, bottom};
    const int layers = static_cast<int>(map.layers.size());
    if (layers <= 0) return l;
    // Nodes as wide as the columns allow (at most 110 on the full canvas), a third of a node between two columns.
    const float maxW = compact ? 92.0f : 110.0f;
    l.nodeW = std::min(maxW, l.map.Width() / (static_cast<float>(layers) + 0.33f * static_cast<float>(layers - 1)));
    std::size_t most = 1;
    for (const auto& layer : map.layers) most = std::max(most, layer.size());
    l.nodeH = std::min(compact ? 46.0f : 64.0f, (l.map.Height() - gap * static_cast<float>(most - 1)) / static_cast<float>(most));
    l.pictureH = std::max(0.0f, l.nodeH - (compact ? 15.0f : 21.0f));
    const float stepX = layers > 1 ? (l.map.Width() - l.nodeW) / static_cast<float>(layers - 1) : 0.0f;
    for (int i = 0; i < layers; ++i) {
        const auto& layer = map.layers[static_cast<std::size_t>(i)];
        const float x = layers > 1 ? l.map.left + stepX * static_cast<float>(i) : (l.map.left + l.map.right - l.nodeW) * 0.5f;
        const float share = l.map.Height() / static_cast<float>(std::max<std::size_t>(1, layer.size()));
        for (std::size_t k = 0; k < layer.size(); ++k) {
            const float y = l.map.top + share * (static_cast<float>(k) + 0.5f) - l.nodeH * 0.5f;
            l.nodes.push_back({{x, y, x + l.nodeW, y + l.nodeH}, i, static_cast<int>(k)});
        }
    }
    return l;
}

// Split screen's vote on one map (2026-11-29): the map across the whole screen's top, each player's half under it (player
// 1 on the left). The map's box comes from Make with this panel; the halves start under it.
inline intermissionlayout::Layout SplitRoutePanel(int textSize) {
    auto panel = intermissionlayout::Make(false, textSize, false);
    panel.list.top = 124.0f;
    panel.footer.top = 589.0f;  // with Make's shares: the map from about 174 down to 420
    return panel;
}

struct SplitHalves {
    Rect seat[2];
};

inline SplitHalves SplitRouteHalves(const intermissionlayout::Layout& panel, const Layout& map) {
    SplitHalves h;
    const float top = map.map.bottom + 14.0f, bottom = 664.0f;
    const float left = panel.list.left, right = panel.help.right, mid = (left + right) * 0.5f;
    h.seat[0] = {left, top, mid - 8.0f, bottom};
    h.seat[1] = {mid + 8.0f, top, right, bottom};
    return h;
}

// The screen's item under (x, y): a choice node's; -1 elsewhere.
inline int ItemAt(const Layout& l, const nativemenu::RunMap& map, float x, float y) {
    for (const NodeBox& box : l.nodes) {
        if (!box.rect.Contains(x, y)) continue;
        const auto& node = map.layers[static_cast<std::size_t>(box.layer)][static_cast<std::size_t>(box.index)];
        return node.item;
    }
    return -1;
}

}  // namespace rmre5::runmaplayout
