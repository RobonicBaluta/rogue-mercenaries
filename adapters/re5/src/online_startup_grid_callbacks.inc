// Included inside rmre5 after online_inventory_game.inc. File-scope includes
// required: online_stage_startup.h and online_starting_layout.h. These callbacks
// are deliberately inert until a coordinator installs and invokes them. The
// guard must validate the fresh epoch, actual peer/role, match generation,
// settled local inventory, and owner before any callback succeeds.

struct OnlineStartingGridRules {
    const OnlineInventoryLocalView* view = nullptr;
    std::uint16_t weapon = 0;
    std::uint16_t ammo = 0;
};

bool ChangeWeaponTo(std::uintptr_t player, int cell);

// Only the opted-in machine can create its test weapon. The shared startup
// protocol subsequently verifies the equipped grid and both owners' readbacks.
bool PrepareOnlineTestHydra(std::uintptr_t owner, OnlineInventoryLocalView& view, std::uint64_t epoch,
                          int generation, OnlineInventoryGuard guard, void* context) {
    using namespace online_inventory;
    const auto valid = [&] { return guard(context, epoch, 1, generation, owner) && OnlineRemoteCachesDisjoint(owner); };
    if (!engine::Caps().weaponLevels || !valid() || !resources::WeaponLoaded(kMaxHydra.item)) return false;
    const int reserve = MissingHydraReserve(view.cells);
    int freeCells = 0, shellRoom = 0;
    for (std::size_t i = 0; i < view.cells.size(); ++i) {
        const auto& c = view.cells[i];
        if (!c.item) ++freeCells;
        if (c.item == kHydraShells) shellRoom += std::max(0, view.maxima[i] - c.count);
    }
    const bool hasGun = FindRecord(owner, kMaxHydra.item) != 0;
    if (freeCells < (hasGun ? 0 : 1) + (reserve > shellRoom ? 1 : 0) ||
        (reserve > shellRoom && ItemStackMax(kHydraShells) < reserve - shellRoom)) return false;
    if (!hasGun && (!valid() || GiveItem("online test Hydra", kMaxHydra.item, 1) != 1)) return false;
    if (!valid() || !ReadOnlineInventoryLocal(owner, view)) return false;
    const auto gun = std::find_if(view.cells.begin(), view.cells.end(), [](const Cell& c) { return c.item == kMaxHydra.item; });
    if (gun == view.cells.end()) return false;
    const auto index = static_cast<std::size_t>(gun - view.cells.begin());
    const auto record = view.records[index];
    const WeaponLevels levels{kMaxHydra.levels0, kMaxHydra.levels1};
    const WeaponLevels previousLevels{gun->levels0, gun->levels1};
    static_assert(re5::off::kSlotCount + sizeof(std::int32_t) == re5::off::kSlotMax);
    using Magazine = std::array<std::int32_t, 2>; // current and maximum rounds
    const Magazine full{kMaxHydra.count, kMaxHydra.count};
    const auto sameGun = [&] { return valid() && FindRecord(owner, kMaxHydra.item) == record; };
    if (!sameGun() || !SafeStore(record + re5::off::kSlotUpgrades, levels)) return false;
    if (!sameGun() || !SafeStore(record + re5::off::kSlotCount, full)) {
        if (sameGun()) SafeStore(record + re5::off::kSlotUpgrades, previousLevels);
        return false;
    }
    if (reserve && (!valid() || GiveItem("online test Hydra shells", kHydraShells, reserve) != reserve)) return false;
    if (!valid() || !ReadOnlineInventoryLocal(owner, view) || view.records[index] != record) return false;
    auto expected = kMaxHydra;
    expected.equipped = view.cells[index].equipped;
    return view.cells[index] == expected && view.maxima[index] == full[1] && !MissingHydraReserve(view.cells);
}

// The game swaps part way through the animation. Wait for the equipped
// flag and the action to finish before planning any clears.
struct OnlineStartingWeapon {
    bool testHydra = false;
    bool sidearm = false;  // the run starts with the M92F in hand (else with whatever the hands hold)
    bool kitPrepared = false;
    int refusals = 0;
    std::uintptr_t owner = 0;
    ULONGLONG startedAt = 0;
    ULONGLONG lastRequest = 0;

    online_startup::Prepare Tick(std::uint64_t epoch, int generation, OnlineInventoryGuard guard, void* context) {
        using online_startup::Prepare;
        const auto now = GetTickCount64();
        const auto player = OnlineStartupActor(false);
        if (!player || !guard || !guard(context, epoch, 1, generation, *player) ||
            !OnlineRemoteCachesDisjoint(*player) || (owner && owner != *player)) return Prepare::Failed;
        if (!owner) {
            owner = *player;
            startedAt = now;
        }
        OnlineInventoryLocalView view;
        const bool gridReadable = ReadOnlineInventoryLocal(owner, view);
        const auto action = engine::CurrentActionName(owner);
        const auto actionFlags = ReadOr<std::uint32_t>(owner + re5::off::kPlayerActionFlags, 0);
        const auto weapon = testHydra ? online_inventory::kMaxHydra.item : re5::addr::kItemM92F;
        if (now - startedAt >= (testHydra ? 12000 : 6000)) {
            RM_LOGW("online startup: weapon %04X change deadline (grid=%d action=%s flags=%08X)",
                    static_cast<unsigned>(weapon), gridReadable ? 1 : 0, action.c_str(), static_cast<unsigned>(actionFlags));
            return Prepare::Failed;
        }
        if (!gridReadable) return Prepare::Pending;
        if (action == "cPlAction_pl_act_weapon_change" && !(actionFlags & re5::off::kActionDone)) return Prepare::Pending;
        const bool canSwitch = action == "cPlAction_pl_act_wait" || action == "cPlAction_pl_act_relax" ||
                               action == "cPlAction_pl_act_walk" || action == "cPlAction_pl_act_run";
        if (testHydra && !kitPrepared) {
            if (!canSwitch || !resources::WeaponLoaded(online_inventory::kMaxHydra.item)) return Prepare::Pending;
            if (!PrepareOnlineTestHydra(owner, view, epoch, generation, guard, context)) {
                RM_LOGW("online startup: local test Hydra or reserve shells could not be verified");
                return Prepare::Failed;
            }
            kitPrepared = true;
            RM_LOGI("online startup: local maxed test Hydra prepared, 10 loaded and reserve shells verified");
        }
        int cell = -1;
        for (std::size_t i = 0; i < view.cells.size(); ++i) {
            if (view.cells[i].item != weapon) continue;
            if (cell >= 0) return Prepare::Failed;
            cell = static_cast<int>(i);
        }
        if (cell < 0) {
            RM_LOGW("online startup: local starting weapon %04X missing", static_cast<unsigned>(weapon));
            return Prepare::Failed;
        }
        if (view.cells[static_cast<std::size_t>(cell)].equipped) {
            if (lastRequest) RM_LOGI("online startup: local weapon %04X equipped and weapon change finished", static_cast<unsigned>(weapon));
            return Prepare::Ready;
        }
        if (lastRequest && now - lastRequest < 1500) return Prepare::Pending;
        if (!canSwitch) return Prepare::Pending;
        if (!engine::Caps().actions || !guard(context, epoch, 1, generation, owner)) return Prepare::Failed;
        lastRequest = now;
        const bool switched = ChangeWeaponTo(owner, cell);
        RM_LOGI("online startup: local %04X switch requested for cell %d (%s)", static_cast<unsigned>(weapon), cell + 1, switched ? "started" : "refused");
        // A developer's test kit (adapter.json "online_test_hydra") never stops a run (2026-11-29: the Deck's switch to it was
        // refused 8 times and the arena never started): the run starts as it would without it.
        if (!switched && testHydra && ++refusals >= 3) {
            RM_LOGW("online startup: the test Hydra could not be taken in hand; the run starts with %s", sidearm ? "the M92F" : "the gun in hand");
            testHydra = false;
            startedAt = now;
            lastRequest = 0;
            refusals = 0;
            if (!sidearm) return Prepare::Ready;
        }
        return Prepare::Pending;
    }
};

bool KeepOnlineStartingItem(void* opaque, const online_inventory::Cell& cell) {
    const auto* rules = static_cast<const OnlineStartingGridRules*>(opaque);
    return rules && KeepStartingInventoryItem(cell.item, cell.equipped, rules->weapon, rules->ammo);
}

std::uint16_t OnlineStartingItemCapacity(void* opaque, std::uint16_t item) {
    const auto* rules = static_cast<const OnlineStartingGridRules*>(opaque);
    if (!rules || !rules->view || !item || RecordItemId(item) != item) return 0;
    const auto make = MakeItemId(item);
    const auto record = ItemRecord(make);
    if (!record || IsWeaponRecord(record, make)) return 0; // extra starting guns require a verified weapon switch
    OnlineInventoryRulesContext ctx{rules->view};
    const auto rule = OnlineInventoryLocalRule(&ctx, item);
    return rule && rule->allowed ? rule->maxCount : 0;
}

std::optional<online_inventory::Inventory> PlanOnlineStartingSeat(
    online_run::HostSession& session, int seat, const online_inventory::Inventory& current,
    const std::optional<online_run::GrantBatch>& grants, const OnlineInventoryLocalView& provisionalView) {
    if (!g || !g->content || !online_inventory::ValidateInventoryShape(current)) return std::nullopt;
    const auto held = std::find_if(current.begin(), current.end(), [](const auto& cell) { return cell.equipped; });
    const auto* weapon = held == current.end() ? nullptr : WeaponForItem(held->item);
    if (!weapon) {
        RM_LOGW("online startup: seat %d has no supported starting weapon in hand", seat);
        return std::nullopt;
    }
    // Remote actor inventories can lag. The guest checks its own equipped slot
    // before applying the target and sends a readback before combat can start.
    if (seat == 0) {
        const auto owner = OnlineStartupActor(false);
        if (!owner || !FindRecord(*owner, held->item)) return std::nullopt;
    }
    const auto chosen = session.SetObservedStartingWeapon(seat, weapon->id);
    if (!chosen.ok()) {
        RM_LOGW("online startup: seat %d could not adopt %s (%s)", seat, weapon->id.c_str(), chosen.message.c_str());
        return std::nullopt;
    }
    const auto loadout = session.LoadoutForSeat(seat);
    const auto snapshot = session.SnapshotForSeat(seat, 0.0);
    if (!loadout || !snapshot || loadout->weapon_id != weapon->id) {
        RM_LOGW("online startup: seat %d needs a starting weapon replacement", seat);
        return std::nullopt;
    }
    const auto ammo = static_cast<std::uint16_t>(AmmoItemFor(weapon->category));
    // A perk that changes the actual starting gun requires the separately
    // unverified equip/swap path; never silently omit it.
    for (const auto& item : snapshot->weapons) if (item.base_id != loadout->weapon_id) return std::nullopt;
    std::vector<online_inventory::StartingItem> additions;
    auto add = [&](std::int64_t item, int count) {
        if (item < 0 || item > 0xFFFF || count <= 0 || count > online_inventory::kMaxCount) return false;
        const auto raw = static_cast<std::uint32_t>(item);
        if (RecordItemId(raw) != raw || !ItemRecord(raw) || IsWeaponRecord(ItemRecord(raw), raw)) return false;
        additions.push_back({static_cast<std::uint16_t>(raw), static_cast<std::uint16_t>(count)});
        return additions.size() <= online_inventory::kCells;
    };
    for (const auto& item : loadout->items) {
        if (item.game_item >= 0 && !add(item.game_item, item.count)) return std::nullopt;
    }
    if (grants) {
        if (!grants->revision) return std::nullopt;
        for (const auto& item : grants->items) if (!add(item.game_item, item.count)) return std::nullopt;
    }
    OnlineStartingGridRules rules{&provisionalView, held->item, ammo};
    return online_inventory::MakeStartingLayout(current, additions, KeepOnlineStartingItem,
                                               OnlineStartingItemCapacity, &rules);
}

// Models guest max stack sizes only as a preliminary proposal using the host's
// loaded item table. This is NOT proof of guest readiness: its own local apply
// must preflight all slots, capacities, model availability and read back before
// the host accepts the inventory ACK. Either device can reject after the host's
// disposable match inventory changed; no cross-device atomicity is claimed.
OnlineInventoryLocalView ProvisionalOnlineGuestView(const online_inventory::Inventory& grid) {
    OnlineInventoryLocalView view;
    view.cells = grid;
    for (std::size_t i = 0; i < grid.size(); ++i) {
        const auto& cell = grid[i];
        if (!cell.item) continue;
        const auto make = MakeItemId(cell.item);
        const auto record = ItemRecord(make);
        int limit = record && IsWeaponRecord(record, make) ? ReadOr<std::int32_t>(record + 8, 0) : ItemStackMax(make);
        view.maxima[i] = std::max<int>(cell.count, std::max(0, limit));
    }
    return view;
}

// Installs only the grid callbacks; selection/profile callbacks are supplied
// separately. Captured guard context and model must outlive the startup bridge.
void SetOnlineStartingGridCallbacks(online_startup::Callbacks& callbacks, std::uint64_t epoch,
                                    int generation, OnlineInventoryGuard guard, void* guardContext,
                                    bool prepareSidearm) {
    if (prepareSidearm || g->settings.devOnlineTestHydra) {
        callbacks.prepareOwnInventory = [=, weapon = OnlineStartingWeapon{g->settings.devOnlineTestHydra, prepareSidearm}]() mutable {
            return weapon.Tick(epoch, generation, guard, guardContext);
        };
    }
    callbacks.readOwnGrid = [=]() -> std::optional<online_inventory::Inventory> {
        const auto player = engine::LocalPlayer();
        if (!guard || !player || !g || g->matchGeneration != generation || !g->match.inMatch ||
            !ReadMercTimer().recent || !guard(guardContext, epoch, 1, generation, player) ||
            engine::HumanPlayerSlot(player) < 0 || !OnlineRemoteCachesDisjoint(player)) return std::nullopt;
        OnlineInventoryLocalView view;
        if (!ReadOnlineInventoryLocal(player, view) || !guard(guardContext, epoch, 1, generation, player)) return std::nullopt;
        return view.cells;
    };
    callbacks.makeTargets = [=](online_run::HostSession& session, const online_inventory::Inventory& host,
                                 const online_inventory::Inventory& guest,
                                 const std::optional<online_run::GrantBatch>& hostGrants,
                                 const std::optional<online_run::GrantBatch>& guestGrants) -> std::optional<online_startup::Targets> {
        const auto player = engine::LocalPlayer();
        if (!guard || !player || !g || g->matchGeneration != generation || !g->match.inMatch ||
            !guard(guardContext, epoch, 1, generation, player) || !OnlineRemoteCachesDisjoint(player)) return std::nullopt;
        OnlineInventoryLocalView local;
        if (!ReadOnlineInventoryLocal(player, local) || local.cells != host) return std::nullopt;
        const auto provisionalGuest = ProvisionalOnlineGuestView(guest);
        const auto hostTarget = PlanOnlineStartingSeat(session, 0, host, hostGrants, local);
        const auto guestTarget = PlanOnlineStartingSeat(session, 1, guest, guestGrants, provisionalGuest);
        if (!hostTarget || !guestTarget) return std::nullopt;
        OnlineInventoryRulesContext localRules{&local};
        const auto plan = online_inventory::PlanInventory(local.cells, *hostTarget, true, true, OnlineInventoryLocalRule, &localRules);
        if (!plan.ok()) {
            RM_LOGW("online startup: host inventory plan refused (code=%d)", static_cast<int>(plan.error));
            return std::nullopt;
        }
        if (!guard(guardContext, epoch, 1, generation, player)) return std::nullopt;
        for (std::size_t i = 0; i < plan.count; ++i) {
            const auto& op = plan.operations[i];
            if (op.kind == online_inventory::OperationKind::Clear && !engine::Caps().slotClear) return std::nullopt;
            if (op.kind == online_inventory::OperationKind::Update &&
                (local.maxima[op.cell] < 0 || op.desired.count > local.maxima[op.cell])) return std::nullopt;
        }
        return online_startup::Targets{*hostTarget, *guestTarget};
    };
    callbacks.applyOwn = [=](const online_inventory::Inventory& target, std::uint64_t incomingEpoch,
                              std::uint32_t revision) {
        if (incomingEpoch != epoch || !revision) return online_startup::Apply::Refused;
        const auto result = ApplyOnlineInventoryCommand(target, epoch, revision, generation, true, guard, guardContext);
        RM_LOGI("online startup: local inventory revision %u: %s", revision, result.reason);
        switch (result.status) {
            case OnlineInventoryApplyStatus::Applied: return online_startup::Apply::Applied;
            case OnlineInventoryApplyStatus::AlreadyApplied: return online_startup::Apply::AlreadyApplied;
            case OnlineInventoryApplyStatus::PartialOrInterrupted: return online_startup::Apply::Partial;
            default: return online_startup::Apply::Refused;
        }
    };
}
