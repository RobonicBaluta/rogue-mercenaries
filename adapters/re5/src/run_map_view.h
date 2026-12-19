// NEXT ROUTE's run map from the run (Route C, the canvas "Your picks, refined", 2026-11-29): the snapshot's map layers,
// the road the run took (its arenas' results: a layer's played node is the one whose map its result names), where it is
// now, and the choices on screen (its route choices, in the order the screen lists them).
#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <vector>

#include "native_menu.h"
#include "rm/routes.h"
#include "rm/run_state.h"

namespace rmre5::runmapview {

inline const char* Letter(rm::Rating r) {
    switch (r) {
        case rm::Rating::S: return "S";
        case rm::Rating::A: return "A";
        case rm::Rating::B: return "B";
        default: return "C";
    }
}

/// A map not played yet that is new to this player (the New Maps workshop, p-new): tagged on the map while it lies ahead.
inline bool TagsNew(const nativemenu::MapNode& node) {
    using State = nativemenu::MapNode::State;
    return !node.stop && !node.boss && node.stage >= 0 && (node.state == State::Choice || node.state == State::Later);
}
/// A route choice's line with the tag's words ("TIER 2   NEW MAP").
inline std::string NewDetail(const std::string& detail) { return detail.empty() ? "NEW MAP" : detail + "   NEW MAP"; }

/// A route choice's line with its map's look ("TIER 2   NIGHT").
inline std::string LookDetail(const std::string& detail, const std::string& look) { return detail.empty() ? look : detail + "   " + look; }

inline nativemenu::RunMap Make(const std::vector<std::vector<rm::RunMapNodeView>>& layers, const std::vector<rm::ArenaResult>& results,
                               const std::vector<rm::RouteChoice>& choices, const std::function<bool(int)>& isNew = {}) {
    using State = nativemenu::MapNode::State;
    nativemenu::RunMap map;
    int hereLayer = -1, hereNode = -1;
    for (std::size_t l = 0; l < layers.size(); ++l) {
        for (std::size_t n = 0; n < layers[l].size(); ++n) {
            if (layers[l][n].current) {
                hereLayer = static_cast<int>(l);
                hereNode = static_cast<int>(n);
            }
        }
    }
    const auto resultOf = [&](std::size_t layer) -> const rm::ArenaResult* {
        for (const auto& r : results) {
            if (r.arena == static_cast<int>(layer) + 1) return &r;
        }
        return nullptr;
    };
    std::vector<int> bossArenas;
    for (std::size_t l = 0; l < layers.size(); ++l) {
        std::vector<nativemenu::MapNode> out;
        bool bossLayer = false;
        for (std::size_t n = 0; n < layers[l].size(); ++n) {
            const auto& v = layers[l][n];
            nativemenu::MapNode node;
            node.boss = !v.boss_name.empty();
            node.nightmare = node.boss && v.nightmare;
            bossLayer = bossLayer || node.boss;
            node.name = node.boss ? v.boss_name : !v.arena_name.empty() ? v.arena_name : v.route_name;
            // Los Iluminados' arena: its map's name as any other, the cult a tag on its picture (the route's help says it too).
            if (!node.boss && !v.stop && !v.cult_name.empty()) {
                node.event = v.cult_name;
                std::transform(node.event.begin(), node.event.end(), node.event.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
            }
            node.stage = v.map_key;
            node.tier = std::clamp(v.tier, 1, 3);
            node.next = v.next;
            const auto* result = resultOf(l);
            const bool played = result && !v.arena_name.empty() && result->arena_name == v.arena_name;
            if (static_cast<int>(l) < hereLayer) {
                node.state = played ? State::Done : State::Skipped;
            } else if (static_cast<int>(l) == hereLayer) {
                node.state = static_cast<int>(n) == hereNode ? State::Here : State::Skipped;
            } else if (static_cast<int>(l) == hereLayer + 1) {
                node.state = State::Skipped;
                for (std::size_t i = 0; i < choices.size(); ++i) {
                    if (choices[i].node == static_cast<int>(n)) {
                        node.state = State::Choice;
                        node.item = static_cast<int>(i);
                    }
                }
            } else {
                node.state = State::Later;
            }
            if ((node.state == State::Done || node.state == State::Here) && result && (played || node.state == State::Here)) {
                node.rating = result->plus ? "S+" : Letter(result->rating);
            }
            // A "?" stop: just "?" until it is met, then its name; no letter for one met without a fight.
            node.stop = v.stop;
            if (node.stop) {
                const bool met = (node.state == State::Done || node.state == State::Here) && result && !result->stop_title.empty();
                node.name = met ? result->stop_title : "?";
                if (result && !result->stop_id.empty()) node.rating.clear();
            }
            node.fresh = isNew && TagsNew(node) && isNew(node.stage);
            if (!node.stop) {
                node.look = v.look;
                std::transform(node.look.begin(), node.look.end(), node.look.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
            }
            out.push_back(std::move(node));
        }
        if (bossLayer) bossArenas.push_back(static_cast<int>(l) + 1);
        map.layers.push_back(std::move(out));
    }
    if (!bossArenas.empty()) {
        std::string list;
        for (std::size_t i = 0; i < bossArenas.size(); ++i) {
            if (i > 0) list += i + 1 == bossArenas.size() ? " and " : ", ";
            list += std::to_string(bossArenas[i]);
        }
        map.note = (bossArenas.size() == 1 ? "Boss at arena " : "Bosses at arenas ") + list;
    }
    return map;
}

}  // namespace rmre5::runmapview
