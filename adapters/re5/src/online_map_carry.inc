// This snapshot is captured on this device before accepting the replay. It
// contains no engine pointers and is never populated from a network packet.
struct OnlineMapGear {
    online_inventory::Inventory cells{};
    std::array<int, online_inventory::kCells> maxima{};
    int hp = 0;
    int hpMax = 0;  // the maximum `hp` was of (online_survivors.h RestoredHp)
    bool fallen = false;
    bool layoutApplied = false;
    int equipped = -1;
    bool switchRequested = false;
    std::vector<online_restock::Put> back;  // the run's one-use guns put back in it for the next arena (Restock)
    double backWaits = -1.0;                // since when one's model is not loaded yet
    // The next arena on the same map (OnlineSameMapRestock): the player stands in it with their bag, so their health and
    // what they hold (the knife) stay as they are.
    bool sameMap = false;

    // The rocket launcher's one rocket for the next arena (online_restock.h), once the bag is captured. `tell`: each one's log
    // line (none for a fight's part kept every few seconds, KeepOnlineFight).
    void Restock(const std::vector<std::uint16_t>& guns, bool tell = true) {
        back = online_restock::Restock(cells, maxima, guns, [](std::uint16_t item) {
            const auto record = ItemRecord(MakeItemId(item));
            return record ? std::max(1, ReadOr<std::int32_t>(record + 8, 1)) : 0;  // as GiveItem makes one
        });
        for (const auto& p : back) {
            if (!tell) break;
            RM_LOGI("online restock: %04X %s", p.item, p.cell < 0 ? "has no free cell for the next arena" :
                    p.reloaded ? "was carried empty: loaded for the next arena" : ("back for the next arena, cell " + std::to_string(p.cell + 1)).c_str());
        }
    }
    void TellRestock() {
        for (const auto& p : back)
            g->toasts.Push(GridItemName(p.item) + (p.cell < 0 ? ": no room for it this arena" : p.reloaded ? " is loaded for this arena" : " is back for this arena"));
        back.clear();
    }
    // One of them whose model this match has not loaded in 8 s stays out: never a start that waits for it.
    bool DropUnloadedRestock(int cell) {
        const auto it = std::find_if(back.begin(), back.end(), [&](const auto& p) { return p.cell == cell && !p.reloaded; });
        if (it == back.end()) return false;
        const double now = Now();
        if (backWaits < 0.0) backWaits = now;
        if (now - backWaits < 8.0) return false;
        RM_LOGW("online restock: %04X's model is not loaded in this match: the arena starts without it", it->item);
        g->toasts.Push(GridItemName(it->item) + ": not back this arena");
        cells[static_cast<std::size_t>(cell)] = {};
        maxima[static_cast<std::size_t>(cell)] = 0;
        back.erase(it);
        return true;
    }

    bool Capture(std::uintptr_t owner, bool needsRevive, const char** why = nullptr) {
        OnlineInventoryLocalView before;
        const auto health = engine::ReadHp(owner);
        const char* reason = !health || health->max <= 0 ? "no health to read" : (!needsRevive && health->hp <= 0) ? "this player is down"
            : !OnlineRemoteCachesDisjoint(owner) ? "the other player's gun cache points into this inventory"
            : !ReadOnlineInventoryLocal(owner, before) ? "the inventory could not be read (a gun changing hands, a record out of the grid)"
            : nullptr;
        if (reason) {
            if (why) *why = reason;
            return false;
        }
        fallen = needsRevive;
        cells = before.cells;
        maxima = before.maxima;
        hp = health->hp;
        hpMax = health->max;
        for (int i = 0; i < kGridCells; ++i) if (cells[i].equipped) equipped = i;
        // The knife or bare hands held: the next map starts with the grid's first gun in hand (Restore switches to it), so
        // the player is not left with the knife.
        for (int i = 0; i < kGridCells && equipped < 0 && !sameMap; ++i) {
            const auto item = cells[i].item;
            if ((item >> 8) == 1 && !IsKnifeItem(item) && !online_inventory::ShopConsumable(item)) {
                cells[i].equipped = true;
                equipped = i;
            }
        }
        return true;
    }

    online_startup::Prepare Restore(OnlineExperimentalStartup& startup) {
        using online_startup::Prepare;
        const auto player = startup.owner;
        const auto valid = [&] {
            return OnlineExperimentalStartup::Guard(&startup, startup.epoch, 1, startup.generation, player) &&
                   OnlineRemoteCachesDisjoint(player);
        };
        if (!valid()) return Prepare::Failed;
        if (!layoutApplied) {
            OnlineInventoryLocalView before;
            if (!engine::Caps().inventory || !engine::Caps().slotClear) return Prepare::Failed;
            if (!ReadOnlineInventoryLocal(player, before)) return Prepare::Pending;
            if (before.cells != cells || before.maxima != maxima) {
                rm::GridLayout layout{};
                std::vector<rm::GridRecord> records;
                for (int i = 0; i < kGridCells; ++i) {
                    if (before.records[i]) records.push_back({i, before.cells[i].item, i, before.cells[i].count, before.cells[i].equipped});
                    if (!cells[i].item) continue;
                    const auto make = MakeItemId(cells[i].item);
                    const auto table = ItemRecord(make);
                    if (!table || maxima[i] < -1 || (maxima[i] >= 0 && cells[i].count > maxima[i])) return Prepare::Failed;
                    layout[i] = {cells[i].item, cells[i].count, IsWeaponRecord(table, make)};
                }
                const auto plan = rm::PlanGrid(records, layout);
                if (!plan.surplus.empty()) return Prepare::Failed;
                for (const auto& [cell, wanted] : plan.create) {
                    if (!wanted.weapon || WeaponModelLoaded(wanted.item)) continue;
                    (void)DropUnloadedRestock(cell);  // the bag without it is laid out from the next tick
                    return Prepare::Pending;
                }
                auto retained = before.records;
                const auto clear = [&](int i) {
                    const auto record = before.records[i];
                    if (!valid() || !OnlineOwnsRecord(player, record) || SlotItemId(record) != before.cells[i].item ||
                        online_inventory::DecodeNativeEquipped(ReadOr<int>(record + re5::off::kSlotEquipped, -1)) != false ||
                        !OnlineForgetLocalBackGun(player, record) || !ClearSlotNative(record)) return false;
                    retained[i] = 0;
                    return true;
                };
                for (const int i : plan.out_of_hand) {
                    int fallback = kCellUnarmed;
                    for (const auto record : before.allRecords)
                        if (record && ReadOr<int>(record + kSlotCell, -1) == kCellKnife) fallback = kCellKnife;
                    for (const auto& held : records) {
                        if (held.handle != i && IsWeaponItem(held.item) &&
                            std::find(plan.clear.begin(), plan.clear.end(), held.handle) == plan.clear.end()) {
                            fallback = held.cell;
                            break;
                        }
                    }
                    if (!valid() || !TakeOutOfHand(player, before.records[i], fallback) || !clear(i)) return Prepare::Failed;
                }
                for (const int i : plan.clear) if (!clear(i)) return Prepare::Failed;
                for (const auto& [from, to] : plan.move) retained[from] = 0;
                for (const auto& [from, to] : plan.move) {
                    if (!valid() || !SafeStore<std::int32_t>(before.records[from] + kSlotCell, to)) return Prepare::Failed;
                    retained[to] = before.records[from];
                }
                for (const auto& [cell, wanted] : plan.create) {
                    if (!valid() || retained[cell]) return Prepare::Failed;
                    // The game's create adds to a record of the item with room instead of making another (online_inventory_plan.h
                    // CreateMergeRisk; an Ammo Belt's bigger stacks leave room in the ones a new map gives): the ones kept count
                    // as full while it runs, and every count is written below.
                    for (const auto kept : retained) {
                        if (wanted.weapon || !kept || SlotItemId(kept) != wanted.item) continue;
                        const int size = ReadOr<int>(kept + re5::off::kSlotMax, 0);
                        if (size > 0 && (!OnlineOwnsRecord(player, kept) || !SafeStore<int>(kept + re5::off::kSlotCount, size))) return Prepare::Failed;
                    }
                    const auto record = OnlineCreateLocalRecord(player, wanted.item, 1);
                    if (!record || !valid() || !OnlineOwnsRecord(player, record) || SlotItemId(record) != wanted.item ||
                        std::find(retained.begin(), retained.end(), record) != retained.end() ||
                        ReadOr<int>(record + re5::off::kSlotEquipped, -1) != 0 ||
                        !OnlineForgetLocalBackGun(player, record) || !SafeStore<int>(record + kSlotCell, cell)) return Prepare::Failed;
                    retained[cell] = record;
                }
                for (int i = 0; i < kGridCells; ++i) {
                    if (!cells[i].item) continue;
                    const auto r = retained[i];
                    if (!valid() || !OnlineOwnsRecord(player, r) || SlotItemId(r) != cells[i].item ||
                        ReadOr<int>(r + kSlotCell, -1) != i) return Prepare::Failed;
                    if (layout[i].weapon && (!SafeStore(r + re5::off::kSlotUpgrades, cells[i].levels0) ||
                                            !SafeStore(r + re5::off::kSlotUpgrades + 4, cells[i].levels1))) return Prepare::Failed;
                    if (!SafeStore<int>(r + re5::off::kSlotMax, maxima[i]) ||
                        !SafeStore<int>(r + re5::off::kSlotCount, cells[i].count)) return Prepare::Failed;
                }
                if (!valid()) return Prepare::Failed;
                SyncHandCell();
            }
            layoutApplied = true;
        }
        OnlineInventoryLocalView after;
        if (ReadOnlineInventoryLocal(player, after) && after.cells == cells && after.maxima == maxima) {
            if (sameMap) {
                TellRestock();
                return Prepare::Ready;
            }
            const auto health = engine::ReadHp(player);
            const int target = health ? online_survivors::RestoredHp(fallen, hp, health->max, g->content->economy().coop.revive_health, hpMax) : 0;
            if (!health || !target) return Prepare::Failed;
            if (health->hp != target && (!valid() || !engine::WriteHp(player, target))) return Prepare::Failed;
            const auto verified = engine::ReadHp(player);
            if (!verified || verified->hp != target) return Prepare::Failed;
            TellRestock();
            return Prepare::Ready;
        }
        if (!switchRequested && valid()) {
            if (equipped >= 0) switchRequested = ChangeWeaponTo(player, equipped);
            else {
                for (int i = 0; i < kGridCells; ++i)
                    if (after.cells[i].equipped) switchRequested = TakeOutOfHand(player, after.records[i], kCellUnarmed);
            }
        }
        return Prepare::Pending;
    }
};
