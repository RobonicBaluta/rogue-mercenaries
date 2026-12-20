// Guns on the cells the hand reaches ("Weapons where your hand is", 2026-12-20; gun_cells.h has the rules and the user's
// words): each player's bag is watched every tick. The bag a run starts with is laid out once, as its loadout, its supply
// perks and its build's own weapons come in; what comes in later (a chest, the shop, a reward, a drop, a stop, the storage)
// finds its place once it is there. Only the record's cell changes (+0x18, as ORGANIZE does it) and the two cells the game
// keeps of the hands; no record is made, emptied or put in the hands. Solo and split screen each player by what they play
// with; online each PC its own player, in the fight only (what either PC checks of the other's bag is checked between the
// arenas), and only while their copy of this player can be told (online_grid_mirror.h): the stream names the hands by their
// cell alone, so a copy that does not know the move would show another gun or none. Every move is said in the log, lines
// beginning "gun cells:".

void HurryGridMirror();  // online_gun_looks.inc

// What each player pressed last: their pad's buttons (solo and online any pad's) or, with the game's window in front, the
// keys of the fight and the menus. The mouse alone says nothing: a trackpad or a nudge is not a keyboard.
std::array<guncells::Device, 2> g_handDevices;

void WatchHandDevices(double now) {
    const bool split = g->run->HasActiveRun() && g->run->SeatCount() > 1;
    bool key = false;
    if (GetForegroundWindow() == overlay::WindowHandle()) {
        for (const int vk : {static_cast<int>('W'), static_cast<int>('A'), static_cast<int>('S'), static_cast<int>('D'),
                             static_cast<int>('1'), static_cast<int>('2'), static_cast<int>('3'), static_cast<int>('4'),
                             static_cast<int>('5'), static_cast<int>('6'), static_cast<int>('7'), static_cast<int>('8'),
                             static_cast<int>('9'), static_cast<int>('E'), static_cast<int>('F'), static_cast<int>('Q'),
                             static_cast<int>('R'), VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_SPACE}) {
            if (GetAsyncKeyState(vk) & 0x8000) {
                key = true;
                break;
            }
        }
    }
    for (int seat = 0; seat < static_cast<int>(g_handDevices.size()); ++seat) {
        guncells::Device& d = g_handDevices[static_cast<std::size_t>(seat)];
        if (key && seat == KeyboardSeat()) d.keyAt = now;
        for (int user = 0; user < 4; ++user) {
            // When its buttons last changed (WatchLobbyPads, just before): one that is stuck says nothing.
            const double at = g_padActivityAt[static_cast<std::size_t>(user)];
            if ((split ? user == PadUserOfSeat(seat) : seat == 0) && at > d.padAt) d.padAt = at;
        }
    }
    // A pad the game reads without XInput: player 1's.
    static std::uint32_t lastJoy = 0;
    std::uint32_t joy = 0;
    for (int b = 0; b < 32; ++b) {
        if (RawJoySeen() && RawJoyButton(b)) joy |= 1u << b;
    }
    if (joy != lastJoy && !split) g_handDevices[0].padAt = now;
    lastJoy = joy;
}

// The cells this player's new guns go to.
guncells::Hands SeatHands() {
    const int seat = g_adapterSeat == 1 ? 1 : 0;
    const int mode = g->settings.gunsGoTo;
    if (g->run->SeatCount() > 1) {
        // Who has the keyboard is known when player 2 has it, or player 1 no pad; the other one has a pad, though the mod may
        // not see it (the game reads some another way, coop_pads.h). Else player 1's is what they pressed last.
        if (seat == 1 || KeyboardSeat() == 1) {
            return guncells::HandsFor(mode, seat == KeyboardSeat() ? guncells::Hands::Keys : guncells::Hands::Pad);
        }
        if (PadUserOfSeat(0) < 0) return guncells::HandsFor(mode, guncells::Hands::Keys);
        return guncells::HandsFor(mode, guncells::HandsOf(g_handDevices[0], true));
    }
    bool pad = false;
    for (int user = 0; user < 4; ++user) pad = pad || XInputConnected(user);
    return guncells::HandsFor(mode, guncells::HandsOf(g_handDevices[0], pad));
}

// One player's bag as the mod watches it.
struct GunCellsSeat {
    std::string run;        // the run it is of
    int laidOut = -1;       // the match whose grid is the run's (until then it holds the game's own loadout)
    std::uintptr_t player = 0;
    guncells::Book book;
    guncells::Look next;    // how to look the next time
    bool start = false;     // the bag the run starts with is still coming in
    bool startLaid = false;
    std::uintptr_t startFirst = 0;  // the record it has on the hand's first cell
    guncells::Hands startHands = guncells::Hands::Pad;  // laid out for: a start's bag keeps to it while it comes in
    double startSince = 0.0, startChanged = 0.0;
    std::vector<std::pair<std::uintptr_t, std::uint32_t>> startBag;  // what was in it when it was last laid out
    double waitSince = -1.0;  // the hands' cell is not their gun's: since when
    int partnerTold = -1;     // online: the match whose log says the partner's copy cannot be told
};
std::array<GunCellsSeat, 2> g_gunCells;
GunCellsSeat& SeatGunCells() { return g_gunCells[g_adapterSeat == 1 ? 1 : 0]; }

constexpr const char* kOnlineGunCells = "online ";  // an online run's name here, before its first arena's epoch
constexpr double kStartBagQuiet = 1.0;  // nothing more came in this long: the start's bag is complete
constexpr double kStartBagMost = 25.0;  // a gun that never comes (the swaps below give up after 20 s)

// The cells the player had put things in themselves, each seat's, as the run taken up again was saved (AdapterResumeState).
struct GunCellsKept {
    std::string run;
    std::array<unsigned, 2> cells{};
};
GunCellsKept g_gunCellsKept;
std::array<unsigned, 2> GunCellsOwn() {
    std::array<unsigned, 2> cells{};
    for (std::size_t seat = 0; seat < cells.size(); ++seat) {
        if (!g->run->HasActiveRun()) break;
        const std::string& run = g->run->state().run_id;
        if (g_gunCells[seat].run == run) cells[seat] = g_gunCells[seat].book.OwnCells();
        else if (g_gunCellsKept.run == run) cells[seat] = g_gunCellsKept.cells[seat];  // taken up again, not laid out yet
    }
    return cells;
}
void KeepGunCells(const std::string& run, std::array<unsigned, 2> cells) { g_gunCellsKept = {run, cells}; }

guncells::Kind GunCellsKind(std::uint32_t item) {
    if (give_guard::Throwable(item) || weaponsrule::IsThrown(item)) return guncells::Kind::Throw;
    return RuleItem(item).gun ? guncells::Kind::Gun : guncells::Kind::Other;
}

// Gone from the bag only until the arena's end: a stop's weapons rule has it, or is about to (it waits for the hands to let go).
bool GunCellsHeldAway(std::uint32_t item) {
    const auto& inHands = SeatWeaponsRule().inHands;
    return WeaponsRuleHolds(item) ||
           std::any_of(inHands.begin(), inHands.end(), [&](const auto& e) { return RecordItemId(e.second.what.id) == item; });
}

// This player's bag now: what the book reads, the record in the hands, and whether one is held out to the partner or on its way.
struct GunCellsBag {
    std::vector<guncells::Seen> seen;
    std::uintptr_t held = 0;
    int heldCell = -1;
    bool exchanging = false;
};
GunCellsBag ReadGunCells(std::uintptr_t player) {
    GunCellsBag bag;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const int cell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        const int state = ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0);
        if (state == 1) {
            bag.held = slot;
            bag.heldCell = cell;
        }
        bag.exchanging = bag.exchanging || state == 3 || state == 4;
        if (cell < 0 || cell >= kGridCells) continue;
        const std::uint32_t item = SlotItemId(slot);
        bag.seen.push_back({slot, item, GunCellsKind(item), cell});
    }
    return bag;
}

void GunCellsLaidOut(bool start) {
    if (InRogueOnlineMatch() || !g->run->HasActiveRun()) return;  // online: DriveGunCells, as the arena goes active
    GunCellsSeat& st = SeatGunCells();
    const std::string& run = g->run->state().run_id;
    if (start || st.run != run) {
        st = {};
        st.run = run;
        st.start = start;
        st.startSince = st.startChanged = Now();
        if (const auto player = engine::LocalPlayer(); !start && player) {
            // A run taken up again: its bag is as it was left. Read now, before a stop's weapons rule takes its part of it away.
            guncells::Look look;
            look.adopt = true;
            if (g_gunCellsKept.run == run) look.kept = g_gunCellsKept.cells[g_adapterSeat == 1 ? 1 : 0];
            (void)st.book.Update(ReadGunCells(player).seen, look, GunCellsHeldAway);
        }
    } else if (st.laidOut != g->matchGeneration) {
        st.start = false;  // another match: what the run started with has had its time
    }
    st.laidOut = g->matchGeneration;
    st.next.rebuilt = true;
    if (start) SyncHandCell();  // as a carried layout does: the loadout's strip may leave it on the cell of a gun that went
}
void GunCellsByHand() { SeatGunCells().next.byHand = true; }
void GunCellsHand(int cell) {
    if (cell >= 0 && cell < guncells::kCells) SeatGunCells().next.hand[static_cast<std::size_t>(cell)] = true;
}

// The start's bag still changes by itself: the costume's gun about to go for a supply perk's (SettleStartingGunSwaps), or for
// the build's own weapons (DriveOnlyBuildWeapons).
bool StartBagSettling() {
    const rm::RunController& run = *g->run;
    if (InRogueOnlineMatch() || !run.HasActiveRun()) return false;
    const int seat = g_adapterSeat == 1 ? 1 : 0;
    for (const StartGunSwap& s : g_startGunSwaps) {
        if (s.seat == seat && s.runId == run.state().run_id) return true;
    }
    if (run.SeatCount() > 1 || !run.state().character.build.only_build_weapons ||
        !rmre5::BuildPassRuns(run.state().character.tester_only, g->matchGeneration, g_buildStartGeneration)) return false;
    return g_onlyBuild.generation != g->matchGeneration || !g_onlyBuild.done;
}

// Whether the cells can change now: not in the middle of a weapon change, the knife, an item or a swap with the partner, whose
// actions keep a cell of their own. Between the arenas the world stands still and the match is left: as ORGANIZE moves them.
bool GunCellsCalm(GunCellsSeat& st, std::uintptr_t player, int heldCell, bool exchanging, double now) {
    const double waited = std::exchange(st.waitSince, -1.0);  // counts on only while nothing else is in the way
    if (exchanging) return false;
    if (!InRogueOnlineMatch()) {
        const bool paused = GamePaused();
        if (g->run->phase() != rm::Phase::ArenaActive && paused) return true;
        if (paused) return false;
    }
    if (guncells::HandsBusy(engine::CurrentActionName(player)) &&
        !(ReadOr<std::uint32_t>(player + re5::off::kPlayerActionFlags, 0) & re5::off::kActionDone)) return false;
    // The hands' cell names another than their gun's: a change is on its way (or the game left it so: SyncHandCell rights it).
    const int hands = ReadOr<std::int32_t>(player + re5::off::kPlayerWeaponCell, -1);
    if (heldCell >= 0 && heldCell < kGridCells && hands != heldCell) {
        if (waited >= 0.0 && now - waited >= 3.0) return true;
        st.waitSince = waited >= 0.0 ? waited : now;
        return false;
    }
    return true;
}

// The book's things to `cells`: all of them or none. The cells the game keeps of the hands go along.
bool MoveGunCells(GunCellsSeat& st, std::uintptr_t player, const std::vector<int>& cells, const char* why, guncells::Hands hands) {
    const std::vector<int> was = guncells::CellsOf(st.book);
    if (cells.size() != was.size() || !guncells::Sound(st.book, cells)) return false;
    std::string text;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const guncells::Known& k = st.book.things[i];
        if (k.away || cells[i] == was[i]) continue;
        if (ReadOr<std::uint8_t>(k.record + re5::off::kSlotValid, 0) != 1 || SlotItemId(k.record) != k.item ||
            ReadOr<std::int32_t>(k.record + kSlotCell, -1) != was[i]) return false;
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%s%04X cell %d -> %d", text.empty() ? "" : ", ", k.item, was[i] + 1, cells[i] + 1);
        text += buf;
    }
    if (!text.empty()) {
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const guncells::Known& k = st.book.things[i];
            if (k.away || cells[i] == was[i] || SafeStore<std::int32_t>(k.record + kSlotCell, cells[i])) continue;
            for (std::size_t j = 0; j < i; ++j) {
                if (!st.book.things[j].away && cells[j] != was[j]) SafeStore<std::int32_t>(st.book.things[j].record + kSlotCell, was[j]);
            }
            RM_LOGW("gun cells: player %d: %s could not be written; the bag is as it was", g_adapterSeat + 1, text.c_str());
            return false;
        }
        for (const std::size_t at : {re5::off::kPlayerWeaponCell, re5::off::kPlayerReturnCell}) {
            const int cell = ReadOr<std::int32_t>(player + at, -1);
            const int to = cell >= 0 && cell < kGridCells ? guncells::WentTo(st.book, was, cells, cell) : cell;
            if (to != cell) SafeStore<std::int32_t>(player + at, to);
        }
        // The hands' weapon change ORGANIZE owes to the next fight (DriveStanceFix).
        if (g_stanceFix.player == player && g_stanceFix.cell >= 0 && g_stanceFix.cell < kGridCells) {
            g_stanceFix.cell = guncells::WentTo(st.book, was, cells, g_stanceFix.cell);
        }
        SyncHandCell();
        if (InRogueOnlineMatch()) HurryGridMirror();
    }
    std::string stays;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const guncells::Known& k = st.book.things[i];
        if (k.away || !k.fresh || cells[i] != was[i]) continue;
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%s%04X in cell %d", stays.empty() ? "" : ", ", k.item, cells[i] + 1);
        stays += buf;
    }
    RM_LOGI("gun cells: player %d (%s, %s): %s: %s%s%s", g_adapterSeat + 1, guncells::HandsName(hands), guncells::Key(g->settings.gunsGoTo), why,
            text.empty() ? "nothing to move" : text.c_str(), stays.empty() ? "" : "; stays: ", stays.c_str());
    st.book.Placed(cells);
    return true;
}

// Each player in turn (ForEachSeatTurn), after everything that hands out things this tick.
void DriveGunCells(double now) {
    GunCellsSeat& st = SeatGunCells();
    // A run left (suspended, over): taken up again it is adopted as its save has it. An online run's matches have their
    // loads between them: its book stays till another one starts.
    if (!g->run->HasActiveRun() && !st.run.empty() && st.run.rfind(kOnlineGunCells, 0) != 0) g_gunCells = {};
    const auto player = engine::LocalPlayer();
    if (!g->match.inMatch || !player || !engine::Caps().inventory) return;
    bool moves = true;
    if (InRogueOnlineMatch()) {
        if (!OnlineArenaOwnsMatch() || !g_onlineStageStartup || !g_onlineStageStartup->firstEpoch) return;
        const auto& startup = *g_onlineStageStartup;
        const auto& wave = g->onlineWave;
        if (startup.generation != g->matchGeneration || startup.owner != player) return;
        const std::string run = kOnlineGunCells + std::to_string(startup.firstEpoch);
        // Only once the arena is under way: until then the start checks this PC's grid (online_startup::HoldsOwnGrid).
        if (wave.displayPhase == 1) {
            if (st.run != run) {
                st = {};
                st.run = run;
                st.start = startup.continuedArena == 0;
                st.next.adopt = !st.start;
                st.startSince = st.startChanged = now;
            }
            if (st.laidOut != g->matchGeneration || st.player != player) {
                if (st.laidOut >= 0 && st.laidOut != g->matchGeneration) st.start = false;  // another arena: no longer the start's bag
                st.laidOut = g->matchGeneration;
                st.player = player;
                st.next.rebuilt = true;
            }
        } else {
            // Between the arenas it only looks: what the player moves in ORGANIZE is theirs, what comes in waits for the fight.
            if (wave.displayPhase != 2 || st.run != run || st.laidOut != g->matchGeneration || st.player != player) return;
            moves = false;
        }
    } else {
        rm::RunController& run = *g->run;
        if (!run.HasActiveRun() || st.run != run.state().run_id || st.laidOut != g->matchGeneration || InventoryPending() ||
            g->transition.pending || RunInItemBox() || ItemBoxOpen()) return;
    }

    const GunCellsBag inBag = ReadGunCells(player);
    const bool off = guncells::Clamp(g->settings.gunsGoTo) == guncells::kOff;
    guncells::Look look = std::exchange(st.next, {});
    look.adopt = look.adopt || off;
    const bool moved = st.book.Update(inBag.seen, look, GunCellsHeldAway);
    if (off || (moved && (st.startLaid || !moves))) st.start = false;  // the player has their hands on it: the bag is theirs
    // The bag open (ORGANIZE remembers the cell picked up), or MUSIC, which View opens over it: what came in waits.
    if (off || !moves || ItemScreenOpen() || matchui::Showing(nativemenu::ScreenId::MatchOrganize) ||
        matchui::Showing(nativemenu::ScreenId::Music) || matchui::Showing(nativemenu::ScreenId::Jukebox)) {
        st.waitSince = -1.0;
        return;
    }
    if (InRogueOnlineMatch() && (!OnlinePartnerUnit() || !engine::Caps().coopSendRecord)) {
        if (st.partnerTold != g->matchGeneration && (st.start || st.book.Waiting())) {
            st.partnerTold = g->matchGeneration;
            RM_LOGI("gun cells: player %d: online the bag stays as it is until the partner's copy of you can be told (their player on this "
                    "PC %08X)", g_adapterSeat + 1, static_cast<unsigned>(OnlinePartnerUnit()));
        }
        return;
    }

    if (st.start) {
        std::vector<std::pair<std::uintptr_t, std::uint32_t>> bag;
        for (const guncells::Known& k : st.book.things) bag.emplace_back(k.record, k.item);
        std::sort(bag.begin(), bag.end());
        if (!st.startLaid || bag != st.startBag) {
            if (!GunCellsCalm(st, player, inBag.heldCell, inBag.exchanging, now)) return;
            if (!st.startLaid) st.startHands = SeatHands();
            const std::uintptr_t first = guncells::FirstInHand(st.book, inBag.held, st.startFirst);
            if (MoveGunCells(st, player, guncells::StartLayout(st.book, first, st.startHands), "the bag the run starts with", st.startHands)) {
                st.startLaid = true;
                st.startFirst = first;
                st.startBag = std::move(bag);
                st.startChanged = now;
            }
        }
        if (st.startLaid && ((now - st.startChanged >= kStartBagQuiet && !StartBagSettling()) || now - st.startSince >= kStartBagMost)) {
            st.start = false;
        }
        return;
    }
    if (!st.book.Waiting()) {
        st.waitSince = -1.0;
        return;
    }
    if (!GunCellsCalm(st, player, inBag.heldCell, inBag.exchanging, now)) return;
    const guncells::Hands hands = SeatHands();
    (void)MoveGunCells(st, player, guncells::PlaceFresh(st.book, hands), "came in", hands);
}
