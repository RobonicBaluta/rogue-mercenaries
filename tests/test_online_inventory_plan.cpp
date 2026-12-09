#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_inventory_plan.h"

using namespace rmre5::online_inventory;

namespace {
std::optional<ItemRule> Rule(void*, std::uint16_t id) {
    ItemRule r;
    r.id = id;
    r.allowed = id == 0x0100 || id == 0x0201 || id == 0x0305 || id == 0x0402;
    r.modelAvailable = id != 0x0111;
    r.maxCount = id == 0x0201 ? 50 : 10;
    r.allowEmptyCount = (id >> 8) == 1;
    r.maxLevels.fill(5);
    return r;
}
Inventory Current() {
    Inventory inv{};
    inv[0] = {0x0100, 5, 0, 0, true};
    inv[1] = {0x0201, 30, 0, 0, false};
    inv[2] = {0x0305, 1, 0, 0, false};
    return inv;
}
}

TEST_CASE("Online inventory preflight preserves the equipped record and orders changes", "[online][online_inventory_plan]") {
    auto current = Current();
    auto target = current;
    target[1].count = 40;
    target[2] = {};
    target[4] = {0x0402, 1, 0, 0, false};
    const auto plan = PlanInventory(current, target, true, true, Rule);
    REQUIRE(plan.ok());
    REQUIRE(plan.count == 3);
    CHECK(plan.operations[0].kind == OperationKind::Clear);
    CHECK(plan.operations[0].cell == 2);
    CHECK(plan.operations[0].expected == current[2]);
    CHECK(plan.operations[1].kind == OperationKind::Update);
    CHECK(plan.operations[1].cell == 1);
    CHECK(plan.operations[1].expected == current[1]);
    CHECK(plan.operations[1].desired == target[1]);
    CHECK(plan.operations[2].kind == OperationKind::Create);
    CHECK(plan.operations[2].cell == 4);
    CHECK(Empty(plan.operations[2].expected));
    CHECK(plan.operations[2].desired == target[4]);
    CHECK(current == Current());
}

TEST_CASE("Online inventory preflight refuses unsafe equipped weapon changes", "[online][online_inventory_plan]") {
    auto current = Current();
    auto target = current;
    target[0] = {};
    auto plan = PlanInventory(current, target, true, true, Rule);
    CHECK(plan.error == PlanError::EquippedWeaponChange);
    CHECK(plan.count == 0);
    target = current;
    target[0].equipped = false;
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::EquippedWeaponChange);
    target = current;
    target[0] = {};
    target[3] = current[0];
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::EquippedWeaponChange);
    target = current;
    target[0].count = 0;
    CHECK(PlanInventory(current, target, true, true, Rule).ok());
}

TEST_CASE("Online inventory preflight validates local state, item rules and levels", "[online][online_inventory_plan]") {
    const auto current = Current();
    auto target = current;
    CHECK(PlanInventory(current, target, false, true, Rule).error == PlanError::LocalPlayerNotVerified);
    CHECK(PlanInventory(current, target, true, false, Rule).error == PlanError::InventoryNotSettled);
    CHECK(PlanInventory(current, target, true, true, nullptr).error == PlanError::ItemUnavailable);
    target[4] = {0x0402, 1, 0, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).ok());
    target[4] = {0x0403, 1, 0, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::ItemUnavailable);
    target[4] = {0x0201, 51, 0, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::CountOutOfRange);
    target[4] = {0x0305, 0, 0, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::CountOutOfRange);
    target[4] = {0x0305, 1, 1, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::UpgradeOutOfRange);
    target = current;
    target[0].levels0 = 6;
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::UpgradeOutOfRange);
    target = current;
    target[0].levels0 = 0x80000000u;
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::UpgradeOutOfRange);
    target = current;
    target[4] = {0, 1, 0, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::InvalidInventory);
}

// 2026-11-30 (S.T.A.R.S. Rebecca's two herbs, `host inventory plan refused (code=8)`): a create is promised where every other
// stack of its item is full by then; updates come before creates.
TEST_CASE("Online inventory preflight makes a second stack of an item once the others are full", "[online][online_inventory_plan]") {
    const auto rule = [](void*, std::uint16_t id) -> std::optional<ItemRule> {
        ItemRule r;
        r.id = id;
        r.allowed = r.modelAvailable = true;
        r.maxCount = id == 0x0305 ? 1 : 50;
        r.allowEmptyCount = (id >> 8) == 1;
        r.maxLevels.fill(5);
        return r;
    };
    Inventory current{};
    current[0] = {0x0100, 5, 0, 0, true};
    current[1] = {0x0201, 30, 0, 0, false};
    // Two herbs, one to a stack: two creates.
    auto herbs = current;
    herbs[3] = {0x0305, 1, 0, 0, false};
    herbs[4] = {0x0305, 1, 0, 0, false};
    const auto twoHerbs = PlanInventory(current, herbs, true, true, rule);
    REQUIRE(twoHerbs.ok());
    CHECK(twoHerbs.count == 2);
    // The kept rounds topped to their 50 (an update) before the rest's own cell is made (a create).
    auto rounds = current;
    rounds[1].count = 50;
    rounds[2] = {0x0201, 10, 0, 0, false};
    const auto split = PlanInventory(current, rounds, true, true, rule);
    REQUIRE(split.ok());
    REQUIRE(split.count == 2);
    CHECK(split.operations[0].kind == OperationKind::Update);
    CHECK(split.operations[0].cell == 1);
    CHECK(split.operations[1].kind == OperationKind::Create);
    CHECK(split.operations[1].cell == 2);
    // A stack with room left: a create could merge into it, still refused.
    auto room = current;
    room[2] = {0x0201, 10, 0, 0, false};
    CHECK(PlanInventory(current, room, true, true, rule).error == PlanError::AmbiguousStack);
}

TEST_CASE("Online inventory preflight refuses ambiguous stack creation", "[online][online_inventory_plan]") {
    const auto current = Current();
    auto target = current;
    target[4] = {0x0201, 1, 0, 0, false};
    CHECK(PlanInventory(current, target, true, true, Rule).error == PlanError::AmbiguousStack);
    // Existing duplicate stacks may remain unchanged; no new stack can merge.
    auto duplicated = current;
    duplicated[4] = {0x0201, 1, 0, 0, false};
    CHECK(PlanInventory(duplicated, duplicated, true, true, Rule).ok());
    auto changed = duplicated;
    changed[4].count = 2;
    CHECK(PlanInventory(duplicated, changed, true, true, Rule).ok());
}

namespace {
std::optional<ItemRule> StartRule(void*, std::uint16_t id) {
    ItemRule r;
    r.id = id;
    r.allowed = r.modelAvailable = true;
    r.maxCount = id == 0x0202 ? 150 : id == 0x0201 ? 50 : (id >> 8) == 1 ? 300 : 10;
    r.allowEmptyCount = (id >> 8) == 1;
    r.maxLevels.fill(5);
    return r;
}
std::array<int, kCells> Sizes(const Inventory& grid) {
    std::array<int, kCells> sizes{};
    for (std::size_t i = 0; i < kCells; ++i) {
        const auto rule = StartRule(nullptr, grid[i].item);
        sizes[i] = grid[i].item ? rule->maxCount : 0;
    }
    return sizes;
}
}  // namespace

// 2026-12-09, FDBW: three online starts stopped on `A hidden or retained item would merge with the new item.`, each a
// stack topped to its size with the rest in a cell of its own, as PlanInventory plans it. The grids are the host's
// `online startup: the starts:` lines.
TEST_CASE("A new stack beside a full one is no merge; one with room or a hidden record is", "[online][online_inventory_plan]") {
    const std::vector<std::uint16_t> none;
    SECTION("Sheva BSAA with Close Support: her 150 VZ61 rounds kept, its 60 their own cell") {
        Inventory current{};
        current[0] = {0x0102, 10, 0, 0, false};
        current[1] = {0x0201, 30, 0, 0, false};
        current[2] = {0x0202, 150, 0, 0, false};
        current[5] = {0x0103, 260, 0, 0, true};
        Inventory target{};
        target[0] = {0x0202, 60, 0, 0, false};
        target[2] = current[2];
        target[5] = current[5];
        const auto plan = PlanInventory(current, target, true, true, StartRule);
        REQUIRE(plan.ok());
        CHECK_FALSE(FindCreateMergeRisk(plan, current, Sizes(current), none));
        // The same with her stack's size unknown: refused.
        auto unknown = Sizes(current);
        unknown[2] = -1;
        const auto risk = FindCreateMergeRisk(plan, current, unknown, none);
        REQUIRE(risk);
        CHECK(risk->otherCell == 2);
    }
    SECTION("HUNK on Chris S.T.A.R.S.: the SIG 556's full 150 kept, his build's 90 their own cell") {
        Inventory current{};
        current[0] = {0x0202, 150, 0, 0, false};
        current[1] = {0x010B, 12, 0, 0, false};
        current[2] = {0x0209, 6, 0, 0, false};
        current[3] = {0x0109, 65, 0, 0, true};
        current[4] = {0x010C, 12, 0, 0, false};
        Inventory target{};
        target[0] = current[0];
        target[1] = {0x0113, 45, 0, 0, false};
        target[2] = {0x0202, 90, 0, 0, false};
        target[3] = current[3];
        target[4] = {0x010D, 1, 0, 0, false};
        const auto plan = PlanInventory(current, target, true, true, StartRule);
        REQUIRE(plan.ok());
        CHECK_FALSE(FindCreateMergeRisk(plan, current, Sizes(current), none));
    }
    SECTION("Wesker Midnight: his 50 handgun rounds kept, his build's 50 their own cell, Hand Cannon's gun and rounds fresh") {
        Inventory current{};
        current[0] = {0x0201, 50, 0, 0, false};
        current[1] = {0x0106, 5, 0, 0, false};
        current[2] = {0x0209, 6, 0, 0, false};
        current[3] = {0x0110, 21, 0, 0, true};
        current[4] = {0x011B, 6, 0, 0, false};
        current[5] = {0x010A, 5, 0, 0, false};
        Inventory target{};
        target[0] = current[0];
        target[1] = {0x0201, 50, 0, 0, false};
        target[2] = {0x011B, 5, 0, 0, false};
        target[3] = current[3];
        target[4] = {0x0209, 6, 0, 0, false};
        target[5] = {0x0422, 1, 0, 0, false};
        const auto plan = PlanInventory(current, target, true, true, StartRule);
        REQUIRE(plan.ok());
        CHECK_FALSE(FindCreateMergeRisk(plan, current, Sizes(current), none));  // the native M500 and rounds are cleared first
    }
    Inventory current{};
    current[0] = {0x0102, 10, 0, 0, true};
    current[1] = {0x0201, 30, 0, 0, false};
    SECTION("a kept stack the plan tops to its size first") {
        auto target = current;
        target[1].count = 50;
        target[2] = {0x0201, 10, 0, 0, false};
        const auto plan = PlanInventory(current, target, true, true, StartRule);
        REQUIRE(plan.ok());
        CHECK_FALSE(FindCreateMergeRisk(plan, current, Sizes(current), none));
        // The record takes 60 though the rule said 50: room left, so the game would add to it.
        auto sizes = Sizes(current);
        sizes[1] = 60;
        const auto risk = FindCreateMergeRisk(plan, current, sizes, none);
        REQUIRE(risk);
        CHECK(risk->item == 0x0201);
        CHECK(risk->createCell == 2);
        CHECK(risk->otherCell == 1);
        CHECK(risk->count == 50);
        CHECK(risk->size == 60);
    }
    SECTION("a record of the item outside the nine cells") {
        auto target = current;
        target[1].count = 50;
        target[2] = {0x0201, 10, 0, 0, false};
        const auto plan = PlanInventory(current, target, true, true, StartRule);
        REQUIRE(plan.ok());
        const auto risk = FindCreateMergeRisk(plan, current, Sizes(current), {0x0201});
        REQUIRE(risk);
        CHECK(risk->otherCell == -1);
    }
    SECTION("a stack the plan clears takes nothing") {
        auto target = current;
        target[1] = {0x0305, 1, 0, 0, false};
        target[2] = {0x0201, 30, 0, 0, false};
        const auto plan = PlanInventory(current, target, true, true, StartRule);
        REQUIRE(plan.ok());
        CHECK_FALSE(FindCreateMergeRisk(plan, current, Sizes(current), none));
    }
}
