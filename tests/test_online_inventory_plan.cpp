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
