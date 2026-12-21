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

// The loaded campaign room's own units (online_room_units.h), on both PCs; each logged once as it is taken.
std::string OnlineUnitText(std::uintptr_t unit) {
    const std::string cls = engine::ClassName(unit);
    const auto hp = engine::ReadHp(unit);
    return Fmt("%s %08X (health %s, id %u, at %.0f %.0f %.0f)", cls.empty() ? "unknown" : cls.c_str(), static_cast<unsigned>(unit),
               hp ? Fmt("%d/%d", hp->hp, hp->max).c_str() : "unread",
               static_cast<unsigned>(ReadOr<std::uint32_t>(unit + 0xD80, 0) & 0xFFFFu), ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f),
               ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f));
}

void LookAtOnlineRoom() {
    if (!g->match.inMatch || !IsOnlineMercenaries()) return;
    const auto units = ReadOnlineArenaUnits();
    if (!units) return;
    const int stage = host::OnlineStageKey();
    // While a travel waits for the new match's arena, the last arena's phase is still shown.
    const bool began = !OnlineMapTravelOn() && g->onlineWave.generation == g->matchGeneration &&
                       (g->onlineWave.displayPhase == 1 || g->onlineWave.displayPhase == 2);
    for (const std::uintptr_t unit : g_onlineRoomUnits.Look(g->matchGeneration, online_maps::IsCampaign(stage), began, *units))
        RM_LOGI("online room: %s is %s's own: the arena does not wait for it", OnlineUnitText(unit).c_str(), online_maps::Name(stage));
}
