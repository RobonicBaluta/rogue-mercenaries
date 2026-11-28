#pragma once

#include <cstdint>
#include <optional>

namespace rmre5 {

struct OnlineEnemyList {
    std::uint32_t count = 0;
    std::uintptr_t array = 0;
};

// With native spawns held from match setup, sEnemy can have zero entries and
// no backing array. A missing manager or unreadable count is still unknown.
template <typename ReadCount, typename ReadArray>
std::optional<OnlineEnemyList> ReadOnlineEnemyList(std::uintptr_t manager, ReadCount readCount, ReadArray readArray) {
    OnlineEnemyList list;
    if (!manager || !readCount(manager, list.count) || list.count > 512) return std::nullopt;
    if (list.count != 0 && (!readArray(manager, list.array) || !list.array)) return std::nullopt;
    return list;
}

}  // namespace rmre5
