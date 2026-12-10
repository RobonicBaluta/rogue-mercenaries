// Shared live guards for the online run adapter.
bool OnlineArenaOwnsMatch() {
    const auto& arena = g->onlineWave;
    return g->match.inMatch && arena.exchangeArmed && arena.ownsMatch && !arena.disabled && arena.displayPhase != 3;
}

// The drops of an online arena (2026-12-10). Online arenas never pass ArenaBegan, which sets offline's drop rules: neither PC
// logged a "world: drops" line in the 2026-12-09 sessions, so each pickup was the game's own choice, made for the guns its copy
// of the other player holds (their costume's own loadout: online_drops.h), and an offline run's rules from before would have
// stayed. Each online arena takes the own-ammo rule alone (PartnerAmmoSwap acts online), once a match, on both PCs.
void DriveOnlineDrops() {
    static int generation = -1;
    if (!OnlineArenaOwnsMatch() || generation == g->matchGeneration) return;
    generation = g->matchGeneration;
    world::DropRules drops;
    drops.ownAmmo = &PartnerAmmoSwap;
    world::SetDropRules(drops);
    RM_LOGI("online drops: arena %d: ammo none of this player's guns takes is picked up as ammo for theirs", g->onlineWave.arenaNumber);
}

std::optional<OnlineEnemyList> ReadOnlineArenaEnemyList() {
    std::uintptr_t manager = 0;
    if (!engine::Caps().enemies || !SafeRead(re5::addr::kSEnemyInstance, manager)) return std::nullopt;
    return ReadOnlineEnemyList(manager,
        [](std::uintptr_t ptr, std::uint32_t& count) { return SafeRead(ptr + re5::off::kSEnemyCount, count); },
        [](std::uintptr_t ptr, std::uintptr_t& array) { return SafeRead(ptr + re5::off::kSEnemyArray, array); });
}

std::optional<std::vector<std::uintptr_t>> ReadOnlineArenaUnits() {
    const auto list = ReadOnlineArenaEnemyList();
    if (!list) return std::nullopt;
    std::vector<std::uintptr_t> units(list->count);
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!SafeRead(list->array + i * sizeof(std::uintptr_t), units[i])) return std::nullopt;
    }
    const auto check = ReadOnlineArenaEnemyList();
    if (!check || check->array != list->array || check->count != list->count) return std::nullopt;
    return units;
}
