// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads the
// boss's own stage on both PCs, with its phases, adds and holds as in solo"; "A boss the guest's PC doesn't see moving within
// 15 s turns into that arena's champion fight, and both logs say so"). Included by mod.cpp before the online arena's startup
// and combat; the pure rules are online_bosses.h. Every step logs one line beginning "online boss:".

// The boss arenas an online run plans (HostSession::SetBosses): with Settings::onlineBosses (a test build's TEST BUILD row, else
// adapter.json online_bosses: on unless it says false since 2026-12-28) and campaign areas reachable (a boss arena is its own
// campaign stage: campaign_arenas and the stage override), the bosses made to work online; else none, every boss arena a
// champion fight as before.
std::vector<int> OnlineBossStages() {
    if (!g->settings.onlineBosses || !g->settings.campaignArenas || !host::Available() || !g->content) return {};
    std::vector<int> stages = online_bosses::SupportedStages();
    // Project Bingo online (2026-12-25, desk project-bingo-online): El Gigante's arena when both PCs run his part (V3 on both).
    if (OnlineBingoGiantShared()) stages.push_back(g->content->economy().project_bingo.giant.key);
    // Nemesis in the Raccoon City Cemetery (2026-12-28, the "Online: the next batch" workshop's M): when both PCs have its fan map
    // and Nemesis fights online (his Public Assembly at night is the run's otherwise: RunController::NemesisArena).
    if (const auto& nem = g->content->economy().nemesis; online_bosses::SupportedOnline(nem.key) && OnlineNemesisFanShared())
        stages.push_back(nem.fan_key);
    return stages;
}

// START AT (test builds, the Online: Next Moves workshop's B1, 2026-12-11): the arena this machine's new online run opens at, 1
// for a normal run. The host's: its row's boss when that boss's stage is the one loaded (its HOST ARENA); the guest's: its
// host's lobby value when the stage both loaded is a boss of that arena (online_start_at::Fits). Anything else is a normal
// run on this machine, and its log says so once.
int OnlineStartAtHere(bool host, int loadedStage) {
    if (!g->content) return 1;
    const int arena = host ? (g->settings.TestBuild() && g->onlineStartAt > 1 ? g->onlineStartAt : 1) : online_sessions::HostLobbyStartAt();
    if (arena <= 1) return 1;
    // The guest's own bosses may be off (its partner's choice rules): the bosses made to work online.
    const auto online = host ? OnlineBossStages() : online_bosses::SupportedStages();
    const bool fits = online_start_at::Fits(g->content->economy(), arena, loadedStage, online) && (!host || loadedStage == g->onlineStartAtBoss);
    static int logged = -1;
    const int key = arena * 1000 + loadedStage + (host ? 500 : 0);
    if (logged != key) {
        logged = key;
        if (fits)
            RM_LOGI("start at: %s: arena %d on stage %d (%s)", host ? "host" : "guest", arena, loadedStage, online_maps::Name(loadedStage));
        else
            RM_LOGW("start at: %s: START AT arena %d, but stage %d (%s) is not its boss%s: a normal run", host ? "host" : "guest", arena,
                    loadedStage, online_maps::Name(loadedStage), host ? " (the HOST ARENA changed?)" : " (the bosses off on this PC?)");
    }
    return fits ? arena : 1;
}

// ... as its boss's Nightmare (NIGHTMARE online, 2026-12-23): the host's row, the guest's host's lobby.
bool OnlineStartAtNightmareHere(bool host) {
    return host ? g->settings.TestBuild() && g->onlineStartAt > 1 && g->onlineStartAtNightmare : online_sessions::HostLobbyStartAtNightmare();
}
// The budget both machines expect at a START AT arena on `stage` (online_nightmare::StartBudget: its boss alone, a
// Nightmare's second boss with it).
std::uint32_t OnlineStartBudget(int stage, bool nightmare) {
    const rm::MapDef* map = g->content ? g->content->FindMapByStage(stage) : nullptr;
    if (!map || !map->boss) return online_start_at::kBudget;
    return online_nightmare::StartBudget(g->content->economy().nightmare, map->boss->unit_class, nightmare);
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
    if (!(online_bosses::SupportedOnline(stage) || OnlineBingoGiantKey(stage) || OnlineNemesisFanKey(stage)) || !g->content) return nullptr;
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
// A Nightmare's own difficulty (NIGHTMARE online, 2026-12-23) tunes its run's copy of the boss (RunController::BeginNightmare):
// the host's session's boss, when it is this one.
online_run::HostSession* OnlineHostSpecialsSession();  // mod.cpp, below the online combat
const rm::MapBoss* OnlineTunedBoss(std::uintptr_t& unit) {
    unit = OnlineBossUnit();
    const rm::MapDef* map = unit ? OnlineBossMap() : nullptr;
    if (!map || engine::ClassName(unit) != map->boss->unit_class) {
        unit = 0;
        return nullptr;
    }
    if (const auto* session = OnlineHostSpecialsSession(); session != nullptr && session->Nightmare() != nullptr) {
        if (const rm::MapBoss* run = session->Boss(); run != nullptr && run->unit_class == map->boss->unit_class) {
            static std::uintptr_t told = 0;
            if (told != unit) {
                told = unit;
                RM_LOGI("online boss: host: the %s's fight runs on its Nightmare's tuning (%zu settings) on unit %08X", run->name.c_str(),
                        run->tuning.size(), static_cast<unsigned>(unit));
            }
            return run;
        }
    }
    static std::uintptr_t logged = 0;
    if (logged != unit && !map->boss->tuning.empty()) {
        logged = unit;
        RM_LOGI("online boss: host: the %s's fight runs on solo's tuning (%zu settings) on unit %08X", map->boss->name.c_str(),
                map->boss->tuning.size(), static_cast<unsigned>(unit));
    }
    return &*map->boss;
}

// The host's phased boss while it keeps its last health point (a phase left, or down: OnlineStageCombat::DriveBossPhases),
// for the hooks (OnlineKeepsLastHealth); 0: none.
std::uintptr_t g_onlineHostKeep = 0;
int g_onlineHostKeepGeneration = -1;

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
    // Uroboros Aheri's: her corpse; the Uroboros' and U-8's: their own death (online_bosses::kOwnDeathFalls, 2026-12-25)
    const ScriptedFall* fall = listed ? online_bosses::OnlineFall(cls) : nullptr;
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
    if (step == online_bosses::AfterDeath::GaveUp) {
        RM_LOGW("%s", safetynets::RescueLine(safetynets::Net::ZeroHealth,
                                             Fmt("online boss: host: the %s's fall (%s) could not be started in %.1f s (it is in %s): held still "
                                                 "under the arena's end with what is left",
                                                 cls.c_str(), fall ? fall->action : "none", now - d.diedAt(), current.empty() ? "-" : current.c_str()))
                          .c_str());
        return;
    }
    if (step != online_bosses::AfterDeath::Fall && step != online_bosses::AfterDeath::Refall) return;
    // A standing player (this PC's or the partner's copy, never the computer's) in the boss's own event: an own death waits for
    // them (online_bosses::BeforeFallStep).
    std::string inEvent;
    if (online_bosses::OwnDeathFall(fall)) {
        const auto manager = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
        for (int i = 0; manager && i < 4 && inEvent.empty(); ++i) {
            const auto p = ReadOr<std::uintptr_t>(manager + re5::off::kSPlayerList + i * 4, 0);
            const auto hp = p ? engine::ReadHp(p) : std::nullopt;
            if (!hp || hp->hp <= 0 || ReadOr<std::int32_t>(p + re5::off::kPlayerControl, -1) == kControlComputer) continue;
            if ((ReadOr<std::uint32_t>(p + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) != 0) continue;
            const std::string pa = engine::CurrentActionName(p);
            if (online_bosses::PlayerInEventOf(cls, pa)) inEvent = pa;
        }
    }
    switch (online_bosses::BeforeFallStep(fall, current, !inEvent.empty())) {
        case online_bosses::BeforeFall::LetGo: {
            // At zero in a hold that ends in a kill (the Uroboros' near grab, cEm40ActNearCatchOk): the player is let go first
            // through its escape (started at zero health), as ReleaseBossHolds lets go of a living boss's (that rule no longer
            // looks at a beaten boss); its fall once the player is out of its event.
            const BossHold* hold = LethalHold(current);
            const bool ok = ReleaseHold(d.unit(), *hold, true);
            static std::uintptr_t told = 0;  // once a dead boss (a hold taken again would be let go again, quietly)
            if (std::exchange(told, d.unit()) != d.unit())
                RM_LOGW("%s", safetynets::RescueLine(safetynets::Net::BossHold,
                                                     Fmt("online boss: host: the %s holds a player in %s at zero health, %.2f s after its death: "
                                                         "%s %s, its fall next",
                                                         cls.c_str(), current.c_str(), now - d.diedAt(), hold->escape, ok ? "started" : "REFUSED"))
                                  .c_str());
            return;
        }
        case online_bosses::BeforeFall::Wait: {
            static std::uintptr_t told = 0;  // once a dead boss
            if (std::exchange(told, d.unit()) != d.unit())
                RM_LOGI("online boss: host: the %s's fall (%s) waits, %.2f s after its death: a player is in its %s (the boss in %s)",
                        cls.c_str(), fall->action, now - d.diedAt(), inEvent.c_str(), current.c_str());
            return;
        }
        case online_bosses::BeforeFall::Start:
            break;
    }
    const auto ids = engine::ActionIdsOf(d.unit(), fall->action);
    if (ids.empty() || !engine::StartAction(d.unit(), ids.front(), fall->action, true)) return;
    d.Started(step);
    if (fall == &online_bosses::kAheriCorpse) {
        // Her planned end online (her own death refused): no rescue.
        RM_LOGI("online boss: host: Uroboros Aheri lies down as her corpse (%s) %.2f s after her death%s", fall->action, now - d.diedAt(),
                step == online_bosses::AfterDeath::Refall ? Fmt(", again after %s (%d)", current.c_str(), d.refalls()).c_str() : "");
        return;
    }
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
    std::array<online_bosses::SightCheck, 2> extraSight{};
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
        sight.Start(now, networkId, online_bosses::StandsStill(unitClass));
        extraSight.fill(sight);
        g_onlineBossUnit = u;
        g_onlineBossGeneration = g->matchGeneration;
        RM_LOGI("online boss: host spawned the %s (%s) unit %08X id %u ticket=%llu, health %d; the guest's PC has %.0f s to see it%s",
                name.c_str(), cls.c_str(), static_cast<unsigned>(u), static_cast<unsigned>(networkId), static_cast<unsigned long long>(t), hp,
                online_bosses::kSightSeconds, online_bosses::StandsStill(unitClass) ? " (it fights from where it stands)" : " move");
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
    // A phased boss's copy (2026-12-20, the two Weskers): kept at its last point while the host's bar shows a phase left or a
    // down plays (online_bosses::GuestKeepsLastHealth), and Uroboros Wesker's transformation seen through on this PC.
    std::uintptr_t keep = 0;
    online_bosses::TransformWatch transform;
    int barPhase = 0, barPhases = 0;      // the host's boss bar's, as last heard
    bool formTaken = false;               // Uroboros Wesker's copy: its second form seen to at the bar's last phase
};
OnlineBossWatch g_onlineBossWatch;

// The guest's copy of the host's boss while its own fight lasts, 0 otherwise (mod.cpp FreeHeldKillInput).
std::uintptr_t OnlineBossCopy() {
    const auto& w = g_onlineBossWatch;
    return g->match.inMatch && w.generation == g->matchGeneration && w.real && !w.fellBack ? w.unit : 0;
}

// The watch let go (its arena over, another match): the rescue this PC refused is the game's again.
void EndOnlineBossWatch(OnlineBossWatch& w) {
    if (w.noRescue) SetNoRescue(0);
    w = {};
}

// The guest's copy of a phased boss (2026-12-20, the two Weskers; WatchOnlineBoss each tick): kept at its last point while
// the host's bar shows a phase left or the copy plays one of its phases' downs (the game's own death at 0 would mark it dead,
// +0x18DC bit 0x80, and turn this player's every later shot away), its dead mark cleared if it carries one anyway, and
// Uroboros Wesker's transformation seen through as the host's (its flags cleared, his second form taken).
void WatchOnlineBossPhases(OnlineBossWatch& w, const rm::MapBoss& boss) {
    const std::uintptr_t unit = w.real && !w.fellBack && !w.dead.unit() ? w.unit : 0;
    if (!unit || boss.phases.empty()) {
        w.keep = 0;
        return;
    }
    const std::string action = engine::CurrentActionName(unit);
    std::vector<std::string> downs;
    for (const rm::BossPhase& phase : boss.phases) downs.push_back(phase.down_action);
    const bool keep = online_bosses::GuestKeepsLastHealth(w.barPhase, w.barPhases);
    if (keep != (w.keep != 0))
        RM_LOGI("online boss: guest: the %s's copy %s its last point (bar phase %d of %d, %s)", boss.name.c_str(), keep ? "keeps" : "no longer keeps",
                w.barPhase, w.barPhases, action.empty() ? "-" : action.c_str());
    w.keep = keep ? unit : 0;
    if (keep) {
        if (const auto flags = ReadOr<std::uint32_t>(unit + re5::off::kEnemyHitFlags, 0); flags & 0x80u) {
            SafeStore<std::uint32_t>(unit + re5::off::kEnemyHitFlags, flags & ~0x80u);
            RM_LOGW("online boss: guest: the %s's copy carried the game's dead mark in its fight (flags %08X): cleared", boss.name.c_str(),
                    flags);
        }
    }
    if (boss.unit_class == "uEm82" && w.transform.Observe(action)) {
        ClearTransformFlags("after his transformation on the guest's PC");
        TakeSecondForm(unit, "his transformation ended on the guest's PC");
        w.formTaken = true;
        RM_LOGI("online boss: guest: the %s's copy left his transformation (%d so far)", boss.name.c_str(), w.transform.ended());
    }
    // His phase's down is the core's hurt (maps.json's cEm82ActDmgCore, a transform phase), and the host takes his second form
    // through the game's switch as it gets up (solo's TakeSecondForm), which no message carries: the copy takes it too once the
    // host's bar shows his last phase and the copy has left its down (the game's own change, if it came, is kept).
    if (boss.unit_class == "uEm82" && !w.formTaken && w.barPhases > 1 && w.barPhase >= w.barPhases && !action.empty() &&
        !online_bosses::InPhaseDown(action, downs) && action != online_bosses::kTransformAction) {
        w.formTaken = true;
        const bool had = ReadOr<std::uint8_t>(unit + re5::off::kEm82Pose, 0) == 1;
        if (!had) TakeSecondForm(unit, "the host's boss bar shows his last phase (guest)");
        RM_LOGI("online boss: guest: the %s's copy at the bar's last phase (%s): %s", boss.name.c_str(), action.empty() ? "-" : action.c_str(),
                had ? "it had his second form already" : "his second form taken");
    }
}

std::uint16_t GuestNightmareSecondId();  // nightmare_drive.inc: the host's Nightmare's second boss's network id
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
    WatchOnlineBossPhases(w, *map->boss);
    if (const int refused = TakeDeathRefusals(); refused > 0)
        RM_LOGW("online boss: guest: the %s's copy was asked for its own death %d time(s): refused (the host counts it; its corpse comes "
                "from the host)", map->boss->name.c_str(), refused);
    if (now < w.nextLook) return;
    w.nextLook = now + 0.5;
    // The host's boss bar: its own boss, or the champion fight the host's check turned it into (this PC's log says so).
    if (const auto hud = OnlineCombatHud(); hud && hud->champion) {
        SayBoss();  // the announcer's warning on the guest's PC, as the host's boss bar comes
        if (hud->champion->kind == netprobe::kRealBossKind) {
            w.real = true;
            w.barPhase = hud->champion->phase;
            w.barPhases = hud->champion->phases;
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
    const std::uint16_t secondId = GuestNightmareSecondId();  // a Nightmare's second boss of the same class (two Popokarimus)
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (engine::ClassName(e.object) != map->boss->unit_class) continue;
        if (g_onlineRoomUnits.Own(e.object)) continue;  // the room's own (online_room_units.h), not the host's boss
        if (secondId && (ReadOr<std::uint32_t>(e.object + 0xD80, 0) & 0xFFFFu) == secondId) continue;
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

// The top of the screen online while a boss is fought (the user, 2026-12-21: "make online bosses have the number as health and
// name, we get 1 enemy left and the hp bar right now"): its health in percent and its name, as solo's (UpdateMatchStatus), from
// the host's bar on both PCs. The arena's own boss from the arena's start (99 until it stands there); a champion once nobody
// else is left to count.
struct OnlineBossCount {
    int percent = 0;
    std::string name;  // as the line shows it
};
std::optional<OnlineBossCount> OnlineBossTop() {
    const auto& wave = g->onlineWave;
    if (!g->content || !OnlineArenaOwnsMatch() || wave.displayPhase != 1 || wave.displayRemaining <= 0) return std::nullopt;
    const auto hud = OnlineCombatHud();
    if (hud && hud->champion && hud->champion->kind != netprobe::kRealBossKind) {
        const auto& classes = g->content->economy().champions.classes;
        if (wave.displayRemaining > 1 || hud->champion->kind >= classes.size()) return std::nullopt;
        return OnlineBossCount{ownhud::BossPercent(hud->champion->hp, hud->champion->max), Upper(Plain(classes[hud->champion->kind].name))};
    }
    const rm::MapDef* map = OnlineBossMap();
    if (!map) return std::nullopt;
    const bool bar = hud && hud->champion;
    // Its bar gone while the fight goes on: a champion is on its way in its place, and the count says how many until its bar shows.
    static int barIn = -2;
    if (bar) barIn = g->matchGeneration;
    else if (barIn == g->matchGeneration) return std::nullopt;
    return OnlineBossCount{ownhud::BossPercent(bar ? hud->champion->hp : 0, bar ? hud->champion->max : 0), Upper(Plain(map->boss->name))};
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

// --- the bosses' hooks on both PCs (2026-12-20, the last bosses) ----------------------------------------------------------
// The unit the hooks treat as the run's boss (hooks_combat SetBossTakesGunfire; solo's is g->boss.unit): Uroboros Wesker's
// body shots taken where his own check refuses them (the PC that fires checks them), his giant form's model kept off,
// Uroboros Mkono's full-health refill lifted, the Uroboros' dive. Online: the host's own boss (dead too, while its fall
// plays) and the guest's copy of it, while the arena fights it (not its champion fallback).
std::uintptr_t OnlineGunfireBoss() {
    if (!g->match.inMatch) return 0;
    if (g->onlineWave.isHost) {
        if (const std::uintptr_t unit = OnlineBossUnit()) return unit;
        return g_onlineDeadBoss.generation() == g->matchGeneration ? g_onlineDeadBoss.unit() : 0;
    }
    const auto& w = g_onlineBossWatch;
    return w.generation == g->matchGeneration && w.real && !w.fellBack ? w.unit : 0;
}

// The arena's boss, alone or online: the rules of the players' skills that leave a boss out (no reaction, no hold, not thrown)
// ask this. Online g->boss.unit is 0 (2026-12-21: a perfect dodge held an online boss, a Cryo gun froze one).
// An online champion too (2026-12-21, the workshop's B): solo's champion is its run's boss (g->boss.unit).
bool IsArenaBoss(std::uintptr_t unit) { return unit != 0 && (unit == g->boss.unit || unit == OnlineGunfireBoss() || unit == OnlineChampionUnit()); }
// This player's moves' boss: solo's, else the host's own or the guest's copy of it (a bullet's joints: TwinShotHit); its most
// health as the host's bar says it on the guest's PC, whose copy's own number is the game's.
std::uintptr_t SkillsBoss() { return SpecialsOnline() ? OnlineGunfireBoss() : g->boss.unit; }
int SkillsBossMax(std::uintptr_t boss) {
    if (g_specialsSide == SpecialsSide::OnlineGuest) {
        const auto hud = OnlineCombatHud();
        if (hud && hud->champion && hud->champion->kind == netprobe::kRealBossKind) return static_cast<int>(hud->champion->max);
    }
    const auto hp = engine::ReadHp(boss);
    return hp ? hp->max : 0;
}

// The arena's boss that counts at its last point (online_bosses::CountsAtLastPoint: Uroboros Aheri), alive or counted dead:
// the host's own unit, the guest's copy while the host's bar shows the boss's own fight. Its last point is kept and its own
// death refused (hooks_combat SetDeathRefused) on each PC while the match lasts, so the game never begins it; 0: none.
std::uintptr_t OnlineLastPointBoss() {
    if (!g->match.inMatch) return 0;
    std::uintptr_t unit = 0;
    if (g->onlineWave.isHost) {
        unit = OnlineBossUnit();
        if (!unit && g_onlineDeadBoss.generation() == g->matchGeneration) unit = g_onlineDeadBoss.unit();
    } else {
        const auto& w = g_onlineBossWatch;
        if (w.generation == g->matchGeneration && w.real && !w.fellBack) unit = w.unit;
    }
    return unit && online_bosses::CountsAtLastPoint(engine::ClassName(unit)) ? unit : 0;
}

// The boss whose last health point the hooks keep (hooks_combat SetBossKeepsLastHealth; solo's: the run's boss with a phase
// left): the host's phased boss with a phase left or down, the guest's copy while its bar shows one (WatchOnlineBossPhases),
// and on both a boss that counts at its last point (OnlineLastPointBoss).
std::uintptr_t GuestNightmareKeepsBoss();  // nightmare_drive.inc
std::uintptr_t OnlineKeepsLastHealth() {
    if (!g->match.inMatch) return 0;
    std::uintptr_t keep = 0;
    if (g->onlineWave.isHost) {
        keep = g_onlineHostKeepGeneration == g->matchGeneration ? g_onlineHostKeep : 0;
    } else {
        const auto& w = g_onlineBossWatch;
        keep = w.generation == g->matchGeneration ? w.keep : 0;
    }
    if (keep) return keep;
    if (const std::uintptr_t last = OnlineLastPointBoss()) return last;
    // The guest's copy of a Nightmare boss whose own death would end the fight (a Jill's) while its second stands
    // (NIGHTMARE online, 2026-12-23; the host keeps its own through g_onlineHostKeep).
    if (!g->onlineWave.isHost)
        if (const std::uintptr_t nightmare = GuestNightmareKeepsBoss()) return nightmare;
    // The guest's copy of the host's champion while the host's bar shows it alive (online_champion::GuestKeepsLastPoint).
    if (!g->onlineWave.isHost) {
        const auto hud = OnlineCombatHud();
        if (hud && hud->champion && online_champion::GuestKeepsLastPoint(true, hud->champion->hp)) return GuestChampionCopy();
    }
    return 0;
}
