// Include inside rmre5 after online_inventory_game.inc and
// online_startup_grid_callbacks.inc; include online_stage_reward_inventory.h
// at file scope. The captured context must outlive RewardGridDelivery.
struct OnlineRewardGridGuardContext {
    std::uint64_t epoch = 0;
    int generation = 0;
    std::uint8_t local = 0xff;
    std::uint8_t peer = 0xff;
    bool host = false;
};

bool OnlineRewardGridGuard(void* opaque, std::uint64_t epoch, std::uint32_t revision,
                           int generation, std::uintptr_t player) {
    const auto* ctx = static_cast<const OnlineRewardGridGuardContext*>(opaque);
    if (!ctx || epoch != ctx->epoch || revision != 2 || generation != ctx->generation ||
        !g || g->disabled.load(std::memory_order_relaxed) || !g->match.inMatch ||
        g->matchGeneration != generation || !IsOnlineMercenaries() || !director::NativeSpawnsBlocked() ||
        !player || engine::LocalPlayer() != player || engine::HumanPlayerSlot(player) < 0 ||
        ReadOr<std::int32_t>(player + re5::off::kPlayerControl, -1) != 0 || !ReadMercTimer().recent ||
        !OnlineRemoteCachesDisjoint(player)) return false;
    const auto group = netprobe::CurrentGroup();
    const int peer = group.Pair() ? ctx->peer : online_roster::Destination(group, netprobe::CurrentPeer());
    const auto arena = netprobe::GetArenaExchangeStatus();
    return arena.armed && arena.localIsHost == ctx->host && arena.localSlot == ctx->local &&
        arena.peerSlot == peer && arena.localReady && arena.peerReady && arena.hasSnapshot &&
        !arena.snapshotStale && arena.snapshot.epoch == epoch && arena.snapshot.phase == netprobe::ArenaPhase::Cleared &&
        netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
}

// M11b B5: a weapon record the online run may hand out: a gun of the content (WeaponForItem), never an unknown one.
bool OnlineDeliverableRecord(std::uintptr_t record, std::uint32_t item) {
    return record && (!IsWeaponRecord(record, item) || WeaponForItem(item) != nullptr);
}

// A new record of the item may be made: none of it sits outside the nine cells (the knife's and the hands' cells, the game's
// own), where no plan reaches and the game's create could add to it. Its stacks in the grid are PlanRewardGrid's: it makes a
// cell only beside full ones, and PlanInventory and the apply's FindCreateMergeRisk check that with each slot's real size.
// Until 2026-12-22 any record of it refused, so a held herb or spray sent every next one to storage with cells free.
bool CanCreateOnlineRewardItem(void* opaque, std::uint16_t item) {
    const auto* rules = static_cast<const OnlineStartingGridRules*>(opaque);
    if (!rules || !rules->view) return false;
    const auto hidden = OnlineHiddenItems(*rules->view);
    return std::find(hidden.begin(), hidden.end(), item) == hidden.end();
}

auto OnlineItemAdditions(const online_inventory::Inventory& before, const online_inventory::Inventory& target)
    -> std::optional<std::vector<online_inventory::StartingItem>> {
    auto additions = online_stage::RewardAdditions(before, target);
    if (!additions) return std::nullopt;
    for (const auto& addition : *additions) {
        const auto item = MakeItemId(addition.item);
        const auto record = ItemRecord(item);
        if (!record || RecordItemId(addition.item) != addition.item || !OnlineDeliverableRecord(record, item))
            return std::nullopt;
    }
    return additions;
}

online_stage::RewardGridCallbacks MakeOnlineRewardGridCallbacks(OnlineRewardGridGuardContext* ctx) {
    online_stage::RewardGridCallbacks callbacks;
    callbacks.logFailure = [](const char* reason) { RM_LOGW("online reward: %s", reason); };
    callbacks.guestRefused = [] {  // M11b A2: the host puts them in this player's storage, or pays them when that is full
        RM_LOGW("online reward: this guest's reward items could not be placed (nothing written); to its storage (Naira when that is full), the results go on");
        g->toasts.Push("Your reward could not be placed: it goes to your storage, or is paid in Naira");
    };
    callbacks.readOwn = [ctx]() -> std::optional<online_inventory::Inventory> {
        const auto player = engine::LocalPlayer();
        if (!ctx || !OnlineRewardGridGuard(ctx, ctx->epoch, 2, ctx->generation, player)) return std::nullopt;
        OnlineInventoryLocalView view;
        if (!ReadOnlineInventoryLocal(player, view) ||
            !OnlineRewardGridGuard(ctx, ctx->epoch, 2, ctx->generation, player)) return std::nullopt;
        return view.cells;
    };
    callbacks.verifyEffects = [ctx](int seat, const online_reward::Offer& offer, const rm::RunSnapshot& selected,
                                    const std::optional<online_run::GrantBatch>& grants) {
        // Chosen; or chosen with the Signal Flare's crate's pick next (2026-12-22, card E: the core's NextPickOrShop offers it
        // at once, on the shop's screen online).
        // A Nightmare's pick of run-only perks next the same way (NIGHTMARE online, 2026-12-23).
        if (seat < 0 || seat >= netprobe::GroupSize() || (!selected.reward_chosen && !selected.crate_pick && !selected.nightmare_pick)) return false;
        // The stock run can queue an item from a perk or arena clear before
        // the reward is chosen. Those items use the same owner delivery as
        // the reward's own item and must stay in the pending batch until ACK.
        const bool itemReward = grants && std::any_of(grants->items.begin(), grants->items.end(),
            [](const rm::ItemGrant& item) { return item.source == "reward"; });
        if (grants && (!grants->revision || grants->items.empty())) return false;
        // A named gun: its base gun's item (2026-12-11). Logged once a seat an arena (this runs each poll).
        if (offer.kind == "named" && itemReward && ctx) {
            static std::uint64_t toldEpoch = 0;
            static unsigned told = 0;
            if (toldEpoch != ctx->epoch) {
                toldEpoch = ctx->epoch;
                told = 0;
            }
            if (!(told & (1u << seat))) {
                told |= 1u << seat;
                RM_LOGI("online reward: seat %d takes the named gun %s: its base gun goes to its grid, the host plays its traits",
                        seat, offer.id.c_str());
            }
        }
        return online_reward::EffectsMatch(offer.kind, itemReward);
    };
    callbacks.makePlan = [ctx](int seat, const online_inventory::Inventory& grid, const rm::RunSnapshot&,
                                 const std::optional<online_run::GrantBatch>& grants)
        -> online_stage::RewardPlanningResult {
        using online_stage::RewardOwnerApply;
        const auto player = engine::LocalPlayer();
        if (!ctx || !ctx->host || seat < 0 || seat >= netprobe::GroupSize() ||
            !OnlineRewardGridGuard(ctx, ctx->epoch, 2, ctx->generation, player)) {
            RM_LOGW("online reward: seat %d planning guard refused", seat);
            return {};
        }
        const OnlineGuestStacks stacks(seat != 0);  // the guest's slots hold what its own build makes them hold
        OnlineInventoryLocalView view;
        if (seat == 0) {
            if (!ReadOnlineInventoryLocal(player, view) || view.cells != grid)
                return {RewardOwnerApply::Pending, std::nullopt};
        } else view = ProvisionalOnlineGuestView(grid);
        std::vector<rm::ItemGrant> additions;
        if (grants) for (const auto& grant : grants->items) {
            if (grant.game_item <= 0 || grant.game_item > 0xffff ||
                grant.count <= 0) {
                RM_LOGW("online reward: seat %d has an invalid grant", seat);
                return {};
            }
            const std::uint32_t item = start_items::DeliveredRecord(grant.game_item);  // the grenade launcher's own record
            const auto make = MakeItemId(item);
            if (!item || !OnlineDeliverableRecord(ItemRecord(make), make)) {
                RM_LOGW("online reward: seat %d grant %u is unsupported", seat, static_cast<unsigned>(grant.game_item));
                return {};
            }
            additions.push_back(grant);
            additions.back().game_item = item;
        }
        OnlineStartingGridRules rules{&view, 0, 0};
        const auto plan = online_stage::PlanRewardGrid(grid, additions, OnlineStartingItemCapacity, &rules,
                                                        CanCreateOnlineRewardItem, OnlineNewRecordCapacity);
        if (!plan) {
            RM_LOGW("online reward: seat %d inventory plan was refused", seat);
            return {};
        }
        return {RewardOwnerApply::Applied, plan};
    };
    callbacks.applyOwn = [ctx](const online_inventory::Inventory& target, const online_inventory::Inventory& before,
                               std::uint32_t revision) {
        using online_stage::RewardOwnerApply;
        if (!ctx || revision != 2 || !OnlineItemAdditions(before, target)) return RewardOwnerApply::Refused;
        // Reward grants only add unequipped non-weapon items. The game can
        // retain an unfinished action during results, even for a no-op grant.
        // The live inventory read and exact preflight below protect its records.
        const auto applied = ApplyOnlineInventoryCommand(target, ctx->epoch, revision, ctx->generation,
                                                         true, OnlineRewardGridGuard, ctx, &before);
        if (applied.status == OnlineInventoryApplyStatus::ChangedBeforeApply) return RewardOwnerApply::Pending;
        if (applied.status != OnlineInventoryApplyStatus::Applied &&
            applied.status != OnlineInventoryApplyStatus::AlreadyApplied)
            RM_LOGW("online reward: local inventory revision %u refused: %s", revision, applied.reason);
        if (applied.status == OnlineInventoryApplyStatus::PartialOrInterrupted) return RewardOwnerApply::Partial;
        return applied.status == OnlineInventoryApplyStatus::Applied ||
               applied.status == OnlineInventoryApplyStatus::AlreadyApplied ? RewardOwnerApply::Applied : RewardOwnerApply::Refused;
    };
    callbacks.applyGuest = [ctx](const online_inventory::Inventory& original,
                                 const online_inventory::Inventory& proposed, std::uint32_t revision) {
        using online_stage::RewardOwnerApply;
        const auto player = engine::LocalPlayer();
        if (!ctx || ctx->host || revision != 2 ||
            !OnlineRewardGridGuard(ctx, ctx->epoch, revision, ctx->generation, player)) {
            RM_LOGW("online reward: guest inventory guard refused revision %u", revision);
            return RewardOwnerApply::Refused;
        }
        const auto additions = OnlineItemAdditions(original, proposed);
        if (!additions) {
            RM_LOGW("online reward: guest command revision %u was not an additive item grant", revision);
            return RewardOwnerApply::Refused;
        }
        OnlineInventoryLocalView current;
        if (!ReadOnlineInventoryLocal(player, current)) return RewardOwnerApply::Pending;
        if (!OnlineRewardGridGuard(ctx, ctx->epoch, revision, ctx->generation, player)) return RewardOwnerApply::Refused;
        OnlineStartingGridRules rules{&current, 0, 0};
        std::vector<rm::ItemGrant> requested;
        for (const auto& item : *additions) requested.push_back({item.item, item.count, "reward"});
        const auto rebased = online_stage::PlanRewardGrid(current.cells, requested, OnlineStartingItemCapacity,
                                                          &rules, CanCreateOnlineRewardItem, OnlineNewRecordCapacity);
        if (!rebased || std::any_of(rebased->overflowCounts.begin(), rebased->overflowCounts.end(),
                                    [](int count) { return count != 0; })) {
            RM_LOGW("online reward: guest additions do not fit or are ambiguous at revision %u", revision);
            return RewardOwnerApply::Refused;
        }
        const bool changed = current.cells != original;
        const auto applied = ApplyOnlineInventoryCommand(rebased->target, ctx->epoch, revision, ctx->generation,
                                                         true, OnlineRewardGridGuard, ctx, &current.cells);
        if (applied.status == OnlineInventoryApplyStatus::Applied ||
            applied.status == OnlineInventoryApplyStatus::AlreadyApplied) {
            RM_LOGI("online reward: guest inventory revision %u applied and read back%s", revision,
                    changed ? " after preserving newer changes" : "");
            return RewardOwnerApply::Applied;
        }
        if (applied.status == OnlineInventoryApplyStatus::ChangedBeforeApply)
            return RewardOwnerApply::Pending; // no journal entry or write yet
        RM_LOGW("online reward: guest inventory revision %u refused: %s", revision, applied.reason);
        // Partial/journaled attempts are never retried. M11b A2: a write that began and stopped is the arena's end; one
        // refused before any change is paid as Naira.
        return applied.status == OnlineInventoryApplyStatus::PartialOrInterrupted ? RewardOwnerApply::Partial
                                                                                   : RewardOwnerApply::Refused;
    };
    return callbacks;
}
