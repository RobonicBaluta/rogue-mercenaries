#pragma once

// The owner's apply of an inventory command (ApplyOnlineInventoryCommand), its steps without the game: the adapter's port
// reads and writes the game's records (online_inventory_game.inc), a test's port a fake inventory that makes, merges and
// clears records as the game does. Moved here unchanged so the online start's repair can be tested through the same apply
// (the Online: The Next Level workshop, N4 "repair", 2026-12-10). The port's checks run in the order the adapter's ran them,
// and every refusal keeps its text.
//
// A port supplies: `View` (cells, records, maxima, allRecords as ReadOnlineInventoryLocal fills them), Valid() (the
// session's guard, before every write), Recent() (the arena clock is read), Read(View&), CachesDisjoint(),
// Canonical(item) (the id a record of it carries), Rule(view, item), Hidden(view), ClearAvailable(), Owns(record), ForgetBackGun(record), Clear(record),
// CreateCount(item, int&) (false: a gun's model or magazine is unavailable), Create(item, count), RecordItem(record),
// RecordEquipped(record), RecordMax(record), SetCell(record, cell), SetCount(record, count), and the log lines
// MergeRisk(risk, plan), CreateBlocked(op, step, record, risk, plan), MergedOntoHeld(op, record) and
// CapacityShort(op, record, maximum).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "online_inventory_journal.h"
#include "online_inventory_plan.h"

namespace rmre5::online_inventory {

enum class ApplyStatus { Applied, AlreadyApplied, Rejected, ChangedBeforeApply, PartialOrInterrupted };
struct ApplyResult {
    ApplyStatus status = ApplyStatus::Rejected;
    const char* reason = "Inventory command refused.";
};

namespace detail {
template <class Port>
struct PortRules {
    Port* port = nullptr;
    const typename Port::View* view = nullptr;
};
template <class Port>
std::optional<ItemRule> PortRule(void* opaque, std::uint16_t id) {
    const auto* rules = static_cast<const PortRules<Port>*>(opaque);
    if (!rules || !rules->port || !rules->view) return std::nullopt;
    return rules->port->Rule(*rules->view, id);
}
}  // namespace detail

// The caller must first validate the host command against its live handshake, epoch, local owner slot, expected stage and
// revision. The port's Valid() rechecks those conditions and the same match/player before every engine mutation.
template <class Port>
ApplyResult ApplyInventory(Port& port, const Inventory& target, std::uint64_t epoch, std::uint32_t revision, bool settled,
                           Journal& journal, const Inventory* expectedBefore = nullptr) {
    using View = typename Port::View;
    if (!port.Valid() || !settled || !port.Recent()) return {ApplyStatus::Rejected, "Local player or online session is not ready."};
    const auto previous = journal.Find(epoch, revision);
    if (previous != JournalStatus::Missing) {
        if (!journal.Matches(epoch, revision, target)) return {ApplyStatus::Rejected, "Command revision was reused with different contents."};
        if (previous == JournalStatus::Applied) {
            View current;
            if (!port.Valid() || !port.Read(current) || current.cells != target)
                return {ApplyStatus::PartialOrInterrupted, "Previously applied inventory has changed."};
            return {ApplyStatus::AlreadyApplied, "Command was already applied and verified."};
        }
        return {ApplyStatus::PartialOrInterrupted, "Command was already attempted and cannot be repeated."};
    }
    View before;
    if (!port.Read(before) || !port.CachesDisjoint())
        return {ApplyStatus::Rejected, "Local inventory or remote caches could not be checked safely."};
    if (expectedBefore && before.cells != *expectedBefore)
        return {ApplyStatus::ChangedBeforeApply, "Inventory changed before reward application."};
    // Never change an equipped item's fields while the game may be using it,
    // and keep existing weapon upgrade bytes exactly as the game supplied them.
    for (std::size_t i = 0; i < kCells; ++i) {
        if (target[i].item && port.Canonical(target[i].item) != target[i].item)
            return {ApplyStatus::Rejected, "Inventory item ID must be the canonical record ID."};
        if (before.cells[i].equipped && before.cells[i] != target[i])
            return {ApplyStatus::Rejected, "Changing the equipped item is not supported."};
        if (before.cells[i].item == target[i].item && before.cells[i].item &&
            (before.cells[i].levels0 != target[i].levels0 || before.cells[i].levels1 != target[i].levels1))
            return {ApplyStatus::Rejected, "Changing weapon upgrades is not supported."};
    }
    detail::PortRules<Port> rules{&port, &before};
    const auto plan = PlanInventory(before.cells, target, true, settled, detail::PortRule<Port>, &rules);
    if (!plan.ok()) return {ApplyStatus::Rejected, "Inventory preflight refused the requested layout."};
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        if (op.kind == OperationKind::Clear && !port.ClearAvailable())
            return {ApplyStatus::Rejected, "The native inventory clear is unavailable."};
        if (op.kind == OperationKind::Update && (before.maxima[op.cell] < 0 || op.desired.count > before.maxima[op.cell]))
            return {ApplyStatus::Rejected, "A requested count exceeds its current slot capacity."};
    }
    // The game's create adds to a record of its item with room, hidden ones outside the grid included: refuse a create one
    // the plan keeps could take, never one beside a stack the plan fills to its slot's size first (FindCreateMergeRisk).
    if (const auto risk = FindCreateMergeRisk(plan, before.cells, before.maxima, port.Hidden(before))) {
        port.MergeRisk(*risk, plan);
        return {ApplyStatus::Rejected, "A hidden or retained item would merge with the new item."};
    }
    if (!port.Valid() || !journal.Begin(epoch, revision, target)) return {ApplyStatus::Rejected, "Inventory journal or session is unavailable."};
    auto fail = [&](const char* reason) {
        journal.Finish(epoch, revision, false);
        return ApplyResult{ApplyStatus::PartialOrInterrupted, reason};
    };
    auto expected = before.cells;
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        View view;
        if (!port.Valid() || !port.CachesDisjoint() || !port.Read(view) || view.cells != expected || view.cells[op.cell] != op.expected)
            return fail("Session or inventory changed during application.");
        if (op.kind == OperationKind::Clear) {
            if (!view.records[op.cell] || view.cells[op.cell].equipped || !port.ClearAvailable())
                return fail("An equipped record or unavailable native clear cannot be used.");
            if (!port.Valid()) return fail("Session changed before clearing an item.");
            if (!port.Owns(view.records[op.cell]) || !port.ForgetBackGun(view.records[op.cell]))
                return fail("Local back-gun cache could not be checked.");
            if (!port.Valid() || !port.Clear(view.records[op.cell])) return fail("The native inventory clear failed.");
            expected[op.cell] = {};
        } else {
            auto record = view.records[op.cell];
            if (op.kind == OperationKind::Create) {
                // Its other records as they are now (the updates ran): each a grid cell at its slot's size, none outside.
                InventoryPlan step;
                step.operations[0] = op;
                step.count = 1;
                const auto risk = FindCreateMergeRisk(step, view.cells, view.maxima, port.Hidden(view));
                if (record || risk || !port.Valid()) {
                    port.CreateBlocked(op, i, record, risk, plan);
                    return fail("The destination item or cell is no longer free.");
                }
                int createCount = 1;
                if (!port.CreateCount(op.desired.item, createCount)) return fail("Weapon model or magazine is unavailable.");
                if (!port.Valid()) return fail("Session changed before creating an item.");
                record = port.Create(op.desired.item, createCount);
                // A record held before this step: the game added to it instead of making one (its count is not this cell's).
                if (record && std::find(view.allRecords.begin(), view.allRecords.end(), record) != view.allRecords.end()) {
                    port.MergedOntoHeld(op, record);
                    return fail("The game added the new item to a record held already.");
                }
                if (!record || !port.Valid() || !port.Owns(record) || !port.CachesDisjoint() || !port.ForgetBackGun(record) ||
                    port.RecordItem(record) != op.desired.item || port.RecordEquipped(record) != 0)
                    return fail("Created inventory record could not be verified.");
                if (!port.SetCell(record, op.cell)) return fail("Inventory cell could not be assigned.");
            }
            if (!record || !port.Valid() || port.RecordItem(record) != op.desired.item) return fail("Inventory record changed.");
            const int maximum = port.RecordMax(record);
            if (maximum < 0 || op.desired.count > maximum) {
                port.CapacityShort(op, record, maximum);
                return fail("Inventory count exceeds the actual slot capacity.");
            }
            if (!port.SetCount(record, op.desired.count)) return fail("Inventory count could not be set.");
            // Upgrade levels were checked unchanged above, and newly created
            // items must start at zero. Never write untrusted level bytes here.
            expected[op.cell] = op.desired;
        }
        View after;
        if (!port.Valid() || !port.Read(after) || after.cells != expected)
            return fail("Inventory readback did not match the requested operation.");
    }
    View final;
    if (!port.Valid() || !port.Read(final) || final.cells != target) return fail("Final inventory readback failed.");
    if (!journal.Finish(epoch, revision, true)) return fail("Inventory journal could not commit.");
    return {ApplyStatus::Applied, "Local inventory applied and verified."};
}

}  // namespace rmre5::online_inventory
