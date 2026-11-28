#pragma once

#include <algorithm>
#include <vector>

#include "online_maps.h"
#include "rm/content.h"

namespace rmre5::online_maps {

inline std::vector<int> ArenaPool(const rm::Content& content) {
    std::vector<int> result;
    for (const auto& stage : kStages) {
        const auto* map = content.FindMapByStage(stage.key);
        if (map && !map->boss && std::any_of(map->roster.begin(), map->roster.end(), [](const auto& enemy) {
                return enemy.unit_class == "uEm10" && enemy.weight > 0;
            }))
            result.push_back(stage.key);
    }
    return result;
}

}  // namespace rmre5::online_maps
