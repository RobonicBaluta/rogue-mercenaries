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

// The rest of the bosses (2026-12-10, the order's NEXT): the host's online boss with its map's boss, for solo's tuning and
// flinch (mod.cpp DriveBossTuning, DriveBossFlinch), which run on it as on a solo run's boss: Jill's tables, armour, kicks,
// sweeps, dodges and jumps down. nullptr (and `unit` 0) when the host fights no boss of its own now.
const rm::MapBoss* OnlineTunedBoss(std::uintptr_t& unit) {
    unit = OnlineBossUnit();
    const rm::MapDef* map = unit ? OnlineBossMap() : nullptr;
    if (!map || engine::ClassName(unit) != map->boss->unit_class) {
        unit = 0;
        return nullptr;
    }
    static std::uintptr_t logged = 0;
    if (logged != unit && !map->boss->tuning.empty()) {
        logged = unit;
        RM_LOGI("online boss: host: the %s's fight runs on solo's tuning (%zu settings) on unit %08X", map->boss->name.c_str(),
                map->boss->tuning.size(), static_cast<unsigned>(unit));
    }
    return &*map->boss;
}

// --- the boss after its death (online_bosses::DeadBoss) ------------------------------------------------------------------
// The host's (OnlineBossFight::Beaten): its fall and its story flags as solo's DriveBossFall and ClearDeadBossFlags, on its
// own unit, every tick while the match lasts (the results and the shop are in it). The guest's PC clears its own flags
// (WatchOnlineBoss); its copy follows the host's fall.
online_bosses::DeadBoss g_onlineDeadBoss;

void DriveOnlineBossFall(double now) {
    auto& d = g_onlineDeadBoss;
    if (!d.unit()) return;
    if (!g->onlineWave.isHost || !g->match.inMatch || d.generation() != g->matchGeneration) {
        d.Clear();
        return;
    }
    if (d.FlagsDue(now, true)) ClearBossEventFlags(d.unit(), "after the online boss's death");
    if (!d.Watching()) return;
    bool listed = false;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) listed = listed || e.object == d.unit();
    const std::string cls = listed ? engine::ClassName(d.unit()) : std::string();
    const ScriptedFall* fall = listed ? FindScriptedFall(cls) : nullptr;
    const std::string current = fall ? engine::CurrentActionName(d.unit()) : std::string();
    const auto step = d.Step(now, fall, current, listed);
    if (!listed) {
        RM_LOGI("online boss: host: the dead boss's unit %08X is no longer listed %.1f s after its death; its fall is over",
                static_cast<unsigned>(d.unit()), now - d.diedAt());
        return;
    }
    if (step == online_bosses::AfterDeath::FellByItself) {
        RM_LOGI("online boss: host: the %s fell by itself (%s), %.2f s after its death", cls.c_str(), current.c_str(), now - d.diedAt());
        return;
    }
    if (step != online_bosses::AfterDeath::Fall && step != online_bosses::AfterDeath::Refall) return;
    const auto ids = engine::ActionIdsOf(d.unit(), fall->action);
    if (ids.empty() || !engine::StartAction(d.unit(), ids.front(), fall->action, true)) return;
    d.Started(step);
    RM_LOGW("%s", safetynets::RescueLine(safetynets::Net::ZeroHealth,
                                         step == online_bosses::AfterDeath::Fall
                                             ? Fmt("online boss: host: the %s fights on at zero health: %s %.2f s after its death (it was in %s)",
                                                   cls.c_str(), fall->action, now - d.diedAt(), current.c_str())
                                             : Fmt("online boss: host: the %s began %s after its fall; %s again (%d)", cls.c_str(),
                                                   current.c_str(), fall->action, d.refalls()))
                      .c_str());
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
    // Its death counted (OnlineStageCombat::CountDeath; 2026-12-10): solo's tuning lets it go and the host keeps it in its
    // fall from here (DriveOnlineBossFall).
    void Beaten(double now) {
        if (beaten || fellBack || !unit) return;
        beaten = true;
        g_onlineDeadBoss.Died(unit, g->matchGeneration, now);
        RM_LOGI("online boss: host: the %s is beaten %.0f s after its spawn; its fall and its story flags are seen to while the match lasts",
                name.c_str(), now - spawnedAt);
        Gone();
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
    std::uintptr_t unit = 0;              // this PC's copy of the boss, as last seen
    std::uintptr_t noRescue = 0;          // the copy whose rescue this PC refuses (SetNoRescue), 0: none
    online_bosses::DeadBoss dead;         // its death on this PC: its story flags cleared while the match lasts
};
OnlineBossWatch g_onlineBossWatch;

// The watch let go (its arena over, another match): the rescue this PC refused is the game's again.
void EndOnlineBossWatch(OnlineBossWatch& w) {
    if (w.noRescue) SetNoRescue(0);
    w = {};
}

void WatchOnlineBoss(double now) {
    DriveOnlineBossFall(now);  // the host's dead boss (both machines call this tick; it acts on the host only)
    auto& w = g_onlineBossWatch;
    const rm::MapDef* map = !g->onlineWave.isHost && g->match.inMatch && IsOnlineMercenaries() && OnlineArenaOwnsMatch() ? OnlineBossMap() : nullptr;
    if (!map) {
        if (w.stage >= 0) EndOnlineBossWatch(w);
        return;
    }
    if (w.generation != g->matchGeneration || w.stage != map->stage) {
        EndOnlineBossWatch(w);
        w.generation = g->matchGeneration;
        w.stage = map->stage;
        RM_LOGI("online boss: guest watches for the %s (%s) on stage %d", map->boss->name.c_str(), map->boss->unit_class.c_str(), map->stage);
    }
    // The boss's death on this PC (2026-12-10): its copy at zero health, or the host's clear of its arena (the boss alone made
    // it); its death's story flags cleared every tick from then as the host clears its own (DriveOnlineBossFall).
    if (w.real && !w.fellBack && w.unit && !w.dead.unit()) {
        const auto hp = engine::ReadHp(w.unit);
        if ((hp && hp->max > 0 && hp->hp <= 0) || g->onlineWave.displayPhase == 2) {
            w.dead.Died(w.unit, g->matchGeneration, now);
            RM_LOGI("online boss: guest: the %s is dead on this PC (%s); its story flags are seen to while the match lasts",
                    map->boss->name.c_str(), hp && hp->hp <= 0 ? "its health at 0" : "the host cleared the arena");
        }
    }
    if (w.dead.FlagsDue(now, g->match.inMatch)) ClearBossEventFlags(w.dead.unit(), "after the online boss's death on the guest's PC");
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
    std::uintptr_t unit = 0;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (engine::ClassName(e.object) != map->boss->unit_class) continue;
        id = static_cast<std::uint16_t>(ReadOr<std::uint32_t>(e.object + 0xD80, 0) & 0xFFFFu);
        for (int k = 0; k < 3; ++k) at[static_cast<std::size_t>(k)] = ReadOr<float>(e.object + re5::off::kUnitPosition + k * 4, 0.0f);
        action = engine::CurrentActionName(e.object);
        unit = e.object;
        if (id) break;
    }
    if (unit && id) w.unit = unit;
    // A boss its map says cannot be saved (Jill's no_rescue, 2026-12-10): the host refuses her rescue on its own copy (solo's
    // DriveJill), and this PC on its copy too, since the guest's own player would begin it here (her device's stagger, her
    // being caught and stripped: boss_armor.h RescueStep).
    if (unit && id && w.noRescue != unit && map->boss->Tuning("no_rescue", 0.0) > 0.0) {
        SetNoRescue(unit);
        w.noRescue = unit;
        RM_LOGI("online boss: guest: the %s cannot be saved on this PC either (unit %08X, as the host's)", map->boss->name.c_str(),
                static_cast<unsigned>(unit));
    }
    if (w.noRescue) {
        if (const int refused = TakeRescueRefusals(); refused > 0)
            RM_LOGI("online boss: guest: %d step(s) of the %s's rescue refused on this PC", refused, map->boss->name.c_str());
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
