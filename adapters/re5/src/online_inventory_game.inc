// Included inside rmre5, after MakeStackRecord and FindRecord. The translation
// unit must include online_inventory_plan.h, online_inventory_journal.h,
// online_inventory_apply.h and online_start_items.h at file scope. All entry
// points run on the game thread under the mod state lock. Nothing here
// initiates a command or reads network packets.

// The apply's steps live in online_inventory_apply.h since the start's repair (N4 "repair", 2026-12-10), so the tests run
// the same apply; this file is its port to the game.
using OnlineInventoryApplyStatus = online_inventory::ApplyStatus;
using OnlineInventoryApplyResult = online_inventory::ApplyResult;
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
std::uintptr_t OnlineCreateGameRecord(std::uintptr_t player, std::uint32_t item, int count) {
    using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t, int, int, int, int, int, int, int, int, int, int, int,
                                                 int, int, int, int, std::uintptr_t, int, int);
    __try {
        return reinterpret_cast<CreateFn>(re5::addr::kFnInventoryCreate)(
            player + re5::off::kPlayerInventory, static_cast<int>(MakeItemId(item)), count, -1, -1, -1, 0xD,
            0, 0, 0, 0, 0, 0, 0, 0, 0, player, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// A slot of an item this PC's player's build sizes holds the build's from the start: the game makes a grenade's or a bomb's with
// its own size (build_stacks.h SlotSizeInRecord), and the plans count by the build's (NewSlotStackMax).
std::uintptr_t OnlineCreateLocalRecord(std::uintptr_t player, std::uint32_t item, int count) {
    const std::uintptr_t record = OnlineCreateGameRecord(player, item, count);
    if (record != 0 && g_stackOriginal.count(item) != 0) {
        const int have = ReadOr<std::int32_t>(record + re5::off::kSlotMax, 0), want = NewSlotStackMax(item);
        if (have > 0 && want > have) SafeStore<std::int32_t>(record + re5::off::kSlotMax, want);
    }
    return record;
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

// The game's item table as the start's rules read it (online_start_items.h): a gun's record and its magazine (dword 2),
// what a slot the game makes now holds (NewSlotStackMax, not the mod's +0x20), and whether a gun's model is loaded.
const start_items::Facts& OnlineStartItemFacts() {
    static const start_items::Facts facts{
        [](std::uint32_t make) -> std::optional<start_items::Record> {
            const auto record = ItemRecord(make);
            if (!record) return std::nullopt;
            const bool weapon = IsWeaponRecord(record, make);
            const int magazine = ReadOr<std::int32_t>(record + 8, 0);
            return start_items::Record{weapon, weapon ? NewGunRecordMagazine(make, magazine) : magazine};
        },
        [](std::uint32_t make) { return NewSlotStackMax(make); },
        [](std::uint32_t id) { return WeaponModelLoaded(id); }};
    return facts;
}

std::optional<online_inventory::ItemRule> OnlineInventoryLocalRule(void* opaque, std::uint16_t id) {
    const auto* ctx = static_cast<const OnlineInventoryRulesContext*>(opaque);
    if (!ctx || !ctx->current || !g || !g->content) return std::nullopt;
    return start_items::Rule(*g->content, OnlineStartItemFacts(), ctx->current->cells, ctx->current->maxima, id);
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

// The apply's port to the game (online_inventory_apply.h): this player's records, the game's create and clear, and the
// log lines the apply has always written.
struct OnlineInventoryGamePort {
    using View = OnlineInventoryLocalView;
    std::uintptr_t player = 0;
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    int generation = 0;
    OnlineInventoryGuard guard = nullptr;
    void* guardContext = nullptr;

    bool Valid() const {
        return guard && g && g->match.inMatch && IsOnlineMercenaries() && g->matchGeneration == generation &&
               player && engine::LocalPlayer() == player && engine::HumanPlayerSlot(player) >= 0 &&
               ReadOr<std::int32_t>(player + re5::off::kPlayerControl, -1) == 0 &&
               guard(guardContext, epoch, revision, generation, player);
    }
    bool Recent() const { return ReadMercTimer().recent; }
    bool Read(View& view) const { return ReadOnlineInventoryLocal(player, view); }
    bool CachesDisjoint() const { return OnlineRemoteCachesDisjoint(player); }
    std::uint32_t Canonical(std::uint32_t item) const { return RecordItemId(item); }
    std::optional<online_inventory::ItemRule> Rule(const View& view, std::uint16_t id) const {
        OnlineInventoryRulesContext rules{&view};
        return OnlineInventoryLocalRule(&rules, id);
    }
    std::vector<std::uint16_t> Hidden(const View& view) const { return OnlineHiddenItems(view); }
    bool ClearAvailable() const { return engine::Caps().slotClear; }
    bool Owns(std::uintptr_t record) const { return OnlineOwnsRecord(player, record); }
    bool ForgetBackGun(std::uintptr_t record) const { return OnlineForgetLocalBackGun(player, record); }
    bool Clear(std::uintptr_t record) const { return ClearSlotNative(record); }
    bool CreateCount(std::uint16_t item, int& count) const {
        const auto make = MakeItemId(item);
        if (!IsWeaponRecord(ItemRecord(make), make)) return true;
        if (!WeaponModelLoaded(item) || !SafeRead(ItemRecord(make) + 8, count)) return false;
        count = NewGunRecordMagazine(make, count);  // as far as the new record's max (its capacity at level 0)
        return count > 0;
    }
    std::uintptr_t Create(std::uint16_t item, int count) const { return OnlineCreateLocalRecord(player, MakeItemId(item), count); }
    std::uint32_t RecordItem(std::uintptr_t record) const { return SlotItemId(record); }
    std::int32_t RecordEquipped(std::uintptr_t record) const { return ReadOr<std::int32_t>(record + re5::off::kSlotEquipped, 0); }
    int RecordMax(std::uintptr_t record) const { return ReadOr<std::int32_t>(record + re5::off::kSlotMax, -1); }
    bool SetCell(std::uintptr_t record, int cell) const { return SafeStore<std::int32_t>(record + kSlotCell, cell); }
    bool SetCount(std::uintptr_t record, int count) const { return SafeStore<std::int32_t>(record + re5::off::kSlotCount, count); }
    void MergeRisk(const online_inventory::CreateMergeRisk& risk, const online_inventory::InventoryPlan& plan) const {
        static int told = 0;
        if (told++ < 6)
            RM_LOGW("online inventory: %04X would not get cell %d of its own: %s; plan:%s", static_cast<unsigned>(risk.item),
                    risk.createCell + 1, OnlineMergeRiskText(risk).c_str(), OnlinePlanText(plan).c_str());
    }
    // Which one (the Rebecca STARS host, 2026-12-01 14:51, refused with nothing more said): the step, the cell's record, the
    // item's own record and its cell, the plan (C clear, U update, N new: cell:from>to x count).
    void CreateBlocked(const online_inventory::Operation& op, std::size_t step, std::uintptr_t record,
                       const std::optional<online_inventory::CreateMergeRisk>& risk, const online_inventory::InventoryPlan& plan) const {
        static int told = 0;
        if (told++ >= 6) return;
        const std::uintptr_t same = FindRecord(player, op.desired.item);
        RM_LOGW("online inventory: %04X could not be made in cell %d (step %zu): the cell's record %08X holds %04X; the item's own "
                "record %08X sits in cell %d; %s; plan:%s",
                static_cast<unsigned>(op.desired.item), op.cell + 1, step + 1, static_cast<unsigned>(record),
                record ? static_cast<unsigned>(SlotItemId(record)) : 0u, static_cast<unsigned>(same),
                same ? ReadOr<std::int32_t>(same + kSlotCell, -2) + 1 : 0,
                risk ? OnlineMergeRiskText(*risk).c_str() : "no record of it would take it", OnlinePlanText(plan).c_str());
    }
    void MergedOntoHeld(const online_inventory::Operation& op, std::uintptr_t record) const {
        RM_LOGW("online inventory: %04X for cell %d went onto record %08X (cell %d) the player held already",
                static_cast<unsigned>(op.desired.item), op.cell + 1, static_cast<unsigned>(record),
                ReadOr<std::int32_t>(record + kSlotCell, -2) + 1);
    }
    // Which one (2026-12-21, DAILY FOR TWO: a Px4 reward refused with nothing more said; its item table says 30, its new record
    // holds 25): the cell, the item, the count asked and the record's max.
    void CapacityShort(const online_inventory::Operation& op, std::uintptr_t record, int maximum) const {
        RM_LOGW("online inventory: cell %d's %04X asks %d but its record %08X holds %d (%s)", op.cell + 1, static_cast<unsigned>(op.desired.item),
                static_cast<int>(op.desired.count), static_cast<unsigned>(record), maximum,
                op.kind == online_inventory::OperationKind::Create ? "a new record" : "a record held");
    }
};

// The caller must first validate the host command against its live handshake,
// epoch, local owner slot, expected stage and revision. `guard` rechecks those
// conditions and the same match/player before every engine mutation.
OnlineInventoryApplyResult ApplyOnlineInventoryCommand(const online_inventory::Inventory& target,
                                                       std::uint64_t epoch, std::uint32_t revision,
                                                       int generation, bool settled,
                                                       OnlineInventoryGuard guard, void* guardContext,
                                                       const online_inventory::Inventory* expectedBefore = nullptr,
                                                       online_inventory::Journal* arenaJournal = nullptr) {
    static online_inventory::Journal inventoryJournal;
    auto& journal = arenaJournal ? *arenaJournal : inventoryJournal;
    OnlineInventoryGamePort port{engine::LocalPlayer(), epoch, revision, generation, guard, guardContext};
    return online_inventory::ApplyInventory(port, target, epoch, revision, settled, journal, expectedBefore);
}

// The start's repair (N4 "repair", 2026-12-10): the bag closest to `wanted` this player's game takes from what it holds now
// (online_start_repair.h's SettleBag, by this game's rules, record sizes and hidden records); empty when it cannot be read.
std::optional<online_inventory::Inventory> SettleOnlineStartingBag(const online_inventory::Inventory& held,
                                                                   const online_inventory::Inventory& wanted) {
    const auto player = engine::LocalPlayer();
    OnlineInventoryLocalView view;
    if (!player || !ReadOnlineInventoryLocal(player, view) || view.cells != held) return std::nullopt;
    OnlineInventoryRulesContext rules{&view};
    return online_start_repair::SettleBag(view.cells, wanted, OnlineInventoryLocalRule, &rules, view.maxima, OnlineHiddenItems(view),
                                          engine::Caps().slotClear);
}
