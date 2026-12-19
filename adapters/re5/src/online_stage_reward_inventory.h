#pragma once

// Game-thread-only reward inventory delivery for an already armed startup
// exchange. The guest reports a fresh cleared-stage grid as snapshot revision
// 3, and applies command revision 2 itself. Additive grants may be rebased
// onto a newer owner grid; the native adapter guards and verifies every write.
// This does not synchronize perks,
// health, supplies, or weapon effects; verifyEffects must explicitly prove
// every non-inventory effect for the selected owner before delivery succeeds.
#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "online_stage_results_runtime.h"
#include "online_starting_layout.h"

namespace rmre5::online_stage {

struct RewardGridPlan {
    online_inventory::Inventory target{};
    // Item units that could not safely fit, in exactly the grant batch order.
    std::vector<int> overflowCounts;
};

inline std::optional<RewardGridPlan> PlanRewardGrid(
    const online_inventory::Inventory& current, const std::vector<rm::ItemGrant>& grants,
    online_inventory::StartingItemCapacity capacity, void* context = nullptr,
    bool (*canCreate)(void*, std::uint16_t) = nullptr) {
    using namespace online_inventory;
    if (!capacity || !ValidateInventoryShape(current)) return std::nullopt;
    RewardGridPlan plan;
    plan.target = current;
    plan.overflowCounts.reserve(grants.size());
    for (const auto& grant : grants) {
        if (grant.game_item <= 0 || grant.game_item > 0xffff || grant.count <= 0) return std::nullopt;
        const auto item = static_cast<std::uint16_t>(grant.game_item);
        const auto limit = capacity(context, item);
        if (!limit) return std::nullopt; // unknown or unsupported item is not capacity overflow
        std::size_t existing = kCells, matches = 0;
        for (std::size_t i = 0; i < kCells; ++i) {
            if (plan.target[i].item == item) { existing = i; ++matches; }
        }
        int placed = 0;
        // M11b B5 (2026-11-29): a gun (the weapon group's firearms, not its grenades) is one new record with its full
        // magazine (`limit`), the whole grant placed; never a second copy of a gun already in the grid.
        const bool gun = (item >> 8) == 1 && !ShopConsumable(item);
        if (gun) {
            if (matches == 0 && (!canCreate || canCreate(context, item))) {
                std::size_t free = 0;
                while (free < kCells && !Empty(plan.target[free])) ++free;
                if (free < kCells) {
                    plan.target[free] = {item, limit, 0, 0, false};
                    placed = grant.count;
                }
            }
            plan.overflowCounts.push_back(grant.count - placed);
            continue;
        }
        if (matches == 1) {
            auto& cell = plan.target[existing];
            if (!cell.equipped && !cell.levels0 && !cell.levels1 && cell.count < limit) {
                placed = std::min<int>(grant.count, limit - cell.count);
                cell.count = static_cast<std::uint16_t>(cell.count + placed);
            }
            // Never create a second stack: the game's create helper may merge
            // it into the first, making the promised owner readback unsafe.
        } else if (matches == 0 && (!canCreate || canCreate(context, item))) {
            std::size_t free = 0;
            while (free < kCells && !Empty(plan.target[free])) ++free;
            if (free < kCells) {
                placed = std::min<int>(grant.count, limit);
                plan.target[free] = {item, static_cast<std::uint16_t>(placed), 0, 0, false};
            }
        }
        // Ambiguous duplicate stacks are preserved untouched.
        plan.overflowCounts.push_back(grant.count - placed);
    }
    if (!ValidateInventoryShape(plan.target)) return std::nullopt;
    return plan;
}

// Only positive, non-equipped item additions may be rebased. No command may
// delete, move, equip, downgrade or otherwise mutate the guest's old records.
inline std::optional<std::vector<online_inventory::StartingItem>> RewardAdditions(
    const online_inventory::Inventory& before, const online_inventory::Inventory& target) {
    if (!online_inventory::ValidateInventoryShape(before) || !online_inventory::ValidateInventoryShape(target))
        return std::nullopt;
    std::vector<online_inventory::StartingItem> additions;
    for (std::size_t i = 0; i < before.size(); ++i) {
        const auto& old = before[i];
        const auto& next = target[i];
        if (old == next) continue;
        if (online_inventory::Empty(old)) {
            if (!next.item || !next.count || next.equipped || next.levels0 || next.levels1) return std::nullopt;
            additions.push_back({next.item, next.count});
            continue;
        }
        auto unchanged = old;
        unchanged.count = next.count;
        if (old.equipped || next.count <= old.count || unchanged != next) return std::nullopt;
        additions.push_back({next.item, static_cast<std::uint16_t>(next.count - old.count)});
    }
    return additions;
}

// Refused: nothing was written. Partial: a write began and stopped (M11b A2: only a refusal may become Naira).
enum class RewardOwnerApply { Pending, Applied, Refused, Partial };
struct RewardPlanningResult {
    RewardOwnerApply status = RewardOwnerApply::Refused;
    std::optional<RewardGridPlan> plan;
};
struct RewardGridCallbacks {
    std::function<void(const char*)> logFailure;
    std::function<std::optional<online_inventory::Inventory>()> readOwn;
    std::function<RewardPlanningResult(
        int, const online_inventory::Inventory&, const rm::RunSnapshot&,
        const std::optional<online_run::GrantBatch>&)> makePlan;
    // Must revalidate epoch, generation, live peer, local actor, and Cleared on
    // every mutation; journal the revision and read back the complete grid.
    std::function<RewardOwnerApply(const online_inventory::Inventory&, const online_inventory::Inventory&,
                                   std::uint32_t)> applyOwn;
    // The guest uses the original reported grid only to derive additive
    // grants. Its owner-side callback rebases and verifies the live grid.
    std::function<RewardOwnerApply(const online_inventory::Inventory&, const online_inventory::Inventory&,
                                   std::uint32_t)> applyGuest;
    // The guest refused the reward's items with nothing written (M11b A2): the host pays them as Naira. Optional.
    std::function<void()> guestRefused;
    // True only when all non-grid effects have independently been applied and
    // verified for this owner. Never infer this from an inventory ACK.
    std::function<bool(int, const online_reward::Offer&, const rm::RunSnapshot&,
                       const std::optional<online_run::GrantBatch>&)> verifyEffects;
};

struct RewardGridNetProbePort {
    auto Status() const { return netprobe::GetInventoryExchangeStatus(); }
    auto PendingSnapshot() const { return netprobe::PendingInventorySnapshot(); }
    bool ResolveSnapshot(std::uint32_t r, bool ok) { return netprobe::ResolveInventorySnapshot(r, ok); }
    bool BeginSnapshot(const online_inventory::Inventory& i) { return netprobe::BeginInventorySnapshot(i); }
    auto PendingCommand() const { return netprobe::PendingInventoryCommand(); }
    bool ResolveCommand(std::uint32_t r, bool ok) { return netprobe::ResolveInventoryCommand(r, ok); }
    bool SendAcknowledgement() { return netprobe::SendInventoryAcknowledgement(); }
    bool SendSnapshotAcknowledgement() { return netprobe::SendInventorySnapshotAcknowledgement(); }
    bool SendCommand() { return netprobe::SendInventoryCommand(); }
    bool SendSnapshot() { return netprobe::SendInventorySnapshot(); }
    bool BeginCommand(const online_inventory::Inventory& i) { return netprobe::BeginInventoryCommand(i); }
};

template<class Port = RewardGridNetProbePort>
class BasicRewardGridDelivery {
public:
    BasicRewardGridDelivery(std::uint64_t epoch, bool host, RewardGridCallbacks callbacks, Port port = {})
        : epoch_(epoch), host_(host), callbacks_(std::move(callbacks)), port_(std::move(port)) {}

    // Called every game update on BOTH peers after the cleared snapshot. The
    // caller also enforces the same live match and actor checks on every call.
    bool Tick(double now) {
        if (failed_ || !epoch_ || !std::isfinite(now)) return false;
        const auto status = port_.Status();
        // M11b A2 (2026-11-30): the guest may refuse the reward's command with nothing written; the exchange goes on
        // past it (the host pays those items as Naira, Poll; the shop's commands follow it). Any other refusal is the end.
        const bool refusedClean = status.rejected && (host_ ? commandStarted_ || guestRefused_ : guestRefusedClean_);
        if (!status.armed || status.localIsHost != host_ || status.epoch != epoch_ ||
            (status.rejected && !refusedClean) || status.snapshotRejected) return Fail("inventory exchange is not ready");
        if (host_ && status.rejected && !guestRefused_) {
            guestRefused_ = true;
            commandStarted_ = false;  // answered: nothing more to send
        }
        if (host_) {
            if (const auto snapshot = port_.PendingSnapshot()) {
                if (snapshot->revision != 3 || peerGrid_ ||
                    !online_inventory::ValidateInventoryShape(snapshot->inventory) ||
                    !port_.ResolveSnapshot(snapshot->revision, true)) return Fail("guest reward snapshot was refused");
                peerGrid_ = snapshot->inventory;
            }
        } else {
            // The preceding starting-grid ACK may still be in flight after the
            // host activated combat. Wait before opening snapshot revision 3.
            if (!ownGrid_ && status.snapshotAcknowledged >= 2) {
                if (!snapshotSince_) snapshotSince_ = now;
                const auto current = callbacks_.readOwn ? callbacks_.readOwn() : std::nullopt;
                if (!current) {
                    if (now >= *snapshotSince_ && now - *snapshotSince_ < 5.0) return true;
                    return Fail("guest inventory did not settle for the reward snapshot");
                }
                if (!port_.BeginSnapshot(*current)) return Fail("guest reward snapshot could not be sent");
                ownGrid_ = *current;
            }
            if (const auto command = port_.PendingCommand()) {
                if (!commandSince_) commandSince_ = now;
                const auto applied = command->revision == 2 && ownGrid_ && callbacks_.applyGuest
                    ? callbacks_.applyGuest(*ownGrid_, command->inventory, command->revision)
                    : RewardOwnerApply::Refused;
                if (applied == RewardOwnerApply::Pending && now >= *commandSince_ && now - *commandSince_ < 5.0)
                    return true; // retry while the owner inventory/action settles
                const bool valid = applied == RewardOwnerApply::Applied;
                if (!port_.ResolveCommand(command->revision, valid)) return Fail("guest reward response could not be recorded");
                port_.SendAcknowledgement();
                // M11b A2: refused before any change, or never settled: nothing was written, the host pays the items as
                // Naira and the arena goes on. A write that stopped part way is the end.
                if (applied == RewardOwnerApply::Partial) return Fail("guest reward inventory was written in part");
                if (!valid) {
                    guestRefusedClean_ = true;
                    if (callbacks_.guestRefused) callbacks_.guestRefused();
                }
            }
        }
        if (now >= nextSend_) {
            nextSend_ = now + 1.0;
            if (host_) {
                if (peerGrid_) port_.SendSnapshotAcknowledgement();
                if (commandStarted_) port_.SendCommand();
            } else {
                if (status.snapshotPending) port_.SendSnapshot();
                if (status.settled >= 2) port_.SendAcknowledgement();  // the reward's answer, either way
            }
        }
        return true;
    }

    DeliveryCallbacks Bind() {
        return {
            // Items, Naira and guns (M11b B5's gun delivery; a named gun, 2026-12-11, is its base gun's item in the grid, the
            // host playing its traits), and the refine card (2026-12-19: the host's run refines the gun, as the online shop's
            // refine; nothing reaches the grid). Perks stay off the online reward screen.
            [](const online_reward::Offer& offer) {
                return offer.kind == "item" || offer.kind == "supplies" || offer.kind == "weapon" || offer.kind == "named" ||
                       offer.kind == "refine";
            },
            [this](int seat, const online_reward::Offer& offer, const rm::RunSnapshot& selected, const std::optional<online_run::GrantBatch>& grants,
                   std::uint32_t& revision) {
                if (!host_ || failed_ || seat < 0 || seat > 1 || selected_[seat] ||
                    !callbacks_.makePlan || !callbacks_.verifyEffects) return false;
                offers_[seat] = offer; selected_[seat] = selected; grants_[seat] = grants; revision = 2;
                return true;
            },
            [this](int seat, std::uint32_t revision) { return Poll(seat, revision); },
            [this](int seat, std::uint32_t revision) -> std::vector<int> {
                if (seat < 0 || seat > 1 || revision != 2 || !confirmed_[seat] || !plans_[seat]) return {};
                return plans_[seat]->overflowCounts;
            },
            [this](int seat, std::uint32_t revision) {
                return seat >= 0 && seat <= 1 && revision == 2 && !confirmed_[seat] && unapplied_[seat];
            }
        };
    }
private:
    Delivery Poll(int seat, std::uint32_t revision) {
        if (failed_ || !host_ || seat < 0 || seat > 1 || revision != 2 || !selected_[seat]) return Delivery::Failed;
        if (confirmed_[seat]) return Delivery::Confirmed;
        if (!callbacks_.verifyEffects(seat, offers_[seat], *selected_[seat], grants_[seat])) return Delivery::Failed;
        if (!started_[seat]) {
            std::optional<online_inventory::Inventory> grid;
            if (seat == 0 && callbacks_.readOwn) grid = callbacks_.readOwn();
            if (seat == 1) grid = peerGrid_;
            if (!grid) return Delivery::Pending;
            const auto result = callbacks_.makePlan(seat, *grid, *selected_[seat], grants_[seat]);
            if (result.status == RewardOwnerApply::Pending) return Delivery::Pending;
            if (result.status != RewardOwnerApply::Applied || !result.plan) return Unapplied(seat);  // no plan: nothing written
            const auto& plan = *result.plan;
            if (plan.overflowCounts.size() != (grants_[seat] ? grants_[seat]->items.size() : 0)) return Unapplied(seat);
            if (seat == 0) {
                const auto applied = callbacks_.applyOwn ? callbacks_.applyOwn(plan.target, *grid, revision) : RewardOwnerApply::Refused;
                if (applied == RewardOwnerApply::Pending) return Delivery::Pending;
                if (applied == RewardOwnerApply::Refused) return Unapplied(seat);
                if (applied != RewardOwnerApply::Applied) return Delivery::Failed;  // a partial write stays fatal
                plans_[seat] = plan;
                confirmed_[seat] = true;
                return Delivery::Confirmed;
            }
            if (!port_.BeginCommand(plan.target)) return Unapplied(seat);  // never sent
            plans_[seat] = plan;
            commandStarted_ = true;
            started_[seat] = true;
        }
        const auto status = port_.Status();
        if (!status.armed || !status.localIsHost || status.epoch != epoch_) return Delivery::Failed;
        // M11b A2: the guest refused it with nothing written (a write of its that stopped part way ends its own arena
        // instead): its items are paid as Naira.
        if (status.rejected) return Unapplied(seat);
        if (status.acknowledged != revision) return Delivery::Pending;
        confirmed_[seat] = true;
        return Delivery::Confirmed;
    }
    // A delivery that failed with nothing written (M11b A2): the caller may pay its items as Naira.
    Delivery Unapplied(int seat) {
        unapplied_[static_cast<std::size_t>(seat)] = true;
        return Delivery::Failed;
    }
    bool Fail(const char* reason) {
        failed_ = true;
        if (callbacks_.logFailure) callbacks_.logFailure(reason);
        return false;
    }
    std::uint64_t epoch_ = 0;
    bool host_ = false, failed_ = false, commandStarted_ = false;
    double nextSend_ = 0.0;
    RewardGridCallbacks callbacks_;
    Port port_;
    std::optional<double> snapshotSince_, commandSince_;
    std::optional<online_inventory::Inventory> ownGrid_, peerGrid_;
    std::array<online_reward::Offer, 2> offers_{};
    std::array<std::optional<rm::RunSnapshot>, 2> selected_{};
    std::array<std::optional<online_run::GrantBatch>, 2> grants_{};
    std::array<std::optional<RewardGridPlan>, 2> plans_{};
    std::array<bool, 2> started_{}, confirmed_{}, unapplied_{};
    bool guestRefused_ = false;       // the host: the guest refused its command (nothing written)
    bool guestRefusedClean_ = false;  // the guest: it refused the command with nothing written
};
using RewardGridDelivery = BasicRewardGridDelivery<>;
} // namespace rmre5::online_stage
