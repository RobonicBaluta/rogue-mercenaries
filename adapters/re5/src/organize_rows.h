#pragma once

#include <cstdint>
#include <vector>

namespace rmre5 {

struct OrganizeRow {
    enum Kind { Cell, Stash, ToStorage, Take, Sell, ItemBox, Back } kind;
    int index;
};

constexpr int kStashPick = 100;
inline std::vector<OrganizeRow> OrganizeRows(int pick, int stashCount, bool itemBox) {
    std::vector<OrganizeRow> rows;
    for (int cell = 0; cell < 9; ++cell) rows.push_back({OrganizeRow::Cell, cell});
    if (pick >= 0) {
        rows.push_back({pick < kStashPick ? OrganizeRow::ToStorage : OrganizeRow::Take, 0});
        rows.push_back({OrganizeRow::Sell, 0});
    }
    for (int i = 0; i < stashCount; ++i) rows.push_back({OrganizeRow::Stash, i});
    if (pick < 0 && itemBox) rows.push_back({OrganizeRow::ItemBox, 0});
    rows.push_back({OrganizeRow::Back, 0});
    return rows;
}

// The game's own combinations (its item box table at 0x01146A00, item + item -> result): a green herb with a green one is the
// G+G mix (0x0307), with a red one the G+R mix (0x0309); the world's herbs (0x0301, 0x0302) are the same herbs. 0: none.
inline std::uint32_t HerbKind(std::uint32_t id) { return id == 0x0301 ? 0x0305 : id == 0x0302 ? 0x0306 : id; }
inline std::uint32_t CombineResult(std::uint32_t a, std::uint32_t b) {
    constexpr std::uint32_t kRecipes[][3] = {{0x0305, 0x0305, 0x0307}, {0x0305, 0x0306, 0x0309}, {0x0306, 0x0305, 0x0309}};
    for (const auto& r : kRecipes) {
        if (HerbKind(a) == r[0] && HerbKind(b) == r[1]) return r[2];
    }
    return 0;
}

inline int AfterStashRemoval(int selection, int erasedIndex) {
    if (selection == kStashPick + erasedIndex) return -1;
    return selection > kStashPick + erasedIndex ? selection - 1 : selection;
}

}  // namespace rmre5
