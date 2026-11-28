#pragma once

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

inline int AfterStashRemoval(int selection, int erasedIndex) {
    if (selection == kStashPick + erasedIndex) return -1;
    return selection > kStashPick + erasedIndex ? selection - 1 : selection;
}

}  // namespace rmre5
