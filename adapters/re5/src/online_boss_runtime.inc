// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads the
// boss's own stage on both PCs, with its phases, adds and holds as in solo"; "A boss the guest's PC doesn't see moving within
// 15 s turns into that arena's champion fight, and both logs say so"). Included by mod.cpp before the online arena's startup
// and combat; the pure rules are online_bosses.h. Every step logs one line beginning "online boss:".

// The boss arenas an online run plans (HostSession::SetBosses): with Settings::onlineBosses (a test build's TEST BUILD row or
// adapter.json online_bosses; the public packages leave it off) and campaign areas reachable (a boss arena is its own
// campaign stage: campaign_arenas and the stage override), the bosses made to work online; else none, every boss arena a
// champion fight as before.
std::vector<int> OnlineBossStages() {
    if (!g->settings.onlineBosses || !g->settings.campaignArenas || !host::Available() || !g->content) return {};
    return online_bosses::SupportedStages();
}

// A class the online director may ask for in a boss arena: a planned boss's own, and the champion fight it falls back to.
bool OnlineBossClass(const std::string& cls) {
    const auto stages = OnlineBossStages();
    if (stages.empty()) return false;
    if (cls == online_bosses::kFallbackChampion || cls == online_bosses::kFallbackAdd) return true;
    for (const int stage : stages) {
        const rm::MapDef* map = g->content->FindMapByStage(stage);
        if (map && map->boss && map->boss->unit_class == cls) return true;
    }
    return false;
}

// The boss arena this machine's online match plays, if an online run fights its boss there (either machine: the guest's
// stage is its host's).
const rm::MapDef* OnlineBossMap() {
    const int stage = host::OnlineStageKey();
    if (!online_bosses::SupportedOnline(stage) || !g->content) return nullptr;
    const rm::MapDef* map = g->content->FindMapByStage(stage);
    return map && map->boss ? map : nullptr;
}

// The host's online boss while its arena fights it: solo's Uroboros release, scripted-kill and hold rules act on it
// (WakeUroborosUnit, TameBossKills, ReleaseBossHolds).
std::uintptr_t g_onlineBossUnit = 0;
int g_onlineBossGeneration = -1;  // the match it was spawned in: a unit of an ended match is never acted on
std::uintptr_t OnlineBossUnit() {
    return g->match.inMatch && g->onlineWave.isHost && g_onlineBossGeneration == g->matchGeneration ? g_onlineBossUnit : 0;
}

// The host's boss fight in its online arena (OnlineStageCombat::boss; reset with the arena).
struct OnlineBossFight {
    std::uintptr_t unit = 0;
    std::uint64_t ticket = 0;
    std::uint16_t id = 0;
    int hp = 0;  // the health it takes as it settles
    double spawnedAt = 0.0;
    std::string cls, name;
    online_bosses::SightCheck sight;
    bool beaten = false, fellBack = false;

    void Spawned(std::uintptr_t u, std::uint16_t networkId, std::uint64_t t, int health, const std::string& unitClass,
                 const std::string& bossName, double now) {
        unit = u;
        id = networkId;
        ticket = t;
        hp = std::min(health, 32767);  // the game's 16-bit health (as solo's director spawn)
        spawnedAt = now;
        cls = unitClass;
        name = bossName;
        sight.Start(now, networkId);
        g_onlineBossUnit = u;
        g_onlineBossGeneration = g->matchGeneration;
        RM_LOGI("online boss: host spawned the %s (%s) unit %08X id %u ticket=%llu, health %d; the guest's PC has %.0f s to see it move",
                name.c_str(), cls.c_str(), static_cast<unsigned>(u), static_cast<unsigned>(networkId), static_cast<unsigned long long>(t), hp,
                online_bosses::kSightSeconds);
    }
    void Gone() {
        if (g_onlineBossUnit == unit) g_onlineBossUnit = 0;
        unit = 0;
    }
};

// --- the guest's PC ------------------------------------------------------------------------------------------------------
// It looks at the arena's boss twice a second (its unit of the boss's class, by network id) and reports what it sees in its
// specials message (OnlineGuestBossSight), which the host's check reads.
struct OnlineBossWatch {
    online_bosses::GuestWatch watch;
    int generation = -1, stage = -1;
    double nextLook = 0.0;
    bool real = false, fellBack = false;  // the heartbeat's boss bar: the boss's own, then (the host's check) a champion's
};
OnlineBossWatch g_onlineBossWatch;

void WatchOnlineBoss(double now) {
    auto& w = g_onlineBossWatch;
    const rm::MapDef* map = !g->onlineWave.isHost && g->match.inMatch && IsOnlineMercenaries() && OnlineArenaOwnsMatch() ? OnlineBossMap() : nullptr;
    if (!map) {
        if (w.stage >= 0) w = {};
        return;
    }
    if (w.generation != g->matchGeneration || w.stage != map->stage) {
        w = {};
        w.generation = g->matchGeneration;
        w.stage = map->stage;
        RM_LOGI("online boss: guest watches for the %s (%s) on stage %d", map->boss->name.c_str(), map->boss->unit_class.c_str(), map->stage);
    }
    if (now < w.nextLook) return;
    w.nextLook = now + 0.5;
    // The host's boss bar: its own boss, or the champion fight the host's check turned it into (this PC's log says so).
    if (const auto hud = OnlineCombatHud(); hud && hud->champion) {
        if (hud->champion->kind == netprobe::kRealBossKind) {
            w.real = true;
        } else if (w.real && !w.fellBack) {
            w.fellBack = true;
            const auto& classes = g->content->economy().champions.classes;
            RM_LOGI("online boss: guest: the host turned the %s into this arena's champion fight, the %s (this PC last reported %s)",
                    map->boss->name.c_str(), hud->champion->kind < classes.size() ? classes[hud->champion->kind].name.c_str() : "?",
                    online_bosses::SeenText(w.watch.seen()));
        }
    }
    std::uint16_t id = 0;
    std::array<float, 3> at{};
    std::string action;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (engine::ClassName(e.object) != map->boss->unit_class) continue;
        id = static_cast<std::uint16_t>(ReadOr<std::uint32_t>(e.object + 0xD80, 0) & 0xFFFFu);
        for (int k = 0; k < 3; ++k) at[static_cast<std::size_t>(k)] = ReadOr<float>(e.object + re5::off::kUnitPosition + k * 4, 0.0f);
        action = engine::CurrentActionName(e.object);
        if (id) break;
    }
    const auto before = w.watch.seen();
    const auto seen = w.watch.Observe(id, at, action);
    if (seen != before) {
        RM_LOGI("online boss: guest sees %s (id %u, %s at %.0f %.0f %.0f)", online_bosses::SeenText(seen), static_cast<unsigned>(w.watch.id()),
                action.empty() ? "-" : action.c_str(), at[0], at[1], at[2]);
    }
}

// The boss stage whose own boss this guest's arena fought to the end (no fallback), for its earnings (CheckpointOnlineArena);
// -1: none.
int OnlineGuestBossBeaten() {
    const auto& w = g_onlineBossWatch;
    return w.generation == g->matchGeneration && w.real && !w.fellBack ? w.stage : -1;
}

// What the guest's specials message carries (DriveOnlineSpecials).
void OnlineGuestBossSight(std::uint8_t& seen, std::uint16_t& id) {
    const auto& w = g_onlineBossWatch;
    seen = static_cast<std::uint8_t>(w.watch.seen());
    id = w.watch.id();
    if (!seen || !id) seen = 0, id = 0;
}

// Both machines' boss bar (ReadPanel): the boss named once an arena (a toast and a log line); a champion fight it turns into
// names its champion as any (ReadPanel's own lines).
void NoteOnlineBossBar(const netprobe::ArenaChampion& bar) {
    static int bossNamed = -2;
    const int generation = g->onlineWave.generation;
    if (bar.kind != netprobe::kRealBossKind || bossNamed == generation) return;
    bossNamed = generation;
    const rm::MapDef* map = OnlineBossMap();
    const std::string name = map ? map->boss->name : std::string("the boss");
    g->toasts.Push("Boss: " + name);
    RM_LOGI("online boss: %s's boss bar shows the %s, health %u/%u, phase %u of %u", g->onlineWave.isHost ? "host" : "guest", name.c_str(),
            bar.hp, bar.max, bar.phase, bar.phases);
}
