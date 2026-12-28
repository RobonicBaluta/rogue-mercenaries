// What your partner sees of you (desk online-2, the Online: Next Moves workshop's o-looks, 2026-12-20). Included inside rmre5
// in mod.cpp after DriveFinishModels (its archive loading here, ModelPathOf). Three parts, each tick of an online arena:
//  - your grid to the partner's copy of you: online_grid_mirror.h's Sender through the game's co-op message 0x11;
//  - the partner's copy here: a new gun in the cell its hands hold goes to its hands, and its back-gun cache forgets a record
//    made anew (online_grid_mirror.h CopyWatch); the same for the guest's copy of the host's backup partner (Josh's Backup Lv 2:
//    the host's game gives her the caller's best gun and sends her cell);
//  - each player's named guns in their mods' models, as the host's heartbeat says who holds which (online_gun_looks.h), when
//    this PC's mods folder has the mod: UpdateModRedirects builds their own archives beside the base guns' (as solo's two guns
//    of a base), the stage's loads bring them, and here each one goes on its record's gun object.

// ---- your grid to the partner's copy -------------------------------------------------------------------------------------
// The nine cells of a player's grid as message 0x11 carries them. False when a record cannot be read or two share a cell.
bool ReadGridMirrorCells(std::uintptr_t player, online_grid_mirror::Grid& out) {
    online_grid_mirror::Grid grid{};
    std::array<bool, online_grid_mirror::kCells> taken{};
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + static_cast<std::uintptr_t>(i) * re5::off::kInventorySlotSize;
        std::uint8_t valid = 0;
        if (!SafeRead(slot + re5::off::kSlotValid, valid)) return false;
        if (valid != 1) continue;
        std::int32_t cell = -1, count = 0, state = 0;
        std::uint32_t item = 0;
        if (!SafeRead(slot + re5::off::kSlotCell, cell) || !SafeRead(slot + re5::off::kSlotItemId, item) ||
            !SafeRead(slot + re5::off::kSlotCount, count) || !SafeRead(slot + re5::off::kSlotEquipped, state)) return false;
        if (cell < 0 || cell >= online_grid_mirror::kCells) continue;
        const auto c = static_cast<std::size_t>(cell);
        if (taken[c]) return false;
        taken[c] = true;
        online_grid_mirror::Cell& out1 = grid[c];
        out1.item = static_cast<std::uint16_t>(item & 0xFFFF);
        out1.count = static_cast<std::int16_t>(std::clamp<std::int32_t>(count, INT16_MIN, INT16_MAX));
        out1.state = static_cast<std::uint8_t>(state & 0xFF);
        if (!SafeCopy(out1.levels.data(), slot + re5::off::kSlotUpgrades, out1.levels.size())) return false;
    }
    out = grid;
    return true;
}

// The game's own message 0x11 for one cell of this PC's player (re5_layout.h kFnCoopSendRecord). False when the player's
// network part is not its own or the call faulted (the game itself may still send nothing: offline, aGame +0x58).
bool SendCoopRecord(std::uintptr_t player, int cell) {
    if (!engine::Caps().coopSendRecord || cell < 0 || cell >= online_grid_mirror::kCells) return false;
    std::uintptr_t part = 0, owner = 0;
    if (!SafeRead(player + re5::off::kPlayerNetPart, part) || !part || !SafeRead(part + 4, owner) || owner != player) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int)>(re5::addr::kFnCoopSendRecord)(part, cell);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string GridCellText(const online_grid_mirror::Cell& c) {
    if (c.item == 0) return "empty";
    char text[48];
    std::snprintf(text, sizeof text, "%04X x%d L%02X%02X%02X%02X", c.item, c.count, c.levels[0], c.levels[2], c.levels[3], c.levels[5]);
    return text;
}

struct GridMirrorState {
    online_grid_mirror::Sender sender;
    std::size_t passesTold = 0;
    int generation = -1;
    int lines = 0;
    bool refusedTold = false;
};
GridMirrorState g_gridMirror;
constexpr int kGridMirrorLines = 40;  // the log's change lines an arena

// The mod moved this player's guns to other cells (gun_cells_drive.inc): the partner's copy hears of it this tick.
void HurryGridMirror() { g_gridMirror.sender.Hurry(); }

void DriveGridMirror(double now) {
    GridMirrorState& s = g_gridMirror;
    if (!OnlineArenaOwnsMatch() || !g->match.inMatch || !engine::Caps().coopSendRecord) return;
    const auto local = engine::LocalPlayer();
    // The partner's copy stands here: ours stands on their PC too, or will soon (the passes go on).
    if (!local || !OnlinePartnerUnit()) return;
    online_grid_mirror::Grid grid;
    if (!ReadGridMirrorCells(local, grid)) return;
    if (s.generation != g->matchGeneration) {
        const bool hurry = s.sender.hurry;  // said this tick, the new arena's first
        s = GridMirrorState{};
        s.generation = g->matchGeneration;
        s.sender.hurry = hurry;
    }
    const std::size_t passesBefore = s.sender.passes;
    const std::vector<int> due = s.sender.Due(g->matchGeneration, grid, now);
    if (due.empty()) return;
    const bool pass = s.sender.passes != passesBefore;
    std::string sent, refused;
    for (const int c : due) {
        const auto& cell = grid[static_cast<std::size_t>(c)];
        // The grenade launcher's record (0x010C, whatever round it holds) goes too: the partner's game makes it as any gun
        // (0x0078BC90 -> 0x00C4B480 -> the unit maker 0x00C4C9B0, a uWp0c for 0x010C) and puts the round the message carries at
        // its unit's +0x1C80 (re5_layout.h kLauncherRound). Its model is pawn\wp\wp0c\model\wp0c00, which every round's
        // archive holds (uWp25.arc among them, which an online run loads on both PCs: UpdatePreloads' onlineLoads).
        if (SendCoopRecord(local, c)) {
            s.sender.Sent(c, cell);
            if (cell.item != 0) sent += (sent.empty() ? "" : ", ") + std::to_string(c) + " " + GridCellText(cell);
            if (!pass && s.lines < kGridMirrorLines) {
                ++s.lines;
                RM_LOGI("online looks: your cell %d now %s, sent to the partner's copy of you", c, GridCellText(cell).c_str());
            }
        } else {
            refused += (refused.empty() ? "" : ", ") + std::to_string(c);
        }
    }
    if (pass && s.passesTold < online_grid_mirror::kEarlyPasses.size()) {
        ++s.passesTold;
        RM_LOGI("online looks: your grid to the partner's copy of you (pass %zu): %s", s.sender.passes, sent.empty() ? "nothing" : sent.c_str());
    }
    if (!refused.empty() && !s.refusedTold) {
        s.refusedTold = true;
        RM_LOGW("online looks: cell(s) %s of your grid could not be sent (the player's network part %08X); the partner sees your costume's own "
                "there this arena", refused.c_str(), static_cast<unsigned>(ReadOr<std::uintptr_t>(local + re5::off::kPlayerNetPart, 0)));
    }
}

// ---- the partner's copy here ---------------------------------------------------------------------------------------------
// The game's own change of weapon on the partner's copy, as its stream calls it (0x00B73B50 (cell, 0)).
bool CallCopyEquip(std::uintptr_t copy, int cell) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, int)>(re5::addr::kFnPlayerEquipCell)(copy, cell, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct CopyWatchState {
    online_grid_mirror::CopyWatch watch;
    std::array<std::uint16_t, online_grid_mirror::kCells> cells{};  // the copy's grid as last told
    bool cellsKnown = false;
    int generation = -1;
    std::uintptr_t copy = 0;
    int lines = 0;
    double equipAt = -1.0;  // a new gun in the hands' cell goes to the hands this soon after it was made (its unit live)
    int equipCell = -1;
    std::uintptr_t launcherUnit = 0;  // the copy's grenade launcher's unit as last told
    int launcherLines = 0;
};
CopyWatchState g_copyWatch;
constexpr int kCopyLauncherLines = 6;  // the log's lines about the copy's grenade launcher an arena

// A copy's grid as CopyWatch reads it (online_grid_mirror.h CopyView), and its nine cells' items.
online_grid_mirror::CopyView ReadCopyView(std::uintptr_t copy, std::array<std::uint16_t, online_grid_mirror::kCells>& cells) {
    online_grid_mirror::CopyView v;
    cells = {};
    v.handsCell = ReadOr<std::int32_t>(copy + re5::off::kPlayerWeaponCell, -1);
    const auto inv = copy + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + static_cast<std::uintptr_t>(i) * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const auto item = static_cast<std::uint16_t>(ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) & 0xFFFF);
        const auto cell = ReadOr<std::int32_t>(slot + re5::off::kSlotCell, -1);
        v.records[slot] = item;
        v.cells[slot] = cell;
        if (cell >= 0 && cell < online_grid_mirror::kCells) cells[static_cast<std::size_t>(cell)] = item;
        if (cell == v.handsCell) v.handsRecord = slot;
    }
    v.backCache = ReadOr<std::uintptr_t>(inv + re5::off::kInventoryBackGun, 0);
    return v;
}

// The partner's grenade launcher as their message 0x11 made it on their copy here (bounded): its unit's class, its round
// (unit +0x1C80, 0x0140 explosive; the message sets it, re5_layout.h kLauncherRound) and its model, which should be
// pawn\wp\wp0c\model\wp0c00 (or the Thunderclap's own when this PC has its pack: DriveNamedLooks).
void TellCopyLauncher(CopyWatchState& s, const online_grid_mirror::CopyView& v) {
    std::uintptr_t record = 0;
    for (const auto& [slot, item] : v.records) {
        if (item == kItemGrenadeLauncher) record = slot;
    }
    const std::uintptr_t unit = record ? ReadOr<std::uintptr_t>(record + re5::off::kSlotUnit, 0) : 0;
    if (unit == s.launcherUnit) return;
    s.launcherUnit = unit;
    if (!unit || s.launcherLines >= kCopyLauncherLines) return;
    ++s.launcherLines;
    const auto it = v.cells.find(record);
    RM_LOGI("online looks: the partner's copy here holds their grenade launcher (cell %d): unit %08X %s, round %03X, model %s",
            it != v.cells.end() ? it->second : -1, static_cast<unsigned>(unit), engine::ClassName(unit).c_str(),
            static_cast<unsigned>(ReadOr<std::uint32_t>(unit + re5::off::kLauncherRound, 0)),
            ModelPathOf(ReadOr<std::uintptr_t>(unit + re5::addr::kUnitModel, 0)).c_str());
}

void DriveCopyWatch(double now) {
    CopyWatchState& s = g_copyWatch;
    if (!OnlineArenaOwnsMatch() || !g->match.inMatch || !engine::Caps().inventory) return;
    const auto copy = OnlinePartnerUnit();
    if (!copy) return;
    if (s.generation != g->matchGeneration || s.copy != copy) {
        s = CopyWatchState{};
        s.generation = g->matchGeneration;
        s.copy = copy;
    }
    std::array<std::uint16_t, online_grid_mirror::kCells> cells{};
    online_grid_mirror::CopyView v = ReadCopyView(copy, cells);
    const auto inv = copy + re5::off::kPlayerInventory;
    TellCopyLauncher(s, v);
    // What the partner's PC sent, as this copy now holds it (bounded: the passes repeat the same).
    if (s.cellsKnown && cells != s.cells && s.lines < kGridMirrorLines) {
        std::string changes;
        for (std::size_t c = 0; c < cells.size(); ++c) {
            if (cells[c] == s.cells[c]) continue;
            char text[40];
            std::snprintf(text, sizeof text, "%s%zu %04X -> %04X", changes.empty() ? "" : ", ", c, s.cells[c], cells[c]);
            changes += text;
        }
        ++s.lines;
        RM_LOGI("online looks: the partner's copy here: cell %s (their PC's grid)", changes.c_str());
    } else if (!s.cellsKnown) {
        std::string grid;
        for (std::size_t c = 0; c < cells.size(); ++c) {
            if (!cells[c]) continue;
            char text[16];
            std::snprintf(text, sizeof text, "%s%zu %04X", grid.empty() ? "" : ", ", c, cells[c]);
            grid += text;
        }
        RM_LOGI("online looks: the partner's copy here starts with %s (its costume's own until their grid comes)", grid.empty() ? "nothing" : grid.c_str());
    }
    s.cells = cells;
    s.cellsKnown = true;
    const online_grid_mirror::CopyActions a = s.watch.Observe(g->matchGeneration, v, now);
    if (a.clearBackCache) {
        const bool cleared = SafeStore<std::uintptr_t>(inv + re5::off::kInventoryBackGun, 0);
        RM_LOGI("online looks: the partner's copy's back gun named a record made anew (%08X): %s", static_cast<unsigned>(v.backCache),
                cleared ? "forgotten" : "NOT forgotten");
    }
    if (a.equipAgain) {
        s.equipAt = now + 0.3;
        s.equipCell = v.handsCell;
    }
    if (s.equipAt >= 0.0 && now >= s.equipAt) {
        const int cell = s.equipCell;
        s.equipAt = -1.0;
        // Still the cell in its hands, still a record there: the game's own change of weapon, as its stream calls it.
        const bool still = v.handsCell == cell && v.handsRecord != 0;
        const bool done = still && engine::Caps().equipCell && CallCopyEquip(copy, cell);
        if (still && s.lines < kGridMirrorLines) {
            ++s.lines;
            RM_LOGI("online looks: the partner's copy's hands take the new %04X of cell %d: %s", v.records[v.handsRecord], cell,
                    done ? "done" : "NOT done");
        }
    }
}

// ---- the backup partner's copy here (the guest's) ------------------------------------------------------------------------
// Josh's Backup at Lv 2 online (desk next-things-for-online, 2026-12-28): the host's game gives Sheva (or Jill) the caller's best
// gun and sends her new cell to this PC (mod.cpp DriveOnePartner: co-op message 0x11 from her network part, found here by her
// player number, the slot the heartbeat named). The receiving game makes the record anew in her copy's grid without telling its
// hands, as for the partner's copy: a new gun in the cell her hands hold goes to her hands (0x00B73B50 (cell, 0)), a back-gun
// cache naming a record made anew is forgotten. Her copy's grid changes are logged for her first seconds.
struct AllyCopyWatchState {
    online_grid_mirror::CopyWatch watch;
    std::array<std::uint16_t, online_grid_mirror::kCells> cells{};
    bool cellsKnown = false;
    int generation = -1;
    std::uintptr_t copy = 0;
    double since = 0.0;  // her copy first seen
    int lines = 0;
    double equipAt = -1.0;
    int equipCell = -1;
};
std::array<AllyCopyWatchState, 2> g_allyCopyWatch;  // as g_partners: 0 Sheva, 1 Jill
constexpr double kAllyCopyLogFor = 20.0;  // her copy's grid changes logged this long after she came
constexpr int kAllyCopyLines = 12;

void DriveAllyCopyWatch(double now) {
    if (!OnlineArenaOwnsMatch() || g->onlineWave.isHost || !g->match.inMatch || !engine::Caps().inventory) return;
    for (int which = 0; which < 2; ++which) {
        AllyCopyWatchState& s = g_allyCopyWatch[static_cast<std::size_t>(which)];
        const std::uintptr_t unit = g_partners[which].unit;
        // The host's partner here: added on its heartbeat's slot (GuestFollowsAlly), the network's (control 2).
        if (!PartnerOut(which) || !unit || g_onlineAllies[which].unit != unit || ReadOr<std::int32_t>(unit + re5::off::kPlayerControl, -1) != 2) continue;
        if (s.generation != g->matchGeneration || s.copy != unit) {
            s = AllyCopyWatchState{};
            s.generation = g->matchGeneration;
            s.copy = unit;
            s.since = now;
        }
        std::array<std::uint16_t, online_grid_mirror::kCells> cells{};
        const online_grid_mirror::CopyView v = ReadCopyView(unit, cells);
        if (s.cellsKnown && cells != s.cells && s.lines < kAllyCopyLines && now - s.since <= kAllyCopyLogFor) {
            std::string changes;
            for (std::size_t c = 0; c < cells.size(); ++c) {
                if (cells[c] == s.cells[c]) continue;
                char text[40];
                std::snprintf(text, sizeof text, "%s%zu %04X -> %04X", changes.empty() ? "" : ", ", c, s.cells[c], cells[c]);
                changes += text;
            }
            ++s.lines;
            RM_LOGI("online backup: guest: the host's %s here (slot %d): cell %s (the host's game sent it), her hands on cell %d", AllyName(which),
                    static_cast<int>(g_onlineAllies[which].slot), changes.c_str(), v.handsCell);
        } else if (!s.cellsKnown) {
            std::string grid;
            for (std::size_t c = 0; c < cells.size(); ++c) {
                if (!cells[c]) continue;
                char text[16];
                std::snprintf(text, sizeof text, "%s%zu %04X", grid.empty() ? "" : ", ", c, cells[c]);
                grid += text;
            }
            RM_LOGI("online backup: guest: the host's %s here (slot %d) starts with %s, her hands on cell %d", AllyName(which),
                    static_cast<int>(g_onlineAllies[which].slot), grid.empty() ? "nothing" : grid.c_str(), v.handsCell);
        }
        s.cells = cells;
        s.cellsKnown = true;
        const online_grid_mirror::CopyActions a = s.watch.Observe(g->matchGeneration, v, now);
        if (a.clearBackCache) {
            const bool cleared = SafeStore<std::uintptr_t>(unit + re5::off::kPlayerInventory + re5::off::kInventoryBackGun, 0);
            if (LevelLog("online_backup_back_gun"))  // ten a match: a game that writes it again each frame says it once
                RM_LOGI("online backup: guest: the host's %s's back gun named a record made anew (%08X): %s", AllyName(which),
                        static_cast<unsigned>(v.backCache), cleared ? "forgotten" : "NOT forgotten");
        }
        if (a.equipAgain) {
            s.equipAt = now + 0.3;
            s.equipCell = v.handsCell;
        }
        if (s.equipAt >= 0.0 && now >= s.equipAt) {
            const int cell = s.equipCell;
            s.equipAt = -1.0;
            const bool still = v.handsCell == cell && v.handsRecord != 0;
            const bool done = still && engine::Caps().equipCell && CallCopyEquip(unit, cell);
            if (still && s.lines < kAllyCopyLines) {
                ++s.lines;
                RM_LOGI("online backup: guest: the host's %s here takes the new %04X of cell %d in her hands: %s", AllyName(which),
                        v.records.count(v.handsRecord) ? v.records.at(v.handsRecord) : 0, cell, done ? "done" : "NOT done");
            }
        }
    }
}

// ---- each player's named guns in their mods' models ------------------------------------------------------------------------
// The masks as this run has heard them (UpdateModRedirects builds those guns' archives) and as the arena's heartbeat says now.
// g_onlineNamedSeen is declared with g_besideModels.
std::array<std::uint32_t, 2> g_onlineNamedNow{};

struct OnlineLookDress {
    int generation = -1;
    double scanAt = 0.0;
    bool heard = false;  // this match's heartbeat has said who holds which (until then the last arena's list is not used)
    int listLines = 0;
    std::map<std::uintptr_t, std::uintptr_t> worn;  // gun object -> the model put on it
    std::map<std::uintptr_t, double> retryAt;
    std::map<std::string, double> missSince;
    std::set<std::string> told, loadTried, loadedHere;
    std::map<std::string, std::uintptr_t> held;  // archives loaded here, held until the arena ends
    int lines = 0;
};
OnlineLookDress g_onlineLookDress;

void ReleaseOnlineLookArchives(OnlineLookDress& d, const char* why) {
    if (d.held.empty()) return;
    for (const auto& [id, archive] : d.held) engine::ReleaseResource(archive);
    RM_LOGI("online looks: %zu named gun archive(s) held here let go (%s)", d.held.size(), why);
    d.held.clear();
}

// A named gun's own archive loaded here once an arena (the finishes' way, FinishArchiveHere): a gun first held after the stage
// loaded (a reward taken between arenas reaches the guest's PC with the next arena's heartbeat).
void OnlineLookArchiveHere(OnlineLookDress& d, const std::string& id, const std::string& model) {
    const std::string archive = rm::gunmodel::BesideArchiveName(id);
    if (!resources::ArchiveFileThere(archive)) {
        RM_LOGW("online looks: %s: %s.arc is not in the game's archives; it shows as its base gun", id.c_str(), archive.c_str());
        return;
    }
    if (const std::uint64_t room = resourceheap::LargestFree(); room < kFinishLoadRoom) {
        RM_LOGW("online looks: %s: its archive not loaded here: the game's resource heap has %.1f MB in one piece (%.0f wanted); it shows "
                "as its base gun this arena", id.c_str(), static_cast<double>(room) / 1048576.0, static_cast<double>(kFinishLoadRoom) / 1048576.0);
        return;
    }
    bool loaded = false;
    const std::uintptr_t held = engine::ArchiveResource(("Image\\Archive\\" + archive).c_str(), loaded);
    if (held) {
        if (const auto h = d.held.find(id); h != d.held.end()) engine::ReleaseResource(h->second);
        d.held[id] = held;
        if (loaded) d.loadedHere.insert(id);
    }
    RM_LOGI("online looks: %s: its archive %s (%08X)%s; model %s", id.c_str(), held ? (loaded ? "loaded here" : "found in memory") : "could not be loaded",
            static_cast<unsigned>(held), held ? ", held until the arena ends" : "", model.c_str());
}

// The record of `item` in a player's grid (cells 0..8), 0 for none.
std::uintptr_t GridRecordOf(std::uintptr_t player, std::uint16_t item) {
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + static_cast<std::uintptr_t>(i) * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const auto cell = ReadOr<std::int32_t>(slot + re5::off::kSlotCell, -1);
        if (cell < 0 || cell >= online_grid_mirror::kCells) continue;
        if ((ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) & 0xFFFF) == item) return slot;
    }
    return 0;
}

void DriveNamedLooks(double now) {
    OnlineLookDress& d = g_onlineLookDress;
    if (d.generation != g->matchGeneration) {
        ReleaseOnlineLookArchives(d, "a new match");
        d = OnlineLookDress{};
        d.generation = g->matchGeneration;
        g_onlineNamedNow = {};  // a gun sold between arenas: its base gun's plain record is not dressed from the last list
    }
    if (!g->match.inMatch) ReleaseOnlineLookArchives(d, "the match is over");
    if (!OnlineLooksRun()) {
        g_onlineNamedSeen = {};
        g_onlineNamedNow = {};
        g_hostNamedMasks = {};
        return;
    }
    const auto hud = OnlineCombatHud();
    if (hud) d.heard = true;
    if (hud && hud->named != g_onlineNamedNow) {
        g_onlineNamedNow = hud->named;
        for (std::size_t seat = 0; seat < 2; ++seat) g_onlineNamedSeen[seat] |= hud->named[seat];
        std::string here;
        for (std::size_t seat = 0; seat < 2; ++seat) {
            for (const online_gun_looks::Held& h : online_gun_looks::HeldOf(*g->content, hud->named[seat])) {
                const bool found = g_modWeaponFiles.count(h.named->id) != 0;
                here += (here.empty() ? "" : "; ") + h.named->id + (found ? ": its mod is here" : ": its mod (" +
                        (h.named->mod ? h.named->mod->name : std::string("none")) + ") is not in this mods folder, its base gun's look");
            }
        }
        if (d.listLines < 10) {
            ++d.listLines;
            RM_LOGI("online looks: named guns now: host %s, guest %s%s%s", online_gun_looks::Names(*g->content, hud->named[0]).c_str(),
                    online_gun_looks::Names(*g->content, hud->named[1]).c_str(), here.empty() ? "" : " (", here.empty() ? "" : (here + ")").c_str());
        }
    }
    if (!d.heard || !OnlineArenaOwnsMatch() || !g->match.inMatch || !engine::Caps().models || !engine::Caps().inventory || now < d.scanAt) return;
    d.scanAt = now + 0.25;
    const int localSeat = g->onlineWave.isHost ? 0 : 1;
    for (const bool partner : {false, true}) {
        const int seat = partner ? 1 - localSeat : localSeat;
        const std::uintptr_t player = partner ? OnlinePartnerUnit() : engine::LocalPlayer();
        if (!player) continue;
        const char* whose = partner ? "the partner's" : "your";
        for (const online_gun_looks::Held& h : online_gun_looks::HeldOf(*g->content, g_onlineNamedNow[static_cast<std::size_t>(seat)])) {
            const std::string& id = h.named->id;
            const auto model = g_besideModels.find(id);
            if (model == g_besideModels.end() || model->second.empty()) continue;  // no mod here, or its archive not built yet
            // Its record's item (the Thunderclap's is the launcher's 0x010C, not its rounds' 0x0125).
            const std::uintptr_t record = GridRecordOf(player, h.record);
            const std::uintptr_t unit = record ? ReadOr<std::uintptr_t>(record + re5::off::kSlotUnit, 0) : 0;
            if (!unit) continue;
            const auto wearing = ReadOr<std::uintptr_t>(unit + re5::addr::kUnitModel, 0);
            if (!wearing) continue;
            if (const auto w = d.worn.find(unit); w != d.worn.end() && w->second == wearing) continue;
            if (const auto r = d.retryAt.find(unit); r != d.retryAt.end() && now < r->second) continue;
            if (d.worn.count(unit) != 0 && d.lines < kBesideDressLines) {
                ++d.lines;
                RM_LOGI("online looks: %s %s (object %08X) wears %s again: its own goes back on", whose, id.c_str(), static_cast<unsigned>(unit),
                        ModelPathOf(wearing).c_str());
            }
            const std::uintptr_t own = engine::LoadedModel(model->second.c_str());
            if (!own) {
                d.retryAt[unit] = now + 1.0;
                if (d.told.insert("miss:" + id).second)
                    RM_LOGI("online looks: %s's model %s is not in memory yet; %s gun looks like its base gun until it is", id.c_str(),
                            model->second.c_str(), whose);
                const double since = d.missSince.emplace(id, now).first->second;
                if (now - since >= kFinishArchiveWait && d.loadTried.insert(id).second) {
                    OnlineLookArchiveHere(d, id, model->second);
                    d.retryAt[unit] = now;
                }
                continue;
            }
            const bool on = wearing == own || engine::SetModel(unit, own);
            engine::ReleaseResource(own);
            if (on) {
                d.worn[unit] = ReadOr<std::uintptr_t>(unit + re5::addr::kUnitModel, 0);
                if (d.told.insert(std::string(partner ? "p:" : "l:") + id).second)
                    RM_LOGI("online looks: %s %s wears its mod's model (%s; record %08X, cell %d, object %08X)", whose, id.c_str(), model->second.c_str(),
                            static_cast<unsigned>(record), ReadOr<std::int32_t>(record + re5::off::kSlotCell, -1), static_cast<unsigned>(unit));
            } else {
                d.retryAt[unit] = now + 1.0;
                if (d.lines < kBesideDressLines) {
                    ++d.lines;
                    RM_LOGW("online looks: %s %s's model could not be put on its object %08X", whose, id.c_str(), static_cast<unsigned>(unit));
                }
            }
        }
    }
}

void DriveOnlineGunLooks(double now) {
    DriveGridMirror(now);
    DriveCopyWatch(now);
    DriveAllyCopyWatch(now);
    DriveNamedLooks(now);
}
