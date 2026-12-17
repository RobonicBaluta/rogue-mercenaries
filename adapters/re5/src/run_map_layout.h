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
    std::vector<Rect> posters;  // a boss arena's posters in `details` (RunMap::ShowsPosters), by RunMap::posters
};

// The panel's area for the map: the list and help columns together, between the header and the footer. `mapBottom` (split
// screen's vote): the map down to there and no details box, its nodes allowed larger.
inline Layout Make(const intermissionlayout::Layout& panel, const nativemenu::RunMap& map, bool compact, float mapBottom = 0.0f) {
    Layout l;
    const float left = panel.list.left, right = panel.help.right;
    const float top = panel.list.top, bottom = panel.footer.top - panel.gap;
    const float legendH = compact ? 14.0f : 20.0f, labelsH = compact ? 13.0f : 18.0f, gap = compact ? 4.0f : 8.0f;
    l.legend = {left, top, right, top + legendH};
    l.labels = {left, l.legend.bottom + gap, right, l.legend.bottom + gap + labelsH};
    const float mapTop = l.labels.bottom + gap * 0.5f;
    const bool whole = mapBottom > mapTop;
    // A boss arena's posters take the most of it, the run above them (the Boss Alternative workshop's look "posters").
    const bool posters = !whole && map.ShowsPosters();
    const float mapShare = posters ? (compact ? 0.4f : 0.36f) : compact ? 0.62f : 0.6f;
    const float mapH = whole ? mapBottom - mapTop : std::max(0.0f, (bottom - mapTop) * mapShare);
    l.map = {left, mapTop, right, mapTop + mapH};
    l.details = whole ? Rect{left, l.map.bottom, right, l.map.bottom} : Rect{left, l.map.bottom + gap * 1.5f, right, bottom};
    if (posters) {
        // Side by side, as wide as half the panel each (one alone in the middle).
        const float pad = compact ? 6.0f : 12.0f, gapX = compact ? 10.0f : 20.0f;
        const std::size_t n = std::min<std::size_t>(map.posters.size(), 2);
        const float w = (l.details.Width() - gapX) * 0.5f;
        float x = n == 1 ? (l.details.left + l.details.right - w) * 0.5f : l.details.left;
        for (std::size_t i = 0; i < n; ++i) {
            l.posters.push_back({x, l.details.top + pad, x + w, l.details.bottom});
            x += w + gapX;
        }
    }
    const int layers = static_cast<int>(map.layers.size());
    if (layers <= 0) return l;
    // Nodes as wide as the columns allow (at most 110 on the full canvas, 150 on split screen's whole map), a third of a
    // node between two columns.
    const float maxW = whole ? 150.0f : compact ? 92.0f : 110.0f;
    l.nodeW = std::min(maxW, l.map.Width() / (static_cast<float>(layers) + 0.33f * static_cast<float>(layers - 1)));
    std::size_t most = 1;
    for (const auto& layer : map.layers) most = std::max(most, layer.size());
    l.nodeH = std::min(whole ? 100.0f : compact ? 46.0f : 64.0f, (l.map.Height() - gap * static_cast<float>(most - 1)) / static_cast<float>(most));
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

// Split screen's vote on one map (2026-11-29): the map across the whole screen's top, each player's slab under it (player
// 1 on the left). Restyled 2026-12-09 (the user's quick pick in the Smaller Improvements workshop: "Slabs and Anton like
// every other screen, with the map as big as each player's half allows"): the slabs only as tall as their lines (the
// arena with the player and the vote, its details, two lines of help, the buttons), the map down to them.
struct SplitRoute {
    intermissionlayout::Layout panel;
    Layout map;
    Rect seat[2];
};
inline float SplitSlabHeight(const intermissionlayout::Layout& p) {
    const float note = std::max(11.0f, p.detailSize * 0.7f);  // the details' line
    return 24.0f + (p.rowSize * 1.15f + 4.0f) + (note + 4.0f) + p.helpSize * 0.75f * 2.0f + (p.detailSize * 0.8f + 6.0f);
}
inline SplitRoute MakeSplitRoute(int textSize, const nativemenu::RunMap& map) {
    SplitRoute s;
    s.panel = intermissionlayout::Make(false, textSize, false);
    s.panel.list.top = s.panel.header.bottom + 10.0f;  // the legend close under the header
    const auto& p = s.panel;
    const float bottom = p.panel.bottom - 12.0f, top = bottom - SplitSlabHeight(p);
    const float left = p.list.left, right = p.help.right, mid = (left + right) * 0.5f;
    s.seat[0] = {left, top, mid - 10.0f, bottom};
    s.seat[1] = {mid + 10.0f, top, right, bottom};
    s.map = Make(p, map, false, top - 14.0f);
    return s;
}

// The screen's item under (x, y): a choice node's; -1 elsewhere.
inline int ItemAt(const Layout& l, const nativemenu::RunMap& map, float x, float y) {
    for (std::size_t i = 0; i < l.posters.size() && i < map.posters.size(); ++i) {
        if (l.posters[i].Contains(x, y)) return map.posters[i].item;
    }
    for (const NodeBox& box : l.nodes) {
        if (!box.rect.Contains(x, y)) continue;
        const auto& node = map.layers[static_cast<std::size_t>(box.layer)][static_cast<std::size_t>(box.index)];
        return node.item;
    }
    return -1;
}

}  // namespace rmre5::runmaplayout
