#pragma once

// Side-effect-free conservative preflight for applying a host inventory command
// to this machine's OWN player. This does not authorize or perform game writes.
// The caller must obtain an authoritative local-player identity and a complete,
// settled grid, validate its real capabilities and re-check every operation
// immediately before performing it. Before the first mutation the caller must
// journal (epoch, revision) as in-flight and never apply that operation again,
// including when transport acknowledgement or session resolution fails. Recheck
// session, generation and local-player identity before every operation. Engine
// failures may leave a partial update: abort the transaction and do not retry or
// acknowledge success. Read back and compare all nine cells before completing it.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "online_inventory_codec.h"

namespace rmre5::online_inventory {

struct ItemRule {
    std::uint16_t id = 0;
    std::uint16_t maxCount = 0;
    // The item is in the local content allowlist AND its game definition exists.
    bool allowed = false;
    // For weapons, the actual model/archive must already be loaded locally.
    bool modelAvailable = false;
    bool allowEmptyCount = false;
    bool allowInfinite = false; // high bit of the fourth upgrade byte
    std::array<std::uint8_t, 8> maxLevels{};
};
using FindItemRule = std::optional<ItemRule> (*)(void* context, std::uint16_t id);

enum class PlanError {
    None,
    LocalPlayerNotVerified,
    InventoryNotSettled,
    InvalidInventory,
    ItemUnavailable,
    CountOutOfRange,
    UpgradeOutOfRange,
    EquippedWeaponChange,
    AmbiguousStack,
};

enum class OperationKind { Clear, Update, Create };
struct Operation {
    OperationKind kind = OperationKind::Clear;
    std::uint8_t cell = 0;
    Cell expected{}; // exact value which must still be present before this step
    Cell desired{};
};
struct InventoryPlan {
    PlanError error = PlanError::None;
    // At most nine clears, nine updates/creates. Clears precede creations.
    std::array<Operation, kCells * 2> operations{};
    std::size_t count = 0;
    bool ok() const { return error == PlanError::None; }
};

inline bool ValidateInventoryShape(const Inventory& inventory) {
    Message sample;
    sample.senderSlot = 0;
    sample.ownerSlot = 0;
    sample.senderChallenge = 1;
    sample.recipientChallenge = 2;
    sample.epoch = 1;
    sample.revision = 1;
    sample.inventory = inventory;
    return Valid(sample);
}

inline PlanError ValidateTargetItem(const Cell& c, FindItemRule lookup, void* context) {
    if (Empty(c)) return PlanError::None;
    if (!lookup) return PlanError::ItemUnavailable;
    const auto rule = lookup(context, c.item);
    if (!rule || !rule->allowed || rule->id != c.item ||
        ((c.item >> 8) == 1 && !rule->modelAvailable)) return PlanError::ItemUnavailable;
    if (c.count > rule->maxCount || (!rule->allowEmptyCount && c.count == 0)) return PlanError::CountOutOfRange;
    // Eight packed per-weapon upgrade bytes. Non-weapons do not accept them.
    if ((c.item >> 8) != 1 && (c.levels0 || c.levels1)) return PlanError::UpgradeOutOfRange;
    for (std::size_t i = 0; i < 8; ++i) {
        std::uint8_t value = static_cast<std::uint8_t>((i < 4 ? c.levels0 : c.levels1) >> (8 * (i % 4)));
        if (i == 3 && (value & 0x80u)) {
            if (!rule->allowInfinite) return PlanError::UpgradeOutOfRange;
            value &= 0x7Fu;
        }
        if (value > rule->maxLevels[i]) return PlanError::UpgradeOutOfRange;
    }
    return PlanError::None;
}

inline InventoryPlan PlanInventory(const Inventory& current, const Inventory& target,
                                   bool localPlayerVerified, bool inventorySettled,
                                   FindItemRule lookup, void* context = nullptr) {
    InventoryPlan plan;
    auto fail = [&](PlanError error) {
        InventoryPlan result;
        result.error = error;
        return result;
    };
    if (!localPlayerVerified) return fail(PlanError::LocalPlayerNotVerified);
    if (!inventorySettled) return fail(PlanError::InventoryNotSettled);
    if (!ValidateInventoryShape(current) || !ValidateInventoryShape(target)) return fail(PlanError::InvalidInventory);
    for (const auto& cell : target) {
        const auto error = ValidateTargetItem(cell, lookup, context);
        if (error != PlanError::None) return fail(error);
    }
    // Never clear an equipped record or assume an engine weapon-switch succeeds.
    // A future live-proven switch routine can handle different equipped weapons.
    for (std::size_t i = 0; i < kCells; ++i) {
        if (current[i].equipped != target[i].equipped ||
            (current[i].equipped && current[i].item != target[i].item)) return fail(PlanError::EquippedWeaponChange);
    }
    // Clears, then updates, then creates: an update makes no record, so every stack a create could meet holds its final
    // count by then. The game's creation helper may merge an item into another stack of it with room instead of creating
    // the requested cell, so a create is promised only where every other stack of its item is full at that point: two
    // herbs (a herb stacks to one) are two creates, and the rest of a stack topped to its size a cell of its own
    // (2026-11-30: S.T.A.R.S. Rebecca's two herbs, `host inventory plan refused (code=8)`).
    Inventory state = current;
    for (std::size_t i = 0; i < kCells; ++i) {
        if (current[i].item && current[i].item != target[i].item) state[i] = {};
        else if (target[i].item && target[i].item == current[i].item) state[i] = target[i];
    }
    for (std::size_t i = 0; i < kCells; ++i) {
        if (!target[i].item || target[i].item == current[i].item) continue;
        const auto rule = lookup ? lookup(context, target[i].item) : std::nullopt;
        for (std::size_t j = 0; j < kCells; ++j) {
            if (i != j && state[j].item == target[i].item && (!rule || state[j].count < rule->maxCount))
                return fail(PlanError::AmbiguousStack);
        }
        state[i] = target[i];
    }
    for (std::size_t i = 0; i < kCells; ++i) {
        if (current[i].item && current[i].item != target[i].item)
            plan.operations[plan.count++] = {OperationKind::Clear, static_cast<std::uint8_t>(i), current[i], {}};
    }
    for (std::size_t i = 0; i < kCells; ++i) {
        if (!target[i].item || target[i] == current[i] || target[i].item != current[i].item) continue;
        plan.operations[plan.count++] = {OperationKind::Update, static_cast<std::uint8_t>(i), current[i], target[i]};
    }
    for (std::size_t i = 0; i < kCells; ++i) {
        if (!target[i].item || target[i].item == current[i].item) continue;
        plan.operations[plan.count++] = {OperationKind::Create, static_cast<std::uint8_t>(i), Cell{}, target[i]};
    }
    return plan;
}

// A create the game's creation helper could turn into an addition to a record of its item that is already there: it adds
// to one with room (2026-12-06, S.T.A.R.S. Barry: `0209 could not be made in cell 4 ... the item's own record sits in cell
// 2`) and makes a new record beside a full one (offline, GiveItem: `item 0202 x40 -> 33 stacked, 1 new slot(s)`). So a
// create is safe where every record of its item the plan keeps is a grid cell at its slot's size by the time the creates
// run (clears and updates first, as PlanInventory orders them), and no record of it sits outside the nine cells (the knife's
// and the hands' cells, the game's own), where no plan reaches. 2026-12-09 (three online starts, FDBW): the apply refused
// every create of an item another cell kept, so PlanInventory's "a stack topped to its size, the rest its own cell"
// (Sheva's 150 VZ61 rounds and Close Support's 60: `seat 1 C0:0202x60 C2:0202x150`) never applied.
struct CreateMergeRisk {
    std::uint16_t item = 0;
    std::uint8_t createCell = 0;  // the create's cell
    int otherCell = -1;           // the kept record's grid cell; -1: a record of the item outside the nine cells
    std::uint16_t count = 0;      // that stack's count when the create runs
    int size = 0;                 // its slot's size (the record's own maximum; below 1 unknown)
};
// `sizes`: each cell's record maximum, as the game's record says. `hidden`: the items of the records outside the grid.
inline std::optional<CreateMergeRisk> FindCreateMergeRisk(const InventoryPlan& plan, const Inventory& current,
                                                          const std::array<int, kCells>& sizes,
                                                          const std::vector<std::uint16_t>& hidden) {
    Inventory state = current;  // after the clears and updates
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        if (op.cell >= kCells) continue;
        if (op.kind == OperationKind::Clear) state[op.cell] = {};
        else if (op.kind == OperationKind::Update) state[op.cell] = op.desired;
    }
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        if (op.kind != OperationKind::Create) continue;
        const std::uint16_t item = op.desired.item;
        if (std::find(hidden.begin(), hidden.end(), item) != hidden.end()) return CreateMergeRisk{item, op.cell, -1, 0, 0};
        for (std::size_t c = 0; c < kCells; ++c) {
            // Only the records there before the plan: the creates' own cells are PlanInventory's (its rule's sizes).
            if (c == op.cell || current[c].item != item || state[c].item != item) continue;
            if (sizes[c] < 1 || state[c].count < sizes[c])
                return CreateMergeRisk{item, op.cell, static_cast<int>(c), state[c].count, sizes[c]};
        }
    }
    return std::nullopt;
}

}  // namespace rmre5::online_inventory
