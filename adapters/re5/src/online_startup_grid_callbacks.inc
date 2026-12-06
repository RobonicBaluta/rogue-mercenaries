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
        (reserve > shellRoom && NewSlotStackMax(kHydraShells) < reserve - shellRoom)) return false;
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
    if (!record) return 0;
    if (IsWeaponRecord(record, make)) {
        // A supply perk's gun (2026-11-29): a new record with its full magazine, not held, so no weapon switch.
        const int magazine = WeaponForItem(item) ? ReadOr<std::int32_t>(record + 8, 0) : 0;
        return magazine >= 1 && magazine <= online_inventory::kMaxCount ? static_cast<std::uint16_t>(magazine) : 0;
    }
    OnlineInventoryRulesContext ctx{rules->view};
    const auto rule = OnlineInventoryLocalRule(&ctx, item);
    return rule && rule->allowed ? rule->maxCount : 0;
}

std::optional<online_inventory::Inventory> PlanOnlineStartingSeat(
    online_run::HostSession& session, int seat, const online_inventory::Inventory& current,
    const std::optional<online_run::GrantBatch>& grants, const OnlineInventoryLocalView& provisionalView) {
    // Every refusal says why (2026-11-29: a supply perk's gun refused the Deck's start without a word).
    const auto refuse = [seat](const char* why, unsigned item = 0) -> std::optional<online_inventory::Inventory> {
        if (item) RM_LOGW("online startup: seat %d's starting inventory refused: %s (%04X)", seat, why, item);
        else RM_LOGW("online startup: seat %d's starting inventory refused: %s", seat, why);
        return std::nullopt;
    };
    if (!g || !g->content) return refuse("no content");
    if (!online_inventory::ValidateInventoryShape(current)) return refuse("its grid is not a valid shape");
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
        if (!owner || !FindRecord(*owner, held->item)) return refuse("the host's gun in hand has no record", held->item);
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
    // The run's other guns: a supply perk's (Hand Cannon's M500, Chris's Ithaca, ...) comes among its item grants and is
    // made a fresh gun below, as offline. Any other one (a perk that changed the starting gun itself) needs the
    // unverified equip/swap path: refused, and said.
    for (const auto& item : snapshot->weapons) {
        if (item.base_id == loadout->weapon_id) continue;
        const rm::WeaponBaseDef* def = g->content->FindWeapon(item.base_id);
        const bool granted = def && def->game_item >= 0 && grants &&
                             std::any_of(grants->items.begin(), grants->items.end(),
                                         [def](const auto& grant) { return grant.game_item == def->game_item; });
        if (!granted) {
            RM_LOGW("online startup: seat %d's starting inventory refused: the run holds %s besides its starting gun %s",
                    seat, item.base_id.c_str(), loadout->weapon_id.c_str());
            return std::nullopt;
        }
    }
    std::vector<online_inventory::StartingItem> additions;
    const char* addWhy = nullptr;
    unsigned addItem = 0;
    const auto fail = [&](const char* reason) {
        addWhy = reason;
        return false;
    };
    auto add = [&](std::int64_t item, int count) {
        addItem = static_cast<unsigned>(item);
        if (item < 0 || item > 0xFFFF || count <= 0 || count > online_inventory::kMaxCount) return fail("a starting item's count is out of range");
        const auto raw = static_cast<std::uint32_t>(item);
        const auto make = MakeItemId(raw);
        const auto table = ItemRecord(make);
        if (RecordItemId(raw) != raw || !table) return fail("a starting item the game has no record for");
        if (IsWeaponRecord(table, make)) {
            // A supply perk's gun: one fresh gun with a full magazine (the grant's count is the number of guns: one).
            const int magazine = WeaponForItem(raw) ? ReadOr<std::int32_t>(table + 8, 0) : 0;
            if (magazine < 1 || magazine > online_inventory::kMaxCount) return fail("a starting gun the mod does not know");
            additions.push_back({static_cast<std::uint16_t>(raw), static_cast<std::uint16_t>(magazine), true});
            RM_LOGI("online startup: seat %d starts with %04X too (a fresh gun, %d rounds)", seat, raw, magazine);
        } else {
            additions.push_back({static_cast<std::uint16_t>(raw), static_cast<std::uint16_t>(count)});
        }
        if (additions.size() > online_inventory::kCells) return fail("more starting items than cells");
        return true;
    };
    for (const auto& item : loadout->items) {
        if (item.game_item >= 0 && !add(item.game_item, item.count)) return refuse(addWhy, addItem);
    }
    if (grants) {
        if (!grants->revision) return refuse("its item grants have no revision");
        for (const auto& item : grants->items) if (!add(item.game_item, item.count)) return refuse(addWhy, addItem);
    }
    OnlineStartingGridRules rules{&provisionalView, held->item, ammo};
    const char* why = nullptr;
    std::uint16_t whyItem = 0;
    auto layout = online_inventory::MakeStartingLayout(current, additions, KeepOnlineStartingItem,
                                                      OnlineStartingItemCapacity, &rules, &why, &whyItem);
    if (!layout) return refuse(why ? why : "no layout", whyItem);
    return layout;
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
        int limit = record && IsWeaponRecord(record, make) ? ReadOr<std::int32_t>(record + 8, 0) : NewSlotStackMax(make);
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
            !guard(guardContext, epoch, 1, generation, player) || !OnlineRemoteCachesDisjoint(player)) {
            RM_LOGW("online startup: the starting inventories wait: the host's player or session is not ready");
            return std::nullopt;
        }
        OnlineInventoryLocalView local;
        if (!ReadOnlineInventoryLocal(player, local) || local.cells != host) {
            RM_LOGW("online startup: the host's grid changed while the starting inventories were planned");
            return std::nullopt;
        }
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
        {  // the start each seat gets, its stacks as big as a slot the game makes now (NewSlotStackMax)
            std::string cells[2];
            for (int s = 0; s < 2; ++s) {
                const auto& grid = s == 0 ? *hostTarget : *guestTarget;
                for (std::size_t i = 0; i < grid.size(); ++i) {
                    if (!grid[i].item) continue;
                    char one[24];
                    std::snprintf(one, sizeof(one), " C%u:%04Xx%u", static_cast<unsigned>(i), static_cast<unsigned>(grid[i].item),
                                  static_cast<unsigned>(grid[i].count));
                    cells[s] += one;
                }
            }
            RM_LOGI("online startup: the starts: seat 0%s; seat 1%s", cells[0].c_str(), cells[1].c_str());
        }
        if (!guard(guardContext, epoch, 1, generation, player)) return std::nullopt;
        for (std::size_t i = 0; i < plan.count; ++i) {
            const auto& op = plan.operations[i];
            if (op.kind == online_inventory::OperationKind::Clear && !engine::Caps().slotClear) {
                RM_LOGW("online startup: host inventory plan refused: the native clear is unavailable");
                return std::nullopt;
            }
            if (op.kind == online_inventory::OperationKind::Update &&
                (local.maxima[op.cell] < 0 || op.desired.count > local.maxima[op.cell])) {
                RM_LOGW("online startup: host inventory plan refused: cell %u's %04X x%u is over its size %d",
                        static_cast<unsigned>(op.cell), static_cast<unsigned>(op.desired.item), static_cast<unsigned>(op.desired.count),
                        local.maxima[op.cell]);
                return std::nullopt;
            }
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
