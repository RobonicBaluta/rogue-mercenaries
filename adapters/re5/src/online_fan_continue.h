#pragma once

// CONTINUE ONLINE RUN at a fan map (2026-12-28, fan maps online: the "Online: the next batch" workshop's M). A saved online run
// may stand at a fan map both PCs had, but its lobby is opened (and its arena published as a number) before the PCs know which fan
// maps both have this time: so it goes on at Public Assembly (the carrier row, in every online pool), and Nemesis' Raccoon City
// Cemetery at his Public Assembly at night, on both PCs (each its own key, the same stage). The host's save and each player's part
// are rewritten to it as CONTINUE arms them; a fan map later on the route the partner lacks is another map then
// (RunController::ReplaceGoneMaps with the session's pool). Pure JSON and content; no game calls.

#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "online_maps.h"
#include "rm/content.h"

namespace rmre5::online_fans {

// The arena a saved online run at `stage` goes on at: Public Assembly for a fan map's key (or a hidden map made over one), Nemesis'
// own arena for his cemetery; any other arena itself. Never from what the map is on this PC: each part names its own PC's key, and
// either PC may have taken the map out since (a second read, 2026-12-28: a map's own row on one PC and row 0 on the other made the
// guest's start refuse the host's stage; its row may also be out of the pool without more enemy types).
inline int ContinueStage(const rm::Content& content, int stage) {
    const auto& nem = content.economy().nemesis;
    if (nem.enabled && nem.fan_key >= 0 && stage == nem.fan_key && content.FindMapByStage(nem.key) != nullptr) return nem.key;
    const rm::MapDef* map = stage >= 0 ? content.FindMapByStage(stage) : nullptr;
    const bool fan = (map != nullptr && (map->fan || map->fan_of >= 0)) ||
                     (stage >= online_maps::kFanLocalFirst && stage <= online_maps::kFanLocalLast);
    return fan ? online_maps::kCampaignCarrierRow : stage;
}

// The part's arena ("stage" of SaveOnlineContinuation's JSON; -1: none).
inline int PartStage(std::string_view own) {
    const nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    const auto it = j.is_object() ? j.find("stage") : j.end();
    return it != j.end() && it->is_number_integer() ? it->get<int>() : -1;
}

// That part at `to` (a won arena's too: its rewards are seen there).
inline std::optional<std::string> PartOnStage(std::string_view own, int to) {
    nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    if (!j.is_object() || !j.contains("stage") || to < 0) return std::nullopt;
    j["stage"] = to;
    return j.dump();
}

// The host's save (HostSession::SaveResume's JSON) with the arena it goes on at on `to` in place of `from`, its look gone (a won
// arena's too: online_stuck.h WithArena leaves those alone). Empty when the save does not stand at `from`.
inline std::optional<std::string> ResumeOnArena(std::string_view saved, int from, int to) {
    try {
        nlohmann::json j = nlohmann::json::parse(saved, nullptr, false);
        if (!j.is_object() || !j.contains("run") || !j["run"].is_string() || to < 0) return std::nullopt;
        nlohmann::json run = nlohmann::json::parse(j["run"].get<std::string>(), nullptr, false);
        if (!run.is_object()) return std::nullopt;
        nlohmann::json& node = run.at("run_map").at(run.at("map_layer").get<std::size_t>()).at(run.at("map_node").get<std::size_t>());
        if (node.at("map_key").get<int>() != from) return std::nullopt;
        node["map_key"] = to;
        node["look"] = "";
        j["run"] = run.dump();
        return j.dump();
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

}  // namespace rmre5::online_fans
