// Included inside rmre5, after MakeStackRecord and FindRecord. The translation
// unit must include online_inventory_plan.h and online_inventory_journal.h at
// file scope. All entry points run on the game thread under the mod state lock.
// Nothing here initiates a command or reads network packets.

enum class OnlineInventoryApplyStatus { Applied, AlreadyApplied, Rejected, ChangedBeforeApply, PartialOrInterrupted };
struct OnlineInventoryApplyResult {
    OnlineInventoryApplyStatus status = OnlineInventoryApplyStatus::Rejected;
    const char* reason = "Inventory command refused.";
};
using OnlineInventoryGuard = bool (*)(void*, std::uint64_t, std::uint32_t, int, std::uintptr_t);

struct OnlineInventoryLocalView {
    online_inventory::Inventory cells{};
    std::array<std::uintptr_t, online_inventory::kCells> records{};
    std::array<int, online_inventory::kCells> maxima{};
    std::array<std::uintptr_t, re5::off::kInventorySlots> allRecords{};
    std::array<std::uint32_t, re5::off::kInventorySlots> allIds{};
};

bool ReadOnlineInventoryLocal(std::uintptr_t player, OnlineInventoryLocalView& out) {
    if (!player || !engine::Caps().inventory) return false;
    OnlineInventoryLocalView next;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        std::uint8_t valid = 0;
        if (!SafeRead(slot + re5::off::kSlotValid, valid)) return false;
        if (valid != 1) continue;
        std::int32_t cell = -1, equippedFlag = 0;
        std::uint32_t raw = 0;
        if (!SafeRead(slot + kSlotCell, cell) || !SafeRead(slot + re5::off::kSlotItemId, raw) ||
            !SafeRead(slot + re5::off::kSlotEquipped, equippedFlag) || raw > 0xFFFF) return false;
        const auto equipped = online_inventory::DecodeNativeEquipped(equippedFlag);
        if (!equipped.has_value()) return false;
        const auto id = RecordItemId(raw);
        if (!id || id > 0xFFFF) return false;
        next.allRecords[static_cast<std::size_t>(i)] = slot;
        next.allIds[static_cast<std::size_t>(i)] = id;
        // The wire format has no representation for a hidden equipped record.
        // Refuse to assume that a nine-cell snapshot captures the held weapon.
        // The knife or the bare hands held (their own cells, never one of the nine, never traded) hold none of the nine,
        // which the snapshot says (2026-11-30: a gun sold from the hands left the knife there, every read refused, and the
        // map change stopped the run; `organize: the hands let go of 0102 for cell 10`).
        if (cell < 0 || cell >= kGridCells) {
            const bool ownHands = (cell == kCellKnife && IsKnifeItem(id)) || (cell == kCellUnarmed && id == re5::addr::kItemUnarmed);
            if (*equipped && !ownHands) return false;
            continue;
        }
        const auto index = static_cast<std::size_t>(cell);
        if (next.records[index]) return false; // ambiguous overlapping records
        std::int32_t count = 0, max = 0;
        if (!SafeRead(slot + re5::off::kSlotCount, count) || !SafeRead(slot + re5::off::kSlotMax, max) ||
            count < 0 || count > online_inventory::kMaxCount || max < -1 || max > online_inventory::kMaxCount) return false;
        const auto itemRecord = ItemRecord(MakeItemId(id));
        if (!itemRecord) return false;
        std::uint32_t levels0 = 0, levels1 = 0;
        if (IsWeaponRecord(itemRecord, MakeItemId(id)) &&
            (!SafeRead(slot + re5::off::kSlotUpgrades, levels0) || !SafeRead(slot + re5::off::kSlotUpgrades + 4, levels1))) return false;
        next.cells[index] = {static_cast<std::uint16_t>(id), static_cast<std::uint16_t>(count), levels0, levels1, *equipped};
        next.records[index] = slot;
        next.maxima[index] = max;
    }
    if (!online_inventory::ValidateInventoryShape(next.cells)) return false;
    out = next;
    return true;
}

struct OnlineInventoryRulesContext { const OnlineInventoryLocalView* current = nullptr; };

// Use the game's create function directly against this local inventory. The
// general helpers also inspect other players' back-gun caches, which is not
// appropriate for a network-owned inventory update.
std::uintptr_t OnlineCreateLocalRecord(std::uintptr_t player, std::uint32_t item, int count) {
    using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t, int, int, int, int, int, int, int, int, int, int, int,
                                                 int, int, int, int, std::uintptr_t, int, int);
    __try {
        return reinterpret_cast<CreateFn>(re5::addr::kFnInventoryCreate)(
            player + re5::off::kPlayerInventory, static_cast<int>(MakeItemId(item)), count, -1, -1, -1, 0xD,
            0, 0, 0, 0, 0, 0, 0, 0, 0, player, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool OnlineOwnsRecord(std::uintptr_t player, std::uintptr_t record) {
    const auto first = player + re5::off::kPlayerInventory + re5::off::kInventoryFirstSlot;
    return record >= first && record < first + re5::off::kInventorySlots * re5::off::kInventorySlotSize &&
           (record - first) % re5::off::kInventorySlotSize == 0;
}
bool OnlineForgetLocalBackGun(std::uintptr_t player, std::uintptr_t record) {
    const auto cache = player + re5::off::kPlayerInventory + re5::off::kInventoryBackGun;
    std::uintptr_t saved = 0;
    if (!SafeRead(cache, saved)) return false;
    return saved != record || SafeStore<std::uintptr_t>(cache, 0);
}
bool OnlineRemoteCachesDisjoint(std::uintptr_t player) {
    std::uintptr_t manager = 0;
    if (!SafeRead(re5::addr::kSPlayerInstance, manager) || !manager) return false;
    bool localSeen = false, remoteSeen = false;
    for (int i = 0; i < 4; ++i) {
        std::uintptr_t other = 0;
        if (!SafeRead(manager + re5::off::kSPlayerList + static_cast<std::size_t>(i) * 4, other)) return false;
        if (!other) continue;
        if (!engine::IsKindOf(other, re5::addr::kDtiUPlayer)) return false;
        std::int32_t control = -1;
        if (!SafeRead(other + re5::off::kPlayerControl, control)) return false;
        if (other == player) { localSeen = control == 0; continue; }
        if (control == 2) remoteSeen = true;
        std::uintptr_t cached = 0;
        if (!SafeRead(other + re5::off::kPlayerInventory + re5::off::kInventoryBackGun, cached) ||
            (cached && OnlineOwnsRecord(player, cached))) return false;
    }
    return localSeen && remoteSeen;
}

std::optional<online_inventory::ItemRule> OnlineInventoryLocalRule(void* opaque, std::uint16_t id) {
    const auto* ctx = static_cast<const OnlineInventoryRulesContext*>(opaque);
    if (!ctx || !ctx->current || !g || !g->content) return std::nullopt;
    const auto make = MakeItemId(id);
    const auto table = ItemRecord(make);
    if (!table) return std::nullopt;
    bool owned = false;
    int maximum = 0;
    online_inventory::Cell existing{};
    for (std::size_t i = 0; i < online_inventory::kCells; ++i) {
        if (ctx->current->cells[i].item != id) continue;
        owned = true;
        existing = ctx->current->cells[i];
        maximum = std::max(maximum, ctx->current->maxima[i]);
    }
    bool known = owned || WeaponForItem(id) != nullptr || IsKnifeItem(id) || id == re5::addr::kItemUnarmed;
    for (const auto& item : g->content->loadouts().equipment)
        if (item.game_item >= 0 && RecordItemId(static_cast<std::uint32_t>(item.game_item)) == id) known = true;
    // The team box's consumables come back out even when none is held (the 9 Dec tester logs: Flash Rounds refused as "no room").
    if (online_intermission::TeamBoxGivesBack(g->content->loadouts(), id)) known = true;
    for (const auto& character : g->content->characters()) {
        for (const auto& skin : character.skins)
            for (const auto& charm : skin.build.charms)
                if (charm.game_item >= 0 && static_cast<std::uint64_t>(charm.game_item) == id) known = true;
    }
    for (const auto& perk : g->content->perks()) {
        if (!perk.build) continue;
        for (const auto& charm : perk.build->charms)
            if (charm.game_item >= 0 && static_cast<std::uint64_t>(charm.game_item) == id) known = true;
    }
    const bool weapon = IsWeaponRecord(table, make);
    if (!owned) {
        if (weapon) {
            std::int32_t magazine = 0;
            if (!SafeRead(table + 8, magazine)) return std::nullopt;
            maximum = magazine;
        } else maximum = NewSlotStackMax(make);  // what a slot the game makes now holds (not the mod's +0x20)
    }
    if (!known || maximum < 1 || maximum > online_inventory::kMaxCount) return std::nullopt;
    online_inventory::ItemRule rule;
    rule.id = id;
    rule.allowed = true;
    rule.maxCount = static_cast<std::uint16_t>(maximum);
    rule.modelAvailable = !weapon || owned || WeaponModelLoaded(id);
    rule.allowEmptyCount = weapon;
    // Existing levels may be kept exactly, but this initial adapter does not
    // accept remote requests to upgrade a gun or enable infinite ammunition.
    if (weapon && owned) {
        for (std::size_t i = 0; i < 8; ++i) {
            auto value = static_cast<std::uint8_t>((i < 4 ? existing.levels0 : existing.levels1) >> (8 * (i % 4)));
            if (i == 3 && (value & 0x80u)) { rule.allowInfinite = true; value &= 0x7Fu; }
            rule.maxLevels[i] = value;
        }
    }
    return rule;
}

// The items of this player's records outside the nine cells (the knife's and the hands' cells, the game's own).
std::vector<std::uint16_t> OnlineHiddenItems(const OnlineInventoryLocalView& view) {
    std::vector<std::uint16_t> items;
    for (std::size_t i = 0; i < view.allRecords.size(); ++i) {
        const auto record = view.allRecords[i];
        if (!record || std::find(view.records.begin(), view.records.end(), record) != view.records.end()) continue;
        items.push_back(static_cast<std::uint16_t>(view.allIds[i]));
    }
    return items;
}

// A plan in a log line: C clear, U update, N new, each cell:from>to x count (cells counted from 1).
std::string OnlinePlanText(const online_inventory::InventoryPlan& plan) {
    std::string steps;
    for (std::size_t n = 0; n < plan.count; ++n) {
        const auto& s = plan.operations[n];
        char text[48];
        std::snprintf(text, sizeof(text), " %c%d:%04X>%04Xx%d", "CUN"[static_cast<int>(s.kind)], s.cell + 1,
                      static_cast<unsigned>(s.expected.item), static_cast<unsigned>(s.desired.item), static_cast<int>(s.desired.count));
        steps += text;
    }
    return steps;
}

// Which record would take a create (2026-12-09: the refusal said only "would merge", and only one side's logs came).
std::string OnlineMergeRiskText(const online_inventory::CreateMergeRisk& risk) {
    char text[112];
    if (risk.otherCell < 0) std::snprintf(text, sizeof(text), "a record of it sits outside the nine cells");
    else std::snprintf(text, sizeof(text), "cell %d holds %u of it and its slot takes %d, so the game would add to it",
                       risk.otherCell + 1, static_cast<unsigned>(risk.count), risk.size);
    return text;
}

// The caller must first validate the host command against its live handshake,
// epoch, local owner slot, expected stage and revision. `guard` rechecks those
// conditions and the same match/player before every engine mutation.
OnlineInventoryApplyResult ApplyOnlineInventoryCommand(const online_inventory::Inventory& target,
                                                       std::uint64_t epoch, std::uint32_t revision,
                                                       int generation, bool settled,
                                                       OnlineInventoryGuard guard, void* guardContext,
                                                       const online_inventory::Inventory* expectedBefore = nullptr,
                                                       online_inventory::Journal* arenaJournal = nullptr) {
    using online_inventory::JournalStatus;
    static online_inventory::Journal inventoryJournal;
    auto& journal = arenaJournal ? *arenaJournal : inventoryJournal;
    const auto player = engine::LocalPlayer();
    const auto valid = [&]() {
        return guard && g && g->match.inMatch && IsOnlineMercenaries() && g->matchGeneration == generation &&
               player && engine::LocalPlayer() == player && engine::HumanPlayerSlot(player) >= 0 &&
               ReadOr<std::int32_t>(player + re5::off::kPlayerControl, -1) == 0 &&
               guard(guardContext, epoch, revision, generation, player);
    };
    if (!valid() || !settled || !ReadMercTimer().recent) return {OnlineInventoryApplyStatus::Rejected, "Local player or online session is not ready."};
    const auto previous = journal.Find(epoch, revision);
    if (previous != JournalStatus::Missing) {
        if (!journal.Matches(epoch, revision, target)) return {OnlineInventoryApplyStatus::Rejected, "Command revision was reused with different contents."};
        if (previous == JournalStatus::Applied) {
            OnlineInventoryLocalView current;
            if (!valid() || !ReadOnlineInventoryLocal(player, current) || current.cells != target)
                return {OnlineInventoryApplyStatus::PartialOrInterrupted, "Previously applied inventory has changed."};
            return {OnlineInventoryApplyStatus::AlreadyApplied, "Command was already applied and verified."};
        }
        return {OnlineInventoryApplyStatus::PartialOrInterrupted, "Command was already attempted and cannot be repeated."};
    }
    OnlineInventoryLocalView before;
    if (!ReadOnlineInventoryLocal(player, before) || !OnlineRemoteCachesDisjoint(player))
        return {OnlineInventoryApplyStatus::Rejected, "Local inventory or remote caches could not be checked safely."};
    if (expectedBefore && before.cells != *expectedBefore)
        return {OnlineInventoryApplyStatus::ChangedBeforeApply, "Inventory changed before reward application."};
    // Never change an equipped item's fields while the game may be using it,
    // and keep existing weapon upgrade bytes exactly as the game supplied them.
    for (std::size_t i = 0; i < online_inventory::kCells; ++i) {
        if (target[i].item && RecordItemId(target[i].item) != target[i].item)
            return {OnlineInventoryApplyStatus::Rejected, "Inventory item ID must be the canonical record ID."};
        if (before.cells[i].equipped && before.cells[i] != target[i])
            return {OnlineInventoryApplyStatus::Rejected, "Changing the equipped item is not supported."};
        if (before.cells[i].item == target[i].item && before.cells[i].item &&
            (before.cells[i].levels0 != target[i].levels0 || before.cells[i].levels1 != target[i].levels1))
            return {OnlineInventoryApplyStatus::Rejected, "Changing weapon upgrades is not supported."};
    }
    OnlineInventoryRulesContext rules{&before};
    const auto plan = online_inventory::PlanInventory(before.cells, target, true, settled, OnlineInventoryLocalRule, &rules);
    if (!plan.ok()) return {OnlineInventoryApplyStatus::Rejected, "Inventory preflight refused the requested layout."};
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        if (op.kind == online_inventory::OperationKind::Clear && !engine::Caps().slotClear)
            return {OnlineInventoryApplyStatus::Rejected, "The native inventory clear is unavailable."};
        if (op.kind == online_inventory::OperationKind::Update &&
            (before.maxima[op.cell] < 0 || op.desired.count > before.maxima[op.cell]))
            return {OnlineInventoryApplyStatus::Rejected, "A requested count exceeds its current slot capacity."};
    }
    // The game's create adds to a record of its item with room, hidden ones outside the grid included: refuse a create one
    // the plan keeps could take, never one beside a stack the plan fills to its slot's size first (FindCreateMergeRisk).
    if (const auto risk = online_inventory::FindCreateMergeRisk(plan, before.cells, before.maxima, OnlineHiddenItems(before))) {
        static int told = 0;
        if (told++ < 6)
            RM_LOGW("online inventory: %04X would not get cell %d of its own: %s; plan:%s", static_cast<unsigned>(risk->item),
                    risk->createCell + 1, OnlineMergeRiskText(*risk).c_str(), OnlinePlanText(plan).c_str());
        return {OnlineInventoryApplyStatus::Rejected, "A hidden or retained item would merge with the new item."};
    }
    if (!valid() || !journal.Begin(epoch, revision, target)) return {OnlineInventoryApplyStatus::Rejected, "Inventory journal or session is unavailable."};
    auto fail = [&](const char* reason) {
        journal.Finish(epoch, revision, false);
        return OnlineInventoryApplyResult{OnlineInventoryApplyStatus::PartialOrInterrupted, reason};
    };
    auto expected = before.cells;
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        OnlineInventoryLocalView view;
        if (!valid() || !OnlineRemoteCachesDisjoint(player) || !ReadOnlineInventoryLocal(player, view) ||
            view.cells != expected || view.cells[op.cell] != op.expected)
            return fail("Session or inventory changed during application.");
        if (op.kind == online_inventory::OperationKind::Clear) {
            if (!view.records[op.cell] || view.cells[op.cell].equipped || !engine::Caps().slotClear)
                return fail("An equipped record or unavailable native clear cannot be used.");
            if (!valid()) return fail("Session changed before clearing an item.");
            if (!OnlineOwnsRecord(player, view.records[op.cell]) || !OnlineForgetLocalBackGun(player, view.records[op.cell]))
                return fail("Local back-gun cache could not be checked.");
            if (!valid() || !ClearSlotNative(view.records[op.cell])) return fail("The native inventory clear failed.");
            expected[op.cell] = {};
        } else {
            std::uintptr_t record = view.records[op.cell];
            if (op.kind == online_inventory::OperationKind::Create) {
                // Its other records as they are now (the updates ran): each a grid cell at its slot's size, none outside.
                online_inventory::InventoryPlan step;
                step.operations[0] = op;
                step.count = 1;
                const auto risk = online_inventory::FindCreateMergeRisk(step, view.cells, view.maxima, OnlineHiddenItems(view));
                if (record || risk || !valid()) {
                    // Which one (the Rebecca STARS host, 2026-12-01 14:51, refused with nothing more said): the step, the cell's
                    // record, the item's own record and its cell, the plan (C clear, U update, N new: cell:from>to x count).
                    static int told = 0;
                    if (told++ < 6) {
                        const std::uintptr_t same = FindRecord(player, op.desired.item);
                        RM_LOGW("online inventory: %04X could not be made in cell %d (step %zu): the cell's record %08X holds %04X; the item's own "
                                "record %08X sits in cell %d; %s; plan:%s",
                                static_cast<unsigned>(op.desired.item), op.cell + 1, i + 1, static_cast<unsigned>(record),
                                record ? static_cast<unsigned>(SlotItemId(record)) : 0u, static_cast<unsigned>(same),
                                same ? ReadOr<std::int32_t>(same + kSlotCell, -2) + 1 : 0,
                                risk ? OnlineMergeRiskText(*risk).c_str() : "no record of it would take it", OnlinePlanText(plan).c_str());
                    }
                    return fail("The destination item or cell is no longer free.");
                }
                const auto make = MakeItemId(op.desired.item);
                const bool weapon = IsWeaponRecord(ItemRecord(make), make);
                int createCount = 1;
                if (weapon && (!WeaponModelLoaded(op.desired.item) ||
                    !SafeRead(ItemRecord(make) + 8, createCount) || createCount <= 0))
                    return fail("Weapon model or magazine is unavailable.");
                if (!valid()) return fail("Session changed before creating an item.");
                record = OnlineCreateLocalRecord(player, make, createCount);
                // A record held before this step: the game added to it instead of making one (its count is not this cell's).
                if (record && std::find(view.allRecords.begin(), view.allRecords.end(), record) != view.allRecords.end()) {
                    RM_LOGW("online inventory: %04X for cell %d went onto record %08X (cell %d) the player held already",
                            static_cast<unsigned>(op.desired.item), op.cell + 1, static_cast<unsigned>(record),
                            ReadOr<std::int32_t>(record + kSlotCell, -2) + 1);
                    return fail("The game added the new item to a record held already.");
                }
                if (!record || !valid() || !OnlineOwnsRecord(player, record) || !OnlineRemoteCachesDisjoint(player) ||
                    !OnlineForgetLocalBackGun(player, record) || SlotItemId(record) != op.desired.item ||
                    ReadOr<std::int32_t>(record + re5::off::kSlotEquipped, 0) != 0)
                    return fail("Created inventory record could not be verified.");
                if (!SafeStore<std::int32_t>(record + kSlotCell, op.cell)) return fail("Inventory cell could not be assigned.");
            }
            if (!record || !valid() || SlotItemId(record) != op.desired.item) return fail("Inventory record changed.");
            const int maximum = ReadOr<std::int32_t>(record + re5::off::kSlotMax, -1);
            if (maximum < 0 || op.desired.count > maximum) return fail("Inventory count exceeds the actual slot capacity.");
            if (!SafeStore<std::int32_t>(record + re5::off::kSlotCount, op.desired.count)) return fail("Inventory count could not be set.");
            // Upgrade levels were checked unchanged above, and newly created
            // items must start at zero. Never write untrusted level bytes here.
            expected[op.cell] = op.desired;
        }
        OnlineInventoryLocalView after;
        if (!valid() || !ReadOnlineInventoryLocal(player, after) || after.cells != expected)
            return fail("Inventory readback did not match the requested operation.");
    }
    OnlineInventoryLocalView final;
    if (!valid() || !ReadOnlineInventoryLocal(player, final) || final.cells != target)
        return fail("Final inventory readback failed.");
    if (!journal.Finish(epoch, revision, true)) return fail("Inventory journal could not commit.");
    return {OnlineInventoryApplyStatus::Applied, "Local inventory applied and verified."};
}
