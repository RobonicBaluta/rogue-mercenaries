// What a saved online run's part keeps for the run's record on the boards (2026-12-21, the user: "check that 'better together'
// achievement is achievable too"): a run saved to go on and then given up (ABANDON SAVED RUN, or another online run started)
// was banked but never sent, so its arenas counted for no board, BOUNTY goal or event mission, where solo's abandoned run is
// sent. Beside the part's own skin ("skin"): the run's length, the partner's leaderboards id, the host's perks and whether
// developer settings were on here. The part of a save from before has none of it: that run stays unsent.
#pragma once

#include <nlohmann/json.hpp>

#include <string>

#include "rm/common.h"

namespace rmre5::saved_board {

struct Board {
    std::string skin;
    int arenas = -1;  // the run's length in arenas (0 endless, -1 not known)
    std::string partner;
    rm::StringMap<int> perks;
    bool developer = false;
};

inline void Put(nlohmann::json& own, const Board& b) {
    nlohmann::json perks = nlohmann::json::object();
    for (const auto& [id, stacks] : b.perks) perks[id] = stacks;
    own["board"] = {{"arenas", b.arenas}, {"partner", b.partner}, {"perks", std::move(perks)}, {"developer", b.developer}};
}

// False: no such part (an older save, or one that cannot be read).
inline bool Read(const std::string& own, Board& out) {
    const nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    if (!j.is_object() || !j.contains("board") || !j["board"].is_object()) return false;
    Board b;
    const auto text = [](const nlohmann::json& from, const char* key) {
        const auto it = from.find(key);
        return it != from.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    const auto& board = j["board"];
    b.skin = text(j, "skin");
    if (const auto it = board.find("arenas"); it != board.end() && it->is_number_integer()) b.arenas = it->get<int>();
    b.partner = text(board, "partner");
    if (const auto it = board.find("perks"); it != board.end() && it->is_object())
        for (const auto& [id, stacks] : it->items())
            if (stacks.is_number_integer() && stacks.get<int>() > 0) b.perks[id] = stacks.get<int>();
    if (const auto it = board.find("developer"); it != board.end() && it->is_boolean()) b.developer = it->get<bool>();
    if (b.skin.empty()) return false;
    out = std::move(b);
    return true;
}

}  // namespace rmre5::saved_board
