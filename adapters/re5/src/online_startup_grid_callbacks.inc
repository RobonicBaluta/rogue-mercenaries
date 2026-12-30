// Included inside rmre5 after online_inventory_game.inc. File-scope includes
// required: online_stage_startup.h, online_starting_layout.h and
// online_start_items.h. These callbacks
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

// The record solo's start would leave in this player's hands here, with every gun's model in memory (the ONLINE CHECK card,
// online_check.inc); 0 until a new run's start has looked.
std::uint32_t g_onlineSoloStartGun = 0;

// The gun this player starts with in hand, as offline (online_start_items.h PlanStartingHands): made where the costume has none
// of it, then taken with the game's own change of weapon. The game swaps part way through the animation: wait for the equipped
// flag and the action to finish before planning any clears. A gun that cannot be made or taken never stops a start: the run
// then starts with the gun in hand.
struct OnlineStartingWeapon {
    bool testHydra = false;
    start_items::StartHands hands;
    bool kitPrepared = false;
    // The plan, made once (a perk's gun in the hands is no reason to plan again): the record the hands take, 0 they keep theirs.
    bool planned = false;
    std::uint32_t want = 0;
    bool made = false;        // this PC made it
    bool makeFailed = false;  // it could not be made: planned again without making one
    bool lateTold = false;
    int refusals = 0;
    std::uintptr_t owner = 0;
    ULONGLONG startedAt = 0;
    ULONGLONG lastRequest = 0;

    online_startup::Prepare Tick(std::uint64_t epoch, int generation, OnlineInventoryGuard guard, void* context) {
        using online_startup::Prepare;
        const auto now = GetTickCount64();
        if (!startedAt) startedAt = now;
        const auto player = OnlineStartupActor(false);
        if (!player || !guard || !guard(context, epoch, 1, generation, *player) ||
            !OnlineRemoteCachesDisjoint(*player) || (owner && owner != *player)) {
            // Every start comes here since 2026-12-20: what is not ready yet is waited for, as the grid's own read does.
            return owner || now - startedAt >= 6000 ? Prepare::Failed : Prepare::Pending;
        }
        if (!owner) owner = *player;
        OnlineInventoryLocalView view;
        const bool gridReadable = ReadOnlineInventoryLocal(owner, view);
        const auto action = engine::CurrentActionName(owner);
        const auto actionFlags = ReadOr<std::uint32_t>(owner + re5::off::kPlayerActionFlags, 0);
        const auto weapon = online_inventory::kMaxHydra.item;
        const bool changing = action == "cPlAction_pl_act_weapon_change" && !(actionFlags & re5::off::kActionDone);
        const bool late = now - startedAt >= (testHydra ? 12000 : 8000);
        if (late) {
            if (!std::exchange(lateTold, true))
                RM_LOGW("online startup: the starting gun's change deadline (%s %04X; grid=%d action=%s flags=%08X)",
                        testHydra ? "the test Hydra" : "wanted", static_cast<unsigned>(testHydra ? weapon : want), gridReadable ? 1 : 0,
                        action.c_str(), static_cast<unsigned>(actionFlags));
            // A settled grid starts with the gun in hand; one that cannot be read, or a change still playing, gets 6 s more.
            if (gridReadable && !changing && !testHydra) return Prepare::Ready;
            if (testHydra || now - startedAt >= 14000) return Prepare::Failed;
        }
        if (!gridReadable) return Prepare::Pending;
        if (changing) return Prepare::Pending;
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
        if (testHydra) {
            for (std::size_t i = 0; i < view.cells.size(); ++i) {
                if (view.cells[i].item != weapon) continue;
                if (cell >= 0) return Prepare::Failed;
                cell = static_cast<int>(i);
            }
        } else {
            if (!planned) {
                const bool room = std::any_of(view.cells.begin(), view.cells.end(), [](const auto& c) { return c.item == 0; });
                const auto heldNow = [&view] {
                    const auto cell = std::find_if(view.cells.begin(), view.cells.end(), [](const auto& c) { return c.equipped; });
                    return cell == view.cells.end() ? 0u : static_cast<unsigned>(cell->item);
                };
                if (!g_onlineSoloStartGun) {
                    const auto solo = start_items::PlanStartingHands(*g->content, hands, view.cells, [room](std::uint32_t) { return room; });
                    g_onlineSoloStartGun = solo.make ? solo.make : solo.cell >= 0 ? view.cells[static_cast<std::size_t>(solo.cell)].item : heldNow();
                }
                bool loading = false;
                const auto plan = start_items::PlanStartingHands(*g->content, hands, view.cells, [&](std::uint32_t record) {
                    if (!room || makeFailed) return false;
                    if (WeaponModelLoaded(record)) return true;
                    loading = loading || now - startedAt < 3000;  // its model may still come with the stage's load
                    return false;
                });
                if (loading) return Prepare::Pending;
                planned = true;
                want = plan.make ? plan.make : plan.cell >= 0 ? view.cells[static_cast<std::size_t>(plan.cell)].item : 0;
                const unsigned held = heldNow();
                if (want)
                    RM_LOGI("online startup: %04X takes the hands from %04X (%s%s)", static_cast<unsigned>(want), held, plan.why,
                            plan.make ? "; made here" : "");
                else
                    RM_LOGI("online startup: the run starts with the gun in hand, %04X", held);
            }
            if (!want) return Prepare::Ready;
            for (std::size_t i = 0; i < view.cells.size(); ++i)
                if (view.cells[i].item == want && (cell < 0 || view.cells[i].equipped)) cell = static_cast<int>(i);
            if (cell < 0) {
                if (!canSwitch) return Prepare::Pending;
                if (!guard(context, epoch, 1, generation, owner)) return Prepare::Failed;
                if (made || GiveItem("online start", want, 1) != 1) {
                    RM_LOGW("online startup: %04X could not be made for the hands", static_cast<unsigned>(want));
                    makeFailed = true;
                    planned = false;
                }
                made = true;
                return Prepare::Pending;  // read again: its cell takes the hands next
            }
        }
        if (cell < 0) {
            RM_LOGW("online startup: local starting weapon %04X missing", static_cast<unsigned>(weapon));
            return Prepare::Failed;
        }
        const auto target = view.cells[static_cast<std::size_t>(cell)].item;
        if (view.cells[static_cast<std::size_t>(cell)].equipped) {
            if (lastRequest) RM_LOGI("online startup: local weapon %04X equipped and weapon change finished", static_cast<unsigned>(target));
            return Prepare::Ready;
        }
        if (lastRequest && now - lastRequest < 1500) return Prepare::Pending;
        if (!canSwitch) return Prepare::Pending;
        if (!engine::Caps().actions || !guard(context, epoch, 1, generation, owner)) return Prepare::Failed;
        lastRequest = now;
        const bool switched = ChangeWeaponTo(owner, cell);
        RM_LOGI("online startup: local %04X switch requested for cell %d (%s)", static_cast<unsigned>(target), cell + 1, switched ? "started" : "refused");
        // A developer's test kit (adapter.json "online_test_hydra") never stops a run (2026-11-29: the Deck's switch to it was
        // refused 8 times and the arena never started): the run starts as it would without it.
        if (!switched && testHydra && ++refusals >= 3) {
            RM_LOGW("online startup: the test Hydra could not be taken in hand; the run starts without it");
            testHydra = false;
            startedAt = now;
            lastRequest = 0;
            refusals = 0;
        }
        return Prepare::Pending;
    }
};

// How many of an item a new cell takes, by the grid it is laid on (the reward flows' PlanRewardGrid): the start's own rule
// (online_start_items.h's LayoutCapacity) since the start's repair moved it there (N4 "repair", 2026-12-10).
std::uint16_t OnlineStartingItemCapacity(void* opaque, std::uint16_t item) {
    const auto* rules = static_cast<const OnlineStartingGridRules*>(opaque);
    if (!rules || !rules->view || !g || !g->content) return 0;
    start_items::LayoutRules layout{&*g->content, &OnlineStartItemFacts(), &rules->view->cells, &rules->view->maxima,
                                    rules->weapon, rules->ammo};
    return start_items::LayoutCapacity(&layout, item);
}
// How many of an item a record the game makes now takes (PlanRewardGrid's `fresh`): a new slot's size as NewSlotStackMax
// predicts it (the guest's build while OnlineGuestStacks plans its bag); a gun's, its magazine. A held stack's slot can be
// bigger, and a new cell planned at its size would be written in part (2026-12-22, new cells beside held stacks).
std::uint16_t OnlineNewRecordCapacity(void*, std::uint16_t item) {
    const auto make = MakeItemId(item);
    const auto record = ItemRecord(make);
    if (!record) return 0;
    const int size = IsWeaponRecord(record, make) ? NewGunRecordMagazine(make, ReadOr<std::int32_t>(record + 8, 0)) : NewSlotStackMax(make);
    return size >= 1 && size <= online_inventory::kMaxCount ? static_cast<std::uint16_t>(size) : 0;
}

// A seat's starting grid (online_start_items.h's PlanStartingSeat, which the tests run for every character and skin), its
// log lines written here. No grid: the seat cannot start so, and the plan says why.
start_items::SeatPlan PlanOnlineStartingSeat(online_run::HostSession& session, int seat, const online_inventory::Inventory& current,
                                             const std::optional<online_run::GrantBatch>& grants,
                                             const OnlineInventoryLocalView& provisionalView) {
    start_items::SeatPlan plan;
    if (!g || !g->content) {
        plan.why = "no content";
        plan.log = "seat " + std::to_string(seat) + "'s starting inventory refused: no content";
    } else {
        // Remote actor inventories can lag. The guest checks its own equipped slot
        // before applying the target and sends a readback before combat can start.
        std::function<bool(std::uint16_t)> heldHasRecord;
        if (seat == 0) {
            heldHasRecord = [](std::uint16_t item) {
                const auto owner = OnlineStartupActor(false);
                return owner && FindRecord(*owner, item) != 0;
            };
        }
        plan = start_items::PlanStartingSeat(*g->content, OnlineStartItemFacts(), session, seat, current, grants,
                                             provisionalView.cells, provisionalView.maxima, heldHasRecord);
    }
    for (const auto& line : plan.lines) RM_LOGI("online startup: %s", line.c_str());
    if (!plan.grid) RM_LOGW("online startup: %s", plan.log.c_str());
    return plan;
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
        int limit = record && IsWeaponRecord(record, make) ? NewGunRecordMagazine(make, ReadOr<std::int32_t>(record + 8, 0))
                                                           : NewSlotStackMax(make);
        view.maxima[i] = std::max<int>(cell.count, std::max(0, limit));
    }
    return view;
}

// Installs only the grid callbacks; selection/profile callbacks are supplied
// separately. Captured guard context and model must outlive the startup bridge.
void SetOnlineStartingGridCallbacks(online_startup::Callbacks& callbacks, std::uint64_t epoch,
                                    int generation, OnlineInventoryGuard guard, void* guardContext,
                                    start_items::StartHands hands) {
    g_onlineSoloStartGun = 0;
    if (!hands.runGun.empty() || !hands.buildGuns.empty() || g->settings.devOnlineTestHydra) {
        callbacks.prepareOwnInventory = [=, weapon = OnlineStartingWeapon{g->settings.devOnlineTestHydra, std::move(hands)}]() mutable {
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
        if (!ReadOnlineInventoryLocal(player, local)) {
            RM_LOGW("online startup: the host's grid could not be read while the starting inventories were planned");
            return std::nullopt;
        }
        // The start's repair (the Online: The Next Level workshop, N4 "repair", 2026-12-10): a grid that changed since it was
        // read is planned as it is now, and a seat whose start cannot be laid out starts with its own Mercenaries grid, said
        // in the log (and to the host's player), instead of the start stopping.
        if (local.cells != host) RM_LOGW("online start repair: the host's grid changed while the starts were planned; planned as it is now");
        const auto hostPlan = PlanOnlineStartingSeat(session, 0, local.cells, hostGrants, local);
        const auto guestPlan = [&] {
            const OnlineGuestStacks stacks(true, true);
            return PlanOnlineStartingSeat(session, 1, guest, guestGrants, ProvisionalOnlineGuestView(guest));
        }();
        if (!hostPlan.grid) {
            RM_LOGW("online start repair: seat 0 starts with its own Mercenaries grid (%s)", hostPlan.why.c_str());
            g->toasts.Push("Your starting kit could not be laid out (" + hostPlan.why + "): you start with your Mercenaries items.", 8.0);
        }
        if (!guestPlan.grid) RM_LOGW("online start repair: seat 1 starts with its own Mercenaries grid (%s)", guestPlan.why.c_str());
        const auto hostTarget = hostPlan.grid.value_or(local.cells);
        const auto guestTarget = guestPlan.grid.value_or(guest);
        // The host's own apply checks its plan, its clears and its slots' sizes again, and repairs a refusal there.
        OnlineInventoryRulesContext localRules{&local};
        const auto plan = online_inventory::PlanInventory(local.cells, hostTarget, true, true, OnlineInventoryLocalRule, &localRules);
        if (!plan.ok()) RM_LOGW("online startup: host inventory plan refused (code=%d); its apply repairs it", static_cast<int>(plan.error));
        {  // the start each seat gets, its stacks as big as a slot the game makes now (NewSlotStackMax)
            std::string cells[2];
            for (int s = 0; s < 2; ++s) {
                const auto& grid = s == 0 ? hostTarget : guestTarget;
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
        return online_startup::Targets{hostTarget, guestTarget};
    };
    callbacks.makeGuestTarget = [=](online_run::HostSession& session, int seat, const online_inventory::Inventory& guest,
                                     const std::optional<online_run::GrantBatch>& grants) -> std::optional<online_inventory::Inventory> {
        const auto player = engine::LocalPlayer();
        if (seat < 2 || seat >= session.Seats() || !guard || !player || !g || g->matchGeneration != generation ||
            !g->match.inMatch || !guard(guardContext, epoch, 1, generation, player) || !OnlineRemoteCachesDisjoint(player))
            return std::nullopt;
        const OnlineGuestStacks stacks(true, true);
        const auto plan = PlanOnlineStartingSeat(session, seat, guest, grants, ProvisionalOnlineGuestView(guest));
        if (!plan.grid) RM_LOGW("online start repair: seat %d keeps its Mercenaries grid (%s)", seat, plan.why.c_str());
        if (!guard(guardContext, epoch, 1, generation, player)) return std::nullopt;
        return plan.grid.value_or(guest);
    };
    callbacks.settleOwn = [=](const online_inventory::Inventory& held,
                              const online_inventory::Inventory& wanted) -> std::optional<online_inventory::Inventory> {
        const auto player = engine::LocalPlayer();
        if (!guard || !player || !guard(guardContext, epoch, 1, generation, player)) return std::nullopt;
        return SettleOnlineStartingBag(held, wanted);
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
