// Shared live guards for the online run adapter.
bool OnlineArenaOwnsMatch() {
    const auto& arena = g->onlineWave;
    return g->match.inMatch && arena.exchangeArmed && arena.ownsMatch && !arena.disabled && arena.displayPhase != 3;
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
