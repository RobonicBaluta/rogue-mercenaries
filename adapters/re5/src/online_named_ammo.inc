// ---- The named guns' own records online (online_named_ammo.h; 2026-12-22, card E) --------------------------------------------
// This PC's player's Striker (its magazine's rounds more) and Chicago Typewriter (never runs out), from the heartbeat's mask of
// their named guns. Only while the arena's fight is on and the bag is the player's (OnlineBagIsPlayers): the maximum raised four
// times a second (SyncGunMax, whose RecordMagazineBonus asks OnlineNamedMagazine online), the gun in hand each tick. Every line
// begins "named: online". Included by mod.cpp after online_gun_looks.inc.

struct OnlineNamedAmmo {
    std::uint64_t run = 0;  // the online run's first arena epoch: its players' named guns are known for all of it
    int generation = -1;
    std::uint32_t mask = ~0u;
    std::map<std::uint16_t, online_named_ammo::Own> own;  // by the record's game item
    std::map<std::uint16_t, online_named_ammo::Own> left;  // those whose rounds more are no longer this player's (Shrunk)
    std::uintptr_t slot = 0;
    std::uint32_t item = 0;
    int count = -1;
    double nextScan = 0.0;
    bool fullLogged = false;
};
OnlineNamedAmmo g_onlineNamedAmmo;

// The rounds more in the magazine of this PC's player's named gun of that game item (the Striker's 8); 0 none, or not online.
int OnlineNamedMagazine(std::uint32_t item) {
    const auto& a = g_onlineNamedAmmo;
    if (!a.run || !g_onlineStageStartup || g_onlineStageStartup->firstEpoch != a.run) return 0;
    const auto it = a.own.find(static_cast<std::uint16_t>(item & 0xFFFF));
    return it != a.own.end() ? it->second.magazine : 0;
}

// Whether this PC's player's named gun of that game item never runs out (the Chicago Typewriter); false none, or not online.
bool OnlineNamedInfinite(std::uint32_t item) {
    const auto& a = g_onlineNamedAmmo;
    if (!a.run || !g_onlineStageStartup || g_onlineStageStartup->firstEpoch != a.run) return false;
    const auto it = a.own.find(static_cast<std::uint16_t>(item & 0xFFFF));
    return it != a.own.end() && it->second.infinite;
}

// Our own write to the gun in hand's magazine (a kill's round, RefillHeldRounds; a kill's refill, RefillHeldGun; Twin Fury's
// reload from the grid, ReloadHeldGunFromGrid; the host's headshot rounds, DriveGuestRounds):
// the count it rose to is no reload of the game's, so no rounds more after it.
void NoteNamedCountWritten(std::uintptr_t slot, int count) {
    auto& a = g_onlineNamedAmmo;
    if (slot && slot == a.slot && a.count >= 0) a.count = count;
}

void DriveOnlineNamedAmmo(double now) {
    auto& a = g_onlineNamedAmmo;
    const std::uint64_t run = g_onlineStageStartup ? g_onlineStageStartup->firstEpoch : 0;
    if (run != a.run) {
        a = OnlineNamedAmmo{};
        a.run = run;
    }
    if (a.generation != g->matchGeneration) {
        a.generation = g->matchGeneration;
        a.slot = 0;
        a.item = 0;
        a.count = -1;
        a.fullLogged = false;
    }
    if (!run || !IsOnlineMercenaries() || !g->content) return;
    if (const auto hud = OnlineCombatHud()) {
        const std::uint32_t mask = hud->named[g->onlineWave.isHost ? 0 : 1];
        if (mask != a.mask) {
            const bool had = !a.own.empty();
            a.mask = mask;
            auto before = std::move(a.own);
            a.own = online_named_ammo::OwnOf(*g->content, mask);
            // A gun's rounds more given by a mask out of date (the shop's SyncGunMax, between arenas): back to its own.
            for (const auto& [item, own] : online_named_ammo::Shrunk(before, a.own)) a.left[item] = own;
            std::string names;
            for (const online_gun_looks::Held& h : online_gun_looks::HeldOf(*g->content, mask)) {
                const auto it = a.own.find(h.item);
                if (it == a.own.end()) continue;
                names += (names.empty() ? "" : "; ") + h.named->id + Fmt(" (%04X", h.item) +
                         (it->second.magazine > 0 ? Fmt(": %d rounds more", it->second.magazine) : std::string()) +
                         (it->second.infinite ? ": never runs out" : "") + ")";
            }
            if (had || !a.own.empty())
                RM_LOGI("named: online %s: this player's named guns on their own records: %s", g->onlineWave.isHost ? "host" : "guest",
                        names.empty() ? "none" : names.c_str());
        }
    }
    if ((a.own.empty() && a.left.empty()) || !OnlineBagIsPlayers() || !engine::Caps().inventory) {
        a.count = -1;
        return;
    }
    if (!a.left.empty() && engine::Caps().weaponLevels) {
        for (const GridCell& c : ReadGrid()) {
            if (!c.record || !a.left.count(static_cast<std::uint16_t>(c.id & 0xFFFF))) continue;
            SyncGunMax(c);  // its maximum without them (RecordMagazineBonus asks OnlineNamedMagazine)
            const int max = ReadOr<std::int32_t>(c.record + re5::off::kSlotMax, 0);
            const int count = ReadOr<std::int32_t>(c.record + re5::off::kSlotCount, -1);
            if (max > 1 && count > max && SafeStore<std::int32_t>(c.record + re5::off::kSlotCount, max))
                RM_LOGI("named: online: %04X is no named gun of this player's: its magazine back to %d (was %d)", c.id, max, count);
        }
        a.left.clear();
    }
    if (a.own.empty()) {
        a.count = -1;
        return;
    }
    // The magazine's maximum with its rounds more (as solo's: the game's reload fills to the table's size, the rest below).
    if (now >= a.nextScan && engine::Caps().weaponLevels) {
        a.nextScan = now + 0.25;
        for (const GridCell& c : ReadGrid()) {
            if (!c.record) continue;
            const auto it = a.own.find(static_cast<std::uint16_t>(c.id & 0xFFFF));
            if (it != a.own.end() && it->second.magazine > 0) SyncGunMax(c);
        }
    }
    // The gun in hand.
    const std::uintptr_t slot = EquippedGunSlot();
    const std::uint32_t raw = slot ? ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) : 0;
    const auto it = slot ? a.own.find(static_cast<std::uint16_t>(raw & 0xFFFF)) : a.own.end();
    const int count = slot ? ReadOr<std::int32_t>(slot + re5::off::kSlotCount, -1) : -1;
    if (it == a.own.end()) {
        a.slot = slot;
        a.item = raw;
        a.count = count;
        return;
    }
    const int max = ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0);
    if (it->second.infinite) {
        if (const int more = online_named_ammo::Refill(count, max); more > 0 && SafeStore<std::int32_t>(slot + re5::off::kSlotCount, count + more)) {
            if (!std::exchange(a.fullLogged, true))
                RM_LOGI("named: online: %04X never runs out: its magazine kept full (%d of %d)", raw & 0xFFFF, count + more, max);
        }
        a.slot = slot;
        a.item = raw;
        a.count = ReadOr<std::int32_t>(slot + re5::off::kSlotCount, -1);
        return;
    }
    if (slot != a.slot || raw != a.item) {
        a.slot = slot;
        a.item = raw;
        a.count = count;
        return;
    }
    const int bonus = it->second.magazine;
    if (const int more = online_named_ammo::BonusAfterReload(a.count, count, max, bonus); more > 0) {
        const int got = TakeAmmo(HeldAmmoItem(), more);
        if (got > 0) SafeStore<std::int32_t>(slot + re5::off::kSlotCount, count + got);
        if (LevelLog("online_named_magazine"))
            RM_LOGI("named: online: %04X reloaded to %d, +%d of its %d rounds more (from the bag)", raw & 0xFFFF, count, got, bonus);
        a.count = count + std::max(0, got);
        return;
    }
    a.count = count;
}
