// Include after the startup engine binding. The caller owns native spawn/timer
// gating and must retain startup (and its bridge) for this object's lifetime.
// Only the host runs this director; no damage hook is modified here.
std::atomic<bool> g_onlineCombatBindsHits{false};
void OnlinePickupNotice(std::string message, double now);  // online_stage_engine_runtime.inc

struct OnlineStageCombat {
    struct Watch {
        online_stage_combat::EnemyWatch recovery;
        online_combat::DamageCoverage accountedHealth;
        online_stage_combat::Presence previous = online_stage_combat::Presence::Alive;
        int lastHp = -1;
        // Bonus Time's cards (2026-12-17): the players whose hits hurt it, a bit each, the last of them and when; the player's move
        // it was last held in (the neck snap, a throw: its end is no hit of the game's), whose and when.
        unsigned hurtBy = 0;
        int previousHitter = -1;
        int hurtSeat = -1;
        double hurtAt = -100.0;
        int heldSeat = -1;
        bool heldFromBehind = false;
        double heldAt = -100.0;
    };

    bool started = false;
    double startedAt = 0.0;  // the arena's first moment (the ground check's roots)
    bool aborted = false;
    bool playerDied = false;
    online_survivors::Falls falls;
    std::uint8_t clearRecovery = 0;
    bool cleared = false;
    double clearedAt = 0.0;
    std::optional<netprobe::ArenaWipe> wipe;
    std::unique_ptr<online_stage_combat::Tracker> tracker;
    online_combat::Context context{};
    online_stage_combat::CountdownWatch countdown;
    std::unordered_map<std::uint64_t, Watch> watches;
    std::shared_ptr<const netprobe::TeamRound> report;
    std::array<std::uint16_t, 4> assists{}, downs{}, rescued{}, missionPicks{};
    std::array<int, 2> backupHits{};
    int metMissions = 0;
    std::array<bool,4> needsRescue{};
    void FinishReport(const rm::ArenaMetrics& metrics) {
        if (report || context.players < 3 || context.players > 4) return;
        auto round = std::make_shared<netprobe::TeamRound>();
        round->harder = metrics.bonus_cursed;
        const double now = Now();
        for (int i = 0; i < context.players; ++i) {
            auto& row = round->people[i];
            row.damage = personal[i].Snapshot(now).damageDealt;
            row.kills = static_cast<std::uint16_t>(std::clamp(metrics.seat_kills[i], 0, 65535));
            row.assists = assists[i];
            row.downs = downs[i];
            row.rescues = rescued[i];
            row.missions = missionPicks[i];
            row.naira = static_cast<std::uint32_t>(std::clamp<std::int64_t>(metrics.seat_supplies[i], 0, UINT32_MAX));
            row.bonus = static_cast<std::uint32_t>(std::clamp<std::int64_t>(metrics.bonus_credits[i], 0, UINT32_MAX));
        }
        report = std::move(round);
    }
    std::array<online_combat::PersonalCombatStats, 4> personal;
    // Each player's kills by kind this arena (2026-12-21, the "Online: the same run as solo" workshop's L), as solo's
    // NoteAchievementKill counts its own: the clear sends them, each PC's CAREER counts its player's.
    std::array<netprobe::ArenaSeatKills, 4> seatKills{};
    // Five for One online (every achievement online, 2026-12-28): each player's blast kills a second apart at most, as one (the
    // first's time and how many): their best is seatKills' bestBlast.
    std::array<double, 4> blastAt{-1.0, -1.0, -1.0, -1.0};
    std::array<int, 4> blastKills{};
    // The clear's feats as its first Cleared publish found them (every achievement online, 2026-12-28): the clear is sent again
    // every second through the results, the shop and the route vote, and the wire refuses a result that changes, so a gun
    // upgraded in the shop, a stat bought or the next route's par (its half-par time) must not change what it says.
    struct ClearFeats {
        int arena = -1;
        bool halfPar = false;
        std::array<netprobe::ArenaSeatKills, 4> seats{};  // bestBlast, bossKnife, bossOther, statsFull, topLevel
    };
    std::optional<ClearFeats> clearFeats;
    bool waitingForEnemies = false;
    double nextScan = 0.0, nextSpawn = 0.0, nextSnapshot = 0.0, lastActivity = 0.0;
    online_stage_combat::SpawnSetbacks setbacks;  // M11b A1: one failed spawn is skipped, a run of them ends the stage
    std::string error;
    // A champion fight (2026-11-29, the user's pick for online runs until bosses are seen there): the champion's unit and
    // ticket, the health it takes as it settles, and its fall (its adds go before its death completes the arena).
    std::uintptr_t championUnit = 0;
    std::uint64_t championTicket = 0;
    std::uint16_t championId = 0;  // its network id, for the guest's copy (HostChampionBlock)
    int championHp = 0;
    bool championPaused = false;   // a champion boss's pause said (ObserveChampion)
    // The Executioner's Promise (2026-12-22, card E; WatchPromise): his men left as the log last said them, his refused hits
    // not said yet, when they were, and his fall to one hit.
    struct PromiseWatch {
        int left = -2;
        bool fell = false;
        int refused = 0, refusedDamage = 0;
        double saidAt = 0.0;
    } promise;
    double championSpawnedAt = 0.0, championFellAt = -1.0;
    double championAddsSince = -1.0;  // its fall's first try at its adds (online_bosses::TakeStuckAdd)
    std::uintptr_t championKiller = 0;          // who the hit that felled it named (the scan that counts it later cannot)
    std::optional<rm::KillEvent> championKill;
    bool championOwn = true;                    // ... and that it was a kill of theirs (a barrel's is not: CountDeath's ownKill)
    // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): the arena's own boss
    // (online_boss_runtime.inc), its health, its spawn and the guest's sight of it.
    OnlineBossFight boss;
    // A boss's phases online (2026-12-20, the last bosses: the two Weskers): its downs as solo's BossGoesDown/DriveBossDown, and
    // the last hit a player gave it (the kill's, when it is counted dead at its last point with no phase left).
    online_bosses::HostPhases bossPhases;
    std::optional<EnemyHitResult> lastBossHit;
    // The boss counted dead with its phases' adds alive (Wesker's finale): its adds go first, then it counts (CountDeath). A
    // Nightmare's second boss as the last of the two to fall too (NIGHTMARE online, 2026-12-23): the ticket that falls.
    bool bossFalling = false;
    double bossFellAt = -1.0;
    double bossAddsSince = -1.0;  // its fall's first try at its adds (online_bosses::TakeStuckAdd)
    std::uint64_t bossFallTicket = 0;
    // A boss's add that is a boss itself (Uroboros Mkono in Wesker's finale, 2026-12-22: online_bosses::BossAdd): its ticket,
    // its spawn and the last hit a player gave it, while it stands; counted dead at its last point (DriveBossAdds), then its
    // dive into the floor and its removal (mod.cpp QueueAddFall, TameAddDeaths). OnlineBossAddUnits gives the hooks its unit.
    struct BossAddUnit {
        std::uint64_t ticket = 0;
        double spawnedAt = 0.0;
        std::string cls;
        std::optional<EnemyHitResult> hit;
        double hitAt = -1.0e9;
        bool second = false;  // a Nightmare's second boss (NIGHTMARE online): in the arena's count, both have to fall
        std::string name;     // ... its name
    };
    std::map<std::uintptr_t, BossAddUnit> bossAdds;
    std::uintptr_t bossKiller = 0;
    std::optional<rm::KillEvent> bossKill;
    bool bossOwn = true;
    // Elites (M11b B6, 2026-11-30): their tickets (CountDeath pays them as elites, a mini-boss's key with it) and a
    // mini-boss's health, set while it settles as offline's director spawn sets it.
    std::unordered_map<std::uint64_t, std::string> eliteTickets;
    struct EliteHealth {
        std::uintptr_t unit = 0;
        std::uint64_t ticket = 0;
        int hp = 0;
        double spawnedAt = 0.0;
        bool elite = true;
        std::string unitClass;  // a regular enemy's, said once a class an arena
    };
    std::set<std::string> healthToldClasses;  // the classes whose health this arena has said
    std::vector<EliteHealth> eliteHealth;
    // A "?" stop's arena online (2026-12-20, the other 8 stops online): Hunted's big one breaking in (its unit, its health
    // set while it settles as the champion's is), and what the log said of the arena's contract.
    EliteHealth hunter;
    bool contractLostTold = false;
    bool bossWaitTold = false;  // the boss waits for a player to come near (Uroboros Mkono)
    bool groundWaitTold = false;  // a big one waits for the map's ground check (Director::WaitingForGround)
    int contractToldAt = 0;

    // M11b A3 (2026-11-29): stuck and last enemies as offline (RescueStuckEnemies, lone_enemy.h). One standing still far from
    // both players (kStuckFar) for kStuckSeconds with no kill for kQuietBeforeMoves is moved near the nearer player out of
    // both players' sight; the very last one, unhurt, is pulled nearer once and then finished (LastEnemyStep), its death
    // counted by the next scan like any native death. One move at a time (kMoveSpacing); the host's enemies are the ones
    // both machines show.
    struct Rescue {
        float anchor[3] = {};
        double anchorAt = 0.0, hurtAt = 0.0, lastStep = -1.0e9;
        int lastHp = -1, pulls = 0;
        int falls = 0;  // times it fell out of the map (stuck_enemies.h FellOut, as offline's RescueFallen)
        GroundClosing closing;  // a dog stuck outside (stuck_enemies.h), as offline
    };
    std::unordered_map<std::uint64_t, Rescue> rescues;
    int rescueRemaining = -1;
    double rescueQuietSince = 0.0, nextRescue = 0.0, lastMove = -1.0e9;

    void RescueEnemies(online_run::HostSession& session, double now) {
        if (!tracker || now < nextRescue) return;
        nextRescue = now + kStuckCheckEvery;
        // The Executioner's Promise (2026-12-22, card E), as solo's: his men left are the count while one stands (they are adds
        // outside the arena's, which is him alone), so only the very last of them is ever finished as "the last one", him never.
        const int men = session.ChampionGuardsLeft();
        const int remaining = guards::RescueCount(men, session.remaining());
        if (remaining != rescueRemaining) {
            rescueRemaining = remaining;
            rescueQuietSince = now;
        }
        // Both standing players watch: the host through its camera, the guest by its facing (its camera is its machine's).
        Watchers watchers;

        for (int seat = 0; seat < context.players; ++seat) {
            const auto unit = context.actors[seat].object;
            const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
            if (!hp || hp->hp <= 0 || (falls.mask & (1u << seat))) continue;
            const std::array<double, 3> at{ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f),
                                           ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f)};
            watchers.players.push_back(at);
            watchers.units.push_back(unit);
        }
        if (watchers.players.empty()) return;
        watchers.views = engine::ReadCameraViews();
        const auto maySee = [&](const float pos[3]) {
            if (AnyoneMaySee(watchers, pos)) return true;
            for (std::size_t i = 0; i < watchers.units.size(); ++i)
                if (watchers.units[i] != context.actors[0].object && PlayerMaySee(watchers.units[i], watchers.players[i], pos)) return true;
            return false;
        };
        // Where the map's floor ends: an enemy far under it fell out of the map (stuck_enemies.h, as offline's RescueFallen).
        double floorY = 0.0;
        const auto* points = session.MapPoints();
        const bool floorKnown = points && MapFloor(*points, watchers.players, floorY);
        std::set<std::uint64_t> live;
        for (const auto& [unit, enemy] : tracker->live()) {
            live.insert(enemy.ticket);
            if (unit == boss.unit) continue;  // a boss is never moved or finished, as solo's (2026-12-09)
            const auto hp = engine::ReadHp(unit);
            if (!hp || hp->hp <= 0) continue;
            float pos[3];
            for (int k = 0; k < 3; ++k) pos[k] = ReadOr<float>(unit + re5::off::kUnitPosition + k * 4, 0.0f);
            auto [it, fresh] = rescues.try_emplace(enemy.ticket);
            Rescue& r = it->second;
            if (fresh || (r.lastHp >= 0 && hp->hp < r.lastHp)) r.hurtAt = now;
            r.lastHp = hp->hp;
            if (floorKnown && FellOut(unit == championUnit, pos[1], floorY) && FallRuleOwns(r.falls)) {  // a boss was left out above
                // Out of the map: moved back out of both players' sight once, finished when it falls again (or has nowhere to
                // go); its tries spent, the rules below have it (a champion as solo's: never).
                if (now - r.lastStep < kCannotMoveSpacing) continue;
                const OutOfMapStep fall = OutOfMapNext(r.falls, now - lastMove);
                if (fall == OutOfMapStep::Wait) continue;
                const std::string cls = engine::ClassName(unit);
                const double under = (floorY - pos[1]) / 100.0;
                RM_LOGI("online combat: ticket=%llu %s fell out of the map (fall %d): at %.0f %.0f %.0f in %s, %.0f m under the floor (%.0f)",
                        static_cast<unsigned long long>(enemy.ticket), cls.c_str(), r.falls + 1, pos[0], pos[1], pos[2],
                        engine::CurrentActionName(unit).c_str(), under, floorY);
                r.lastStep = now;
                ++r.falls;
                std::optional<std::array<double, 3>> to;
                if (fall == OutOfMapStep::Move) {
                    const std::array<double, 3> nearPlayer = watchers.players[NearestWatcher(watchers, pos).first];
                    const auto backIn = [&](bool sameFloor) {
                        return [&, sameFloor](const std::array<double, 3>& p) {
                            const float at[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
                            return !maySee(at) && (!sameFloor || std::fabs(p[1] - nearPlayer[1]) <= kSameFloor);
                        };
                    };
                    to = session.Relocate(enemy.ticket, nearPlayer, backIn(true), false);
                    if (!to) to = session.Relocate(enemy.ticket, nearPlayer, backIn(false), false);
                }
                if (to) {
                    const float dest[3] = {static_cast<float>((*to)[0]), static_cast<float>((*to)[1]), static_cast<float>((*to)[2])};
                    const int copies = engine::WarpUnit(unit, dest);
                    RM_LOGI("%s", safetynets::RescueLine(safetynets::Net::FellOut,
                                                         Fmt("online ticket=%llu %s fell out of the map, %.0f m under it at %.0f %.0f %.0f; moved to %.0f %.0f %.0f (%d copies)",
                                                             static_cast<unsigned long long>(enemy.ticket), cls.c_str(), under, pos[0], pos[1], pos[2],
                                                             dest[0], dest[1], dest[2], copies))
                                      .c_str());
                    for (int k = 0; k < 3; ++k) r.anchor[k] = dest[k];
                    r.anchorAt = now;
                    r.hurtAt = now;
                    lastMove = now;
                } else {
                    const bool done = director::Damage(unit, hp->hp);
                    RM_LOGI("%s", safetynets::RescueLine(safetynets::Net::FellOut,
                                                         Fmt("online ticket=%llu %s fell out of the map %s, %.0f m under it at %.0f %.0f %.0f; %s",
                                                             static_cast<unsigned long long>(enemy.ticket), cls.c_str(),
                                                             fall == OutOfMapStep::Finish ? "again" : "with no point out of sight to move it to", under,
                                                             pos[0], pos[1], pos[2], done ? "finished so the arena can end" : "its damage was refused"))
                                      .c_str());
                }
                continue;
            }
            const float moved = std::sqrt(std::pow(pos[0] - r.anchor[0], 2.0f) + std::pow(pos[1] - r.anchor[1], 2.0f) +
                                          std::pow(pos[2] - r.anchor[2], 2.0f));
            if (fresh || moved > kStuckMove) {
                for (int k = 0; k < 3; ++k) r.anchor[k] = pos[k];
                r.anchorAt = now;
            }
            const auto [nearestIndex, away] = NearestWatcher(watchers, pos);
            const std::array<double, 3> nearest = watchers.players[nearestIndex];
            // A champion fight has no last-one rescue, but for his men's very last (guards_card.h LastOne).
            const bool lone = guards::LastOne(men, remaining, session.Champion() != nullptr, unit == championUnit);
            const double unhurt = now - std::max(r.hurtAt, rescueQuietSince);
            const bool otherFloor = std::fabs(pos[1] - static_cast<float>(nearest[1])) > static_cast<float>(kSameFloor);
            const LoneStep step = lone ? LastEnemyStep(unhurt, away, otherFloor, r.pulls, now - r.lastStep) : LoneStep::Wait;
            if (step == LoneStep::Finish) {
                const bool done = director::Damage(unit, hp->hp);
                RM_LOGI("%s", safetynets::RescueLine(safetynets::Net::LastEnemy,
                                                     Fmt("online ticket=%llu %s, the last one, %.0f m from the nearer player and unhurt %.0f s after %d pulls; %s",
                                                         static_cast<unsigned long long>(enemy.ticket), engine::ClassName(unit).c_str(), away / 100.0f,
                                                         unhurt, r.pulls, done ? "finished so the arena can end" : "its damage was refused"))
                                  .c_str());
                r.lastStep = now;
                continue;
            }
            const bool pull = step == LoneStep::Pull;
            // A dog no nearer to either player for 10 s behind a wall (stuck_enemies.h GroundClosing), as offline.
            bool groundStuck = false;
            if (unit != championUnit && session.GroundBound(enemy.ticket)) {
                r.closing.Step(away, r.hurtAt == now, now);
                if (r.closing.AskWalls(true, false, away, now)) r.closing.Walled(WalledFromAll(watchers.players, pos), now);
                groundStuck = r.closing.Stuck(true, false, away, now);
            }
            const bool stuck = StuckFar(lone, false, away, now - rescueQuietSince, now - r.anchorAt, session.InWater(enemy.ticket, pos[1])) ||
                               groundStuck;  // stuck_enemies.h, as offline
            if (!MoveDue(stuck, false, pull, false, now - r.lastStep, now - lastMove)) continue;
            if (maySee(pos)) continue;  // never before either player's eyes
            const float awayNow = away;
            const auto accept = [&](bool sameFloor) {
                return [&, sameFloor](const std::array<double, 3>& p) {
                    const float at[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
                    if (maySee(at)) return false;
                    if (pull) {  // nearer, never nearer than kLonePullMin
                        const float d = NearestWatcher(watchers, at).second;
                        if (d < kLonePullMin || d > awayNow - kStuckMove) return false;
                    }
                    return !sameFloor || std::fabs(p[1] - nearest[1]) <= kSameFloor;
                };
            };
            auto to = session.Relocate(enemy.ticket, nearest, accept(true), pull);
            if (!to) to = session.Relocate(enemy.ticket, nearest, accept(false), pull);
            if (!to) {
                if (pull) {  // no nearer point out of sight: counts as a pull, so it cannot wait forever
                    ++r.pulls;
                    r.lastStep = now;
                    RM_LOGI("online combat: ticket=%llu %s, the last one, %.0f m away: no nearer point out of sight (%d)",
                            static_cast<unsigned long long>(enemy.ticket), engine::ClassName(unit).c_str(), away / 100.0f, r.pulls);
                } else {
                    r.lastStep = now - 10.0;  // again in 5 s
                }
                continue;
            }
            const float dest[3] = {static_cast<float>((*to)[0]), static_cast<float>((*to)[1]), static_cast<float>((*to)[2])};
            const int copies = engine::WarpUnit(unit, dest);
            RM_LOGI("%s", safetynets::RescueLine(pull ? safetynets::Net::LastEnemy : safetynets::Net::StuckEnemy,
                                                 Fmt("online ticket=%llu %s %s %.0f s at %.0f %.0f %.0f, %.0f m from the nearer player; moved to %.0f %.0f %.0f (%d copies)",
                                                     static_cast<unsigned long long>(enemy.ticket), engine::ClassName(unit).c_str(),
                                                     pull ? "the last one, not being hurt" : groundStuck ? "no nearer to either player behind a wall" : "stuck",
                                                     groundStuck ? r.closing.NoNearerFor(now) : now - r.anchorAt, pos[0], pos[1], pos[2],
                                                     away / 100.0f, dest[0], dest[1], dest[2], copies))
                              .c_str());
            r.closing.Moved();
            for (int k = 0; k < 3; ++k) r.anchor[k] = dest[k];
            r.anchorAt = now;
            r.lastStep = now;
            lastMove = now;
            if (pull) {
                r.hurtAt = now;  // its wait for the next step starts over
                ++r.pulls;
            }
        }
        for (auto it = rescues.begin(); it != rescues.end();) it = live.count(it->first) ? std::next(it) : rescues.erase(it);
    }

    // A fallen player stays in the world until the next arena, and an enemy whose target (uEnemy +0x1BA4) is that body stays
    // on it: it goes for the one standing (coop_targets.h, as offline's RetargetFromFallen; 2026-11-30, the user: "executioners,
    // for example, still focus dead players": offline's check needs the local run's two seats and never ran online). Twice a
    // second, the host's enemies (it runs them all), the champion too (a stage's heavyweight, no boss scene); never one
    // holding him (mod.cpp HoldsFallenPlayer: a dog's killing bite was turned by the old names check). Every brain's own view
    // (mod.cpp UpdateFallenView) keeps them off him as they think; a line from here means one was still on him at the tick.
    double nextRetarget = 0.0;
    int retargetLogs = 0;
    void RetargetFromFallen(double now) {
        if (!tracker || now < nextRetarget) return;
        nextRetarget = now + 0.5;
        if (!falls.mask || falls.Wiped()) return;
        int standing = -1;
        for (int i = 0; i < context.players; ++i) {
            if (falls.mask & (1u << i)) continue;
            const auto hp = engine::ReadHp(context.actors[i].object);
            if (hp && hp->hp > 0) { standing = i; break; }
        }
        if (standing < 0) return;
        const auto instead = context.actors[standing].object;
        std::vector<std::uintptr_t> units;
        for (const auto& [unit, enemy] : tracker->live()) units.push_back(unit);
        if (championUnit && std::find(units.begin(), units.end(), championUnit) == units.end()) units.push_back(championUnit);
        for (const auto unit : units) {
            const auto hp = engine::ReadHp(unit);
            if (!hp || hp->hp <= 0) continue;
            const auto target = ReadOr<std::uintptr_t>(unit + re5::off::kEnemyTarget, 0);
            const int down = context.SeatFor(target);
            if (down < 0 || !(falls.mask & (1u << down)) || HoldsFallenPlayer(unit, target)) continue;
            if (!SafeStore<std::uintptr_t>(unit + re5::off::kEnemyTarget, instead)) continue;
            if (retargetLogs++ < 24) {
                RM_LOGI("online combat: %s (%s) left the fallen player %d for player %d", engine::ClassName(unit).c_str(),
                        engine::CurrentActionName(unit).c_str(), down + 1, standing + 1);
            }
        }
    }

    bool Actors(const netprobe::ArenaExchangeStatus& exchange, online_combat::Context& out) const {
        if (!exchange.armed || !exchange.localIsHost || exchange.localSlot >= 16 || exchange.peerSlot >= 16 ||
            exchange.localSlot == exchange.peerSlot) return false;
        const auto group = netprobe::CurrentGroup();
        if (!group.Pair() && (!group.Host() || group.members[0] != exchange.localSlot || group.members[1] != exchange.peerSlot))
            return false;
        const auto players = engine::ReadPlayers();
        out.players = group.players;
        out.actors = {};
        for (const auto& p : players.players) {
            if (!p.object || IsBackupPartner(p.object)) continue;
            const int seat = group.Pair() ? (p.control == 0 ? 0 : p.control == 2 ? 1 : -1) : group.RunSeat(p.number);
            if (seat < 0 || out.actors[seat].object || p.control != (seat ? 2 : 0)) return false;
            const auto member = group.Pair() ? (seat ? exchange.peerSlot : exchange.localSlot) : group.members[seat];
            out.actors[seat] = {p.object, member, p.control};
        }
        if (engine::LocalPlayer() != out.actors[0].object) return false;
        out.hostSlot = out.localSlot = exchange.localSlot;
        out.guestSlot = exchange.peerSlot;
        out.sessionVerified = out.actorMappingVerified = true;
        return online_combat::Valid(out);
    }

    const char* LiveProblem(const OnlineExperimentalStartup& startup, double now, std::vector<rm::PlayerSpot>& spots) const {
        if (!g || !startup.bridge || !std::isfinite(now) || g->matchGeneration != context.generation ||
            !g->match.inMatch || !director::NativeSpawnsBlocked()) return "The native arena ended.";
        bool host = false;
        if (!OnlineWaveConditions(now, host, spots, false, false) || !host || rmre5::host::OnlineStageKey() != startup.stage)
            return "The native arena, players or host became unavailable.";
        const auto ex = netprobe::GetArenaExchangeStatus();
        if (!ex.localReady || !ex.peerReady || !ex.hasSnapshot || ex.snapshotStale ||
            ex.snapshot.epoch != context.epoch || ex.snapshot.target != startup.budget ||
            ex.snapshot.phase != netprobe::ArenaPhase::Active) return "The online arena exchange is no longer ready.";
        online_combat::Context current{};
        current.epoch = context.epoch;
        current.generation = context.generation;
        if (!Actors(ex, current) || current.hostSlot != context.hostSlot || current.guestSlot != context.guestSlot ||
            current.players != context.players || current.actors != context.actors)
            return "The native player binding changed.";
        return nullptr;
    }

    void ObserveFalls(online_run::HostSession& session, double now) {
        if (const auto* run = session.controller(); context.players > 2 && run && !run->state().arenas.empty()) {
            const auto& a = run->state().arenas.back();
            if (a.bonus_done > metMissions && a.bonus_last_seat >= 0 && a.bonus_last_seat < context.players) {
                ++missionPicks[a.bonus_last_seat];
                metMissions = a.bonus_done;
            }
        }
        for (int seat = 0; seat < context.players; ++seat) {
            const auto unit = context.actors[seat].object;
            const auto hp = engine::ReadHp(unit);
            if (!hp || hp->max <= 0) continue;
            session.ObserveHealth(seat, std::max(0, hp->hp), hp->max, now, OnlineMaxShareApplied(seat));
            // As the death hooks read it (2026-12-21): the guest's copy after U-8's kill has neither the mark nor a die action, so
            // its fall waited out the rescue's 60 s, the enemies on the body all the while.
            const auto signs = OnlineDeathSigns(unit, hp->hp);
            // Attribute a recovery to the member actually rescued. A second zero-HP
            // sample is not another down, and a confirmed death cannot be a rescue.
            if (context.players > 2 && !(falls.mask & (1u << seat))) {
                const bool down = hp->hp <= re5::off::kPlayerDownAtHp || signs.Dead();
                if (down && !needsRescue[seat] && downs[seat] < 10000) ++downs[seat];
                if (!down && needsRescue[seat] && rescued[seat] < 10000) ++rescued[seat];
                needsRescue[seat] = down;
            }
            if (falls.Observe(seat, std::max(0, hp->hp), signs.Dead(), now)) {
                session.PlayerFell(seat, now);
                RM_LOGI("online combat: confirmed player %d fell, arena=%llu (health %d%s%s%s)", seat + 1,
                        static_cast<unsigned long long>(context.epoch), hp->hp, signs.mark ? ", the death mark" : "",
                        signs.inDeath ? ", in death" : "", signs.dieAction ? ", a die action" : "");
            }
        }
    }

    bool Publish(OnlineExperimentalStartup& startup, netprobe::ArenaPhase phase, int remaining) {
        if (!startup.epoch || startup.sequence == UINT32_MAX || remaining < 0 ||
            static_cast<std::uint32_t>(remaining) > startup.budget) return false;
        ++startup.sequence;
        bool sent = true;
        const int count = netprobe::GroupSize();
        for (int seat = 1; seat < count; ++seat) {
            netprobe::PeerScope select(seat - 1);
            sent &= PublishFor(startup, phase, remaining, seat);
        }
        return sent;
    }

    // One sequence across the group. The two personal blocks are the host and this recipient.
    bool PublishFor(OnlineExperimentalStartup& startup, netprobe::ArenaPhase phase, int remaining, int recipient) {
        const std::array<int, 2> seats{0, recipient};
        netprobe::ArenaSnapshot snapshot{startup.epoch, startup.sequence, startup.budget,
                                        static_cast<std::uint32_t>(remaining), phase, startup.stage, playerDied};
        if (const auto* session = startup.bridge ? startup.bridge->Session() : nullptr) snapshot.look = session->ArenaLook();
        snapshot.players = static_cast<std::uint8_t>(netprobe::GroupSize());
        if (phase == netprobe::ArenaPhase::Aborted) snapshot.wipe = wipe;
        if ((phase == netprobe::ArenaPhase::Active || phase == netprobe::ArenaPhase::Cleared) && startup.bridge) {
            if (const auto* session = startup.bridge->Session()) snapshot.earnedHealHp = session->EarnedHealHp(recipient);
            if (snapshot.players > 2) snapshot.aheri = HostAheriAwards(startup.epoch, recipient);
        }
        snapshot.fallenSeats = static_cast<std::uint8_t>(falls.mask | (phase == netprobe::ArenaPhase::Cleared ? clearRecovery : 0));
        if (phase == netprobe::ArenaPhase::Active && startup.bridge) {
            const double now = Now();
            auto* session = startup.bridge->Session();
            if (session) snapshot.hud = session->CombatHud(now, recipient);
            if (snapshot.hud) {
                for (std::size_t i = 0; i < seats.size(); ++i) snapshot.hud->seats[i].offense = personal[seats[i]].Snapshot(now);
                // M11b B6: each seat's charm stacks (the guest's shadow run mirrors its own) and the guest's last applied use.
                netprobe::ArenaSpecials specials;
                for (std::size_t i = 0; i < seats.size(); ++i) {
                    session->WithSeatRun(seats[i], [&](rm::RunController& run) {
                        specials.stacks[i] = static_cast<std::uint8_t>(std::clamp(run.CharmStacks(), 0, 255));
                    });
                }
                if (const auto guest = netprobe::TakeGuestSpecials(startup.epoch)) specials.guestAck = guest->applied;
                // Josh's backup partners' slots (desk josh-online; Two Joshes, 2026-12-23: Jill's beside Sheva's).
                const auto allies = OnlineAllySlotsForHeartbeat(startup.epoch);
                specials.ally = allies[0];
                specials.ally2 = allies[1];
                OnlineBackupRefusalsForHeartbeat(startup.epoch, specials);  // calls that brought nobody (josh-skill-online)
                snapshot.hud->specials = specials;
                // o-looks (2026-12-20): each seat's named guns, for both PCs to dress them in their mods' models. A seat
                // whose run can't be read this tick keeps its last mask (g_hostNamedMasks), so no look comes off for one tick.
                for (const int seat : seats) {
                    auto& mask = g_hostNamedMasks[static_cast<std::size_t>(seat)];
                    (void)session->WithSeatRun(seat, [&](rm::RunController& run) {
                        mask = online_gun_looks::Mask(*g->content, run.state().weapons);
                    });
                }
                snapshot.hud->named = {g_hostNamedMasks[0], g_hostNamedMasks[recipient]};
                // The guest's perks at work, for the icons beside its health (the Custom UI workshop, 2026-12-20).
                (void)session->WithSeatRun(recipient, [&](rm::RunController& run) {
                    const auto hp = engine::ReadHp(context.actors[recipient].object);
                    const auto share = hp && hp->max > 0 ? std::optional<double>(static_cast<double>(std::max(0, hp->hp)) / hp->max) : std::nullopt;
                    snapshot.hud->perks = ownhud::PerksToWire(*g->content, run.ActivePerks(now, share));
                });
                // The enemies its elements hold, for the guest's tints (M11b B6).
                if (auto statuses = OnlineElementStatuses(now); statuses.count) snapshot.hud->statuses = statuses;
                // How the host's own player looks, for the guest's copy of him (2026-11-30: his Uroboros, his moves, his bursts).
                snapshot.hud->look = WeskerLocalLook();
                snapshot.hud->cue = SkillCueForArena(startup.epoch);
                if (snapshot.players > 2) {
                    for (int source = 1; source < snapshot.players; ++source) {
                        if (source == recipient) continue;
                        netprobe::PeerScope select(source - 1);
                        if (const auto guest = netprobe::TakeGuestSpecials(startup.epoch))
                            snapshot.hud->guestCues[source - 1] = guest->cue;
                    }
                }
                // The arrows the guest has earned here (Krauser's, 2026-11-30): its game adds the new ones to its bow.
                snapshot.hud->guestArrows = HostGuestArrows(*session, startup.epoch);
                // The guest's rounds back from its headshots (M11b B3, 2026-11-30): its game adds the new ones to its magazine.
                snapshot.hud->guestRounds = HostGuestRounds(startup.epoch);
                // The host's live elites (M11b B6, 2026-11-30): the guest's copies take their looks and threats from it.
                snapshot.hud->elites = HostElites();
                // Its variants, mods folder enemies and big ones breaking in (2026-12-23, desk new-enemies-online), for the guest's copies.
                if (auto units = HostUnits(); units.count) snapshot.hud->units = units;
                // Its champion's enrage, armor and network id (2026-12-21, the workshop's B), for the guest's copy and both bars.
                if (snapshot.hud->champion && championUnit && snapshot.hud->champion->kind != netprobe::kRealBossKind)
                    HostChampionBlock(*snapshot.hud->champion, championUnit, championId);
                // Its Nightmare (2026-12-23, NIGHTMARE online): the guest's copies of its two bosses and both PCs' bars.
                snapshot.hud->nightmare = HostNightmareBlock();
                // What the guest's perks and outfit earned it here (2026-12-21): its own PC gives it to its player.
                snapshot.hud->traits = OnlineTraitsForHeartbeat(*session, startup.sittingEpoch);
                // The guest's character skill as its seat counts it, and the host's Field Surgery on the guest (2026-12-10).
                snapshot.hud->skills = HostGuestSkills(*session, now);
            }
        }
        if (phase == netprobe::ArenaPhase::Cleared && startup.bridge) {
            auto* session = startup.bridge->Session();
            // The arena this session finished, not the run's last result: a "?" stop settled in the intermission has one of
            // its own, and the wire refuses a clear whose result changes (2026-12-09, lobby 243750444682252).
            if (const auto* finished = session ? session->FinishedArenaResult() : nullptr) {
                const auto& r = *finished;
                snapshot.result = netprobe::ArenaClear{r.rating, static_cast<std::uint32_t>(r.time_seconds),
                    static_cast<std::uint32_t>(r.kills), static_cast<std::uint32_t>(std::ceil(r.damage_taken)),
                    r.supplies_awarded, r.credits_accrued};
                snapshot.result->groupContinues = snapshot.players > 2 && r.arena < session->controller()->state().arena_count;
                // Every guest follows the same decision even if the native partner failed to spawn locally.
                const auto backup = OnlineAllySlotsForHeartbeat(startup.epoch);
                snapshot.result->nativeBackup = snapshot.players == 2 ? (backup[0] || backup[1]) :
                                                snapshot.players == 3 && backup[0] != 0;
                snapshot.result->cut = r.cut;  // END THIS ARENA online (2026-12-09): the guest's earnings say so too
                if (session->controller()->state().own_wallets) {  // each player's part of the Naira
                    const auto part = [&](std::size_t seat) {
                        return static_cast<std::uint32_t>(std::clamp<std::int64_t>(r.seat_supplies[seat], 0, UINT32_MAX));
                    };
                    snapshot.result->own = {{part(0), part(recipient)}};
                }
                if (r.score > 0) {
                    const auto u32 = [](std::int64_t v) { return static_cast<std::uint32_t>(std::clamp<std::int64_t>(v, 0, UINT32_MAX)); };
                    snapshot.result->score = netprobe::ArenaClearScore{u32(r.score), u32(r.score_par), u32(r.bonus_untouched),
                                                                       u32(r.bonus_quick), u32(r.bonus_finisher), r.plus};
                }
                // Its Bonus Time cards, for the BONUS TIME row on both screens.
                const auto few = [](int n) { return static_cast<std::uint8_t>(std::clamp(n, 0, 255)); };
                const auto paid = [](std::int64_t v) { return static_cast<std::uint32_t>(std::clamp<std::int64_t>(v, 0, UINT32_MAX)); };
                if (r.bonus_given > 0) {
                    snapshot.result->bonus = netprobe::ArenaClearBonus{few(r.bonus_given), few(r.bonus_done), few(r.bonus_missed),
                                                                       paid(r.bonus_points), paid(r.bonus_naira)};
                    if (snapshot.result->own)
                        snapshot.result->bonus->credits = netprobe::WalletPartsFor(r.bonus_credits, r.bonus_naira, snapshot.players, recipient);
                }
                // The stage's end as solo's (2026-12-21, the "Online: the same run as solo" workshop's V): its best chain, hits
                // taken, deaths and the stop's contract, for WHAT YOU DID and the CONTRACT line on both screens.
                const auto u16 = [](int v) { return static_cast<std::uint16_t>(std::clamp(v, 0, 65535)); };
                netprobe::ArenaClearDetail detail;
                detail.bestChain = u16(r.best_chain);
                detail.hits = u16(r.hits);
                detail.meleeKills = u16(r.melee_kills);
                detail.deaths = few(r.deaths);
                detail.contract = r.contract == "melee" ? 1 : r.contract == "no_hit" ? 2 : 0;
                if (detail.contract) {
                    const auto* run = session->controller();
                    detail.contractDone = r.contract_done;
                    detail.contractPick = !r.style && run && r.arena < run->state().arena_count;  // a reward screen follows
                    detail.contractTarget = u16(r.contract_target);
                    detail.contractNaira = paid(r.contract_naira);
                    detail.contractDeposit = paid(r.contract_deposit);
                    if (snapshot.result->own)
                        detail.deposits = netprobe::WalletPartsFor(r.seat_deposits, r.contract_deposit, snapshot.players, recipient);
                    if (const auto tier = rm::ParseRarity(r.contract_reward))
                        detail.contractReward = static_cast<std::uint8_t>(rm::RarityIndex(*tier) + 1);
                } else if (r.round_pay > 0) {  // the Quartermaster's Bet (2026-12-22, card E): THE BET line on both screens
                    netprobe::SetBetClear(detail, r.rounds_kept, r.round_pay, r.rounds_naira);
                    RM_LOGI("bet: online host: arena %d's clear: %d rounds kept by the team, %lld Naira a round: %lld Naira%s", r.arena,
                            r.rounds_kept, static_cast<long long>(r.round_pay), static_cast<long long>(r.rounds_naira),
                            r.rounds_naira > 0 ? "" : " (ended early or none kept)");
                } else if (const std::uint8_t rule = online_rule::Wire(weaponsrule::Parse(r.rule)); rule != 0) {
                    // Wesker's Test (2026-12-22, card E): its PASSED or FAILED line on both screens, what its clear paid.
                    detail.contract = netprobe::kRuleDetail;
                    detail.contractTarget = rule;
                    detail.contractDone = r.rule_done;
                    detail.contractNaira = r.rule_done ? paid(r.rule_naira) : 0;
                    RM_LOGI("rule: online host: arena %d's clear: %s %s: %lld Naira%s%s", r.arena, r.rule.c_str(),
                            r.rule_done ? "passed" : "failed (ended early)", static_cast<long long>(r.rule_naira),
                            r.rule_perk.empty() ? "" : ", perk ", r.rule_perk.c_str());
                } else if (r.hold_seconds > 0.0 || r.crate) {
                    // The Signal Flare (2026-12-22, card E; online_flare.h): its RING HELD or LOST, CRATE TAKEN, LEFT or LOST line
                    // on both screens, and whether its pick comes.
                    const bool hold = r.hold_seconds > 0.0;
                    const bool lost = !hold && !r.crate_taken && session->FlareCrate() == online_flare::Crate::Lost;
                    const auto* run = session->controller();
                    detail.contract = netprobe::kFlareDetail;
                    detail.contractTarget = hold ? 1 : lost ? 3 : 2;
                    detail.contractDone = hold ? r.held >= r.hold_seconds : r.crate_taken;
                    detail.contractPick = detail.contractDone && run && r.arena < run->state().arena_count;
                    RM_LOGI("flare: online host: arena %d's clear: %s%s", r.arena,
                            hold ? (detail.contractDone ? "the ring held" : Fmt("the ring lost (%.0f of %.0f s held)", r.held, r.hold_seconds).c_str())
                                 : r.crate_taken ? "the crate taken" : lost ? "the crate never stood" : "the crate left",
                            detail.contractPick ? ", its pick comes" : "");
                }
                // Each player's kills by kind and whether they were hit (the workshop's L): their CAREER's counts and the run's
                // end's feats on their own PC.
                detail.seats = {seatKills[0], seatKills[recipient]};
                for (auto& k : detail.seats)  // none above the result's own count (a kill told on its card alone)
                    for (std::uint16_t* n : {&k.headshots, &k.melee, &k.explosive, &k.handgun}) *n = std::min(*n, u16(r.kills));
                if (const auto* run = session->controller()) {
                    for (const auto& a : run->state().arenas)
                        if (a.arena == r.arena) {
                            FinishReport(a);
                            for (std::size_t i = 0; i < detail.seats.size(); ++i) detail.seats[i].hit = a.seat_damage_taken[seats[i]] > 0.0;
                        }
                }
                // Every achievement online (2026-12-28, desk next-things-for-online's A), read once at the first publish (ClearFeats):
                // Blitz the team's, as solo's par; each player's blast and boss hits; and each player's build at this clear, for All
                // of It and Old Reliable at their run's end (the guest's run is the host's seat 1: its shadow has no stats or gun levels).
                if (!clearFeats || clearFeats->arena != r.arena) {
                    ClearFeats f;
                    f.arena = r.arena;
                    const auto* run = session->controller();
                    f.halfPar = run != nullptr && !r.cut && run->ArenaHalfPar(r.time_seconds);
                    for (int seat = 0; seat < context.players; ++seat) {
                        const auto build = session->SeatBuildFeats(seat);
                        auto& k = f.seats[static_cast<std::size_t>(seat)];
                        k.bestBlast = seatKills[static_cast<std::size_t>(seat)].bestBlast;
                        k.bossKnife = seatKills[static_cast<std::size_t>(seat)].bossKnife;
                        k.bossOther = seatKills[static_cast<std::size_t>(seat)].bossOther;
                        k.statsFull = build.stats_full;
                        k.topLevel = static_cast<std::uint8_t>(std::clamp(build.top_level, 0, 255));
                    }
                    clearFeats = f;
                }
                detail.halfPar = clearFeats->halfPar;
                for (std::size_t i = 0; i < detail.seats.size(); ++i) {
                    const auto& k = clearFeats->seats[seats[i]];
                    detail.seats[i].bestBlast = k.bestBlast;
                    detail.seats[i].bossKnife = k.bossKnife;
                    detail.seats[i].bossOther = k.bossOther;
                    detail.seats[i].statsFull = k.statsFull;
                    detail.seats[i].topLevel = k.topLevel;
                }
                // GIANT SLAYERS (Project Bingo online, 2026-12-25): who climbed El Gigante in this arena, the climb record's RE5
                // player slot against each seat's (game work; each PC's achievements read their own seat).
                if (const std::uint8_t riders = OnlineGiantRiders()) {
                    const auto slots = OnlineSeatSlots();
                    const online_bingo::Climbers c = OnlineGiantClimbers();
                    const auto group = netprobe::CurrentGroup();
                    detail.seats[0].climbed = group.Pair() ? c.host : (riders & (1u << group.seats[0])) != 0;
                    detail.seats[1].climbed = group.Pair() ? c.guest : (riders & (1u << group.seats[recipient])) != 0;
                    RM_LOGI("online bingo: host: El Gigante was climbed by players %02X this arena (RE5's slots: the host's %d, the guest's %d): %s",
                            static_cast<unsigned>(riders), slots ? slots->first : -1, slots ? slots->second : -1,
                            c.host && c.guest ? "both" : c.host ? "the host" : c.guest ? "the guest" : "neither, by these slots");
                }
                snapshot.result->detail = detail;
            }
        }
        if (snapshot.wipe || snapshot.result) snapshot.team = report;
        if (netprobe::PublishPeerSnapshot(snapshot)) return true;
        LogRefusedFrame(snapshot);
        return false;
    }

    // Why a frame did not go, once an epoch and phase: the wire's own checks give no reason (2026-12-09, the stop's result
    // sent in the clear's place could only be read from the code). The window's last frame against this one.
    static void LogRefusedFrame(const netprobe::ArenaSnapshot& s) {
        static std::uint64_t loggedEpoch = 0;
        static int loggedPhase = -1;
        if (loggedEpoch == s.epoch && loggedPhase == static_cast<int>(s.phase)) return;
        loggedEpoch = s.epoch;
        loggedPhase = static_cast<int>(s.phase);
        const auto clear = [](const std::optional<netprobe::ArenaClear>& r) {
            if (!r) return std::string("none");
            char text[160];
            std::snprintf(text, sizeof text, "rating %d, %u s, %u kills, %u damage, %lld supplies, %lld credits, score %u%s",
                          static_cast<int>(r->rating), r->seconds, r->kills, r->damage, static_cast<long long>(r->supplies),
                          static_cast<long long>(r->credits), r->score ? r->score->score : 0u, r->cut ? ", cut" : "");
            return std::string(text);
        };
        const auto ex = netprobe::GetArenaExchangeStatus();
        const auto& last = ex.snapshot;
        RM_LOGW("online combat: frame %u (phase %d, epoch %llu, %u left) not sent: exchange %s, local %s, peer %s; the last sent: %s"
                "frame %u, phase %d, epoch %llu, %u left; results: last %s, this %s; earned heals: last %u/%u, this %u/%u",
                s.sequence, static_cast<int>(s.phase), static_cast<unsigned long long>(s.epoch), s.remaining,
                ex.armed ? "armed" : "not armed", ex.localReady ? "ready" : "not ready", ex.peerReady ? "ready" : "not ready",
                ex.hasSnapshot ? "" : "(none) ", last.sequence, static_cast<int>(last.phase),
                static_cast<unsigned long long>(last.epoch), last.remaining, clear(last.result).c_str(), clear(s.result).c_str(),
                last.earnedHealHp[0], last.earnedHealHp[1], s.earnedHealHp[0], s.earnedHealHp[1]);
    }

    void Stop(OnlineExperimentalStartup& startup, const char* reason) {
        if (aborted || cleared) return;
        aborted = true;
        g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
        error = reason ? reason : "Online arena stopped.";
        const auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        const auto* run = session ? session->controller() : nullptr;
        if (playerDied && falls.Wiped() && run && run->phase() == rm::Phase::RunFailed && !run->state().arenas.empty()) {
            const auto& a = run->state().arenas.back();
            // Its time for the boards' unfinished arena (2026-12-21): from its start to now (the wipe ends it here).
            const double went = std::max(0.0, (a.end_time > a.start_time ? a.end_time : Now()) - a.start_time);
            FinishReport(a);
            wipe = netprobe::ArenaWipe{static_cast<std::uint32_t>(a.player_kills), a.credits_accrued,
                                       static_cast<std::uint32_t>(std::min(went, 4.0e9))};
        }
        const int remaining = session ? session->remaining() :
            (g->onlineWave.displayRemaining >= 0 ? g->onlineWave.displayRemaining : static_cast<int>(startup.budget));
        if (startup.bridge) startup.bridge->Stop(error.c_str());
        ++startup.abortAttempts;
        startup.abortAnnounced = Publish(startup, netprobe::ArenaPhase::Aborted, remaining);
        if (!startup.abortAnnounced)
            RM_LOGW("online combat: could not publish abort");
        g->onlineWave.displayPhase = 3;
        g->onlineWave.displayRemaining = remaining;
        g->onlineWave.message = error;
        if (tracker && tracker->size()) g->onlineWave.message += " Arena enemies may remain.";
        g->toasts.Push("Online arena stopped: " + g->onlineWave.message);
        RM_LOGW("online combat: stopped: %s", error.c_str());
    }

    // A saved run back at a won arena's reward (OnlineExperimentalStartup::wonStart): how long it is "running" on the wire.
    static constexpr double kWonStartSeconds = 2.0;
    double wonUntil = 0.0;

    bool Begin(OnlineExperimentalStartup& startup, double now) {
        if (started || aborted || !startup.host || !startup.bridge ||
            startup.bridge->phase() != online_startup::Phase::HostPrepared || !startup.epoch ||
            startup.generation != g->matchGeneration || !director::NativeSpawnsBlocked()) return false;
        const auto exchange = netprobe::GetArenaExchangeStatus();
        bool host = false;
        std::vector<rm::PlayerSpot> spots;
        context.epoch = startup.epoch;
        context.generation = startup.generation;
        if (!OnlineWaveConditions(now, host, spots) || !host || !exchange.localReady || !exchange.peerReady ||
            !exchange.hasSnapshot || exchange.snapshotStale || exchange.snapshot.epoch != startup.epoch ||
            exchange.snapshot.phase != netprobe::ArenaPhase::Preparing || !Actors(exchange, context)) return false;
        falls.players = context.players;
        tracker = std::make_unique<online_stage_combat::Tracker>(context, true);
        if (!tracker->valid() || !Publish(startup, netprobe::ArenaPhase::Active, static_cast<int>(startup.budget))) {
            Stop(startup, "Combat could not be activated."); return false;
        }
        startup.bridge->Tick(now);
        auto* session = startup.bridge->Session();
        if (session && session->ResumedCleared() != startup.wonStart) session = nullptr;
        if (!session || (!startup.wonStart && !session->active()) || session->OpeningBudget() != startup.budget) {
            Stop(startup, "The online run could not start."); return false;
        }
        if (startup.wonStart) {
            // A won arena's save: the guest's start needs an arena running, so it is told so for a moment, then won (Tick).
            started = true;
            startedAt = now;
            wonUntil = now + kWonStartSeconds;
            nextSnapshot = now;
            lastActivity = now;
            g->onlineWave.displayPhase = 1;
            g->onlineWave.displayRemaining = 0;
            g->onlineWave.message = "Back to your arena's reward.";
            RM_LOGI("online resume: host: arena %d was won before the save (epoch %llu): its reward comes back in %.0f s", g->onlineWave.arenaNumber,
                    static_cast<unsigned long long>(context.epoch), kWonStartSeconds);
            return true;
        }
        for (int seat = 0; seat < context.players; ++seat) {
            const auto hp = engine::ReadHp(context.actors[seat].object);
            if (!hp || hp->max <= 0 || hp->hp < 0 || hp->hp > hp->max) {
                Stop(startup, "Could not verify the players' starting health."); return false;
            }
            session->ObserveHealth(seat, hp->hp, hp->max, now, OnlineMaxShareApplied(seat));
        }
        started = true;
        startedAt = now;
        g_onlineCombatBindsHits.store(true, std::memory_order_relaxed);
        nextSpawn = now + kDirectorGraceSeconds;
        nextSnapshot = now; // publish the newly activated run, including its HUD
        lastActivity = now;
        g->onlineWave.displayPhase = 1;
        SayArenaBegan(g->onlineWave.arenaNumber);  // the announcer on the host's PC (the guest's as its arena goes active)
        g->onlineWave.displayRemaining = session->remaining();
        g->onlineWave.message = "Online Rogue arena in progress.";
        RM_LOGI("online combat: started epoch=%llu enemies=%d at once %d", static_cast<unsigned long long>(context.epoch), session->remaining(),
                session->alive_cap());
        return true;
    }

    online_stage_combat::Presence ObserveEnemy(const online_combat::Enemy& enemy,
                                               const std::optional<std::vector<std::uintptr_t>>& units, Watch& watch) const {
        using online_stage_combat::Presence;
        const auto registered = director::RegisteredDynamicEnemy(enemy.networkId);
        if (!registered) return Presence::Unknown;
        if (*registered != enemy.object) {
            return units && std::find(units->begin(), units->end(), enemy.object) == units->end()
                ? Presence::Missing : Presence::Unknown;
        }
        const auto hp = engine::ReadHp(enemy.object);
        if (!hp || (ReadOr<std::uint32_t>(enemy.object + 0xD80, 0) & 0xFFFFu) != enemy.networkId ||
            director::RegisteredDynamicEnemy(enemy.networkId) != registered) return Presence::Unknown;
        watch.lastHp = hp->hp;
        return hp->hp > 0 ? Presence::Alive : Presence::Dead;
    }

    // `seat`'s hit took `amount` of `unit`'s health (Tag Team's two hands on one enemy; Double Trouble's share of a boss).
    void NoteHurt(online_run::HostSession& session, std::uintptr_t unit, int seat, int amount, int max, double now) {
        const auto* enemy = tracker && seat >= 0 && seat < context.players && amount > 0 ? tracker->Find(unit) : nullptr;
        if (!enemy) return;
        auto& watch = watches[enemy->ticket];
        watch.hurtBy |= 1u << seat;
        if (watch.hurtSeat != seat) watch.previousHitter = watch.hurtSeat;
        watch.hurtSeat = seat;
        watch.hurtAt = now;
        if (unit == boss.unit || unit == championUnit || (context.players > 2 && unit && unit == NightmareSecondUnit()))
            session.WithSeatRun(seat, [&](rm::RunController& run) { run.NoteBonusBossHurt(amount, max, now); });
    }

    // An enemy in a player's hold: the nearer player's.
    void WatchHold(std::uintptr_t unit, Watch& watch, double now) const {
        const auto hold = killcredit::HoldOf(engine::CurrentActionName(unit));
        if (!hold.held) return;
        float at[3], p[3];
        UnitPosition(unit, at);
        double best = 1.0e18;
        for (int seat = 0; seat < context.players; ++seat) {
            if (!context.actors[seat].object) continue;
            UnitPosition(context.actors[seat].object, p);
            const double d = std::hypot(p[0] - at[0], p[2] - at[2]);
            if (d < best) best = d, watch.heldSeat = seat;
        }
        watch.heldFromBehind = hold.back;
        watch.heldAt = now;
    }

    // A death no hit of a player's made, as the Bonus Time card counts it (rm::KillEvent::card): held in a player's move, that
    // player's melee kill; else the player's who hurt it a moment ago (a burn, a fall).
    std::optional<rm::KillEvent::CardFacts> CardFactsOf(std::uintptr_t unit, const Watch& watch, double now) const {
        rm::KillEvent::CardFacts f;
        if (watch.heldSeat >= 0 && now - watch.heldAt < 3.0) {
            f.seat = watch.heldSeat;
            f.melee = true;
            f.from_behind = watch.heldFromBehind;
            f.knee = KneeShot(unit, now);
        } else if (watch.hurtSeat >= 0 && now - watch.hurtAt < kSpecialKillCredit) {
            f.seat = watch.hurtSeat;
        } else {
            return std::nullopt;
        }
        if (const auto hp = engine::ReadHp(context.actors[static_cast<std::size_t>(f.seat)].object); hp && hp->max > 0)
            f.hp_fraction = static_cast<double>(hp->hp) / hp->max;
        return f;
    }

    void Scan(OnlineExperimentalStartup& startup, online_run::HostSession& session, double now) {
        using online_stage_combat::Presence;
        using online_stage_combat::Recovery;
        const auto units = ReadOnlineArenaUnits();
        std::vector<std::pair<online_combat::Enemy, Recovery>> resolved;
        waitingForEnemies = false;
        for (const auto& [unit, enemy] : tracker->live()) {
            auto& watch = watches[enemy.ticket];
            const auto observed = ObserveEnemy(enemy, units, watch);
            if (observed == Presence::Alive || observed == Presence::Dead) WatchHold(unit, watch, now);
            if (observed != watch.previous && observed != Presence::Alive) {
                RM_LOGI("online combat: checking ticket=%llu unit=%08X id=%u state=%d last_hp=%d list_read=%d",
                        static_cast<unsigned long long>(enemy.ticket), static_cast<unsigned>(unit),
                        static_cast<unsigned>(enemy.networkId), static_cast<int>(observed), watch.lastHp, units.has_value());
            }
            watch.previous = observed;
            const auto recovery = watch.recovery.Observe(observed, now);
            if (recovery == Recovery::Continue) continue;
            if (recovery == Recovery::Wait) waitingForEnemies = true;
            else resolved.emplace_back(enemy, recovery);
        }
        for (const auto& [enemy, recovery] : resolved) {
            if (recovery == Recovery::CountDeath && boss.unit && enemy.ticket == boss.ticket && BossKeepsLastPoint(session)) {
                // A phase left (or down), or a boss that counts at its last point: at 0 by something outside the hits'
                // last-point rule; back to 1, it goes down or counts there (DriveBossPhases).
                SafeStore<std::int16_t>(enemy.object + re5::off::kHp, 1);
                RM_LOGW("online boss: host: the %s read 0 while its last point is kept: back to 1 (%s)", boss.name.c_str(),
                        online_bosses::CountsAtLastPoint(boss.cls) ? "it counts dead there" : "it goes down");
                continue;
            }
            if (recovery == Recovery::CountDeath) {
                rm::KillEvent event;
                event.now = now;
                const std::string cls = engine::ClassName(enemy.object);
                event.enemy_class = cls.empty() ? std::string("uEm10") : cls;  // M11b B7: more enemies than the Town Majini
                if (const auto hp = engine::ReadHp(enemy.object)) event.target_hp_max = hp->max;
                // M11b B6: a death within kSpecialKillCredit of a special's hit is that special's player's (the hit took health
                // outside the game's own hits, so no native kill names its attacker).
                std::uintptr_t attacker = 0;
                const char* evidence = "native health";
                if (const auto credit = g_onlineSpecialCredit.find(enemy.object); credit != g_onlineSpecialCredit.end() &&
                    now - credit->second.second < kSpecialKillCredit && credit->second.first >= 0 && credit->second.first < context.players) {
                    attacker = context.actors[static_cast<std::size_t>(credit->second.first)].object;
                    evidence = "a special";
                }
                // A melee move's (Krauser's arm, either seat): a melee kill (his arrows back).
                if (const auto arm = g_meleeSpecialVictims.find(enemy.object); attacker && arm != g_meleeSpecialVictims.end() &&
                    now - arm->second < kSpecialKillCredit)
                    event.was_melee = true;
                event.card = CardFactsOf(enemy.object, watches[enemy.ticket], now);
                // Held in a player's move (the neck snap, a throw), or burnt or fallen after a player's hit: that player's kill,
                // perks and all, as split screen has it (2026-12-21, the "Online: the next steps" workshop; ReportEnemyDeath). Not
                // the adds that go down with their boss: the mod puts those down.
                if (!attacker && event.card && championFellAt < 0.0 && bossFellAt < 0.0) {
                    const auto& f = *event.card;
                    const auto credit = online_traits::CreditOf(false, -1, -1, f.melee ? f.seat : -1, f.seat);
                    if (credit.kill) {
                        attacker = context.actors[static_cast<std::size_t>(credit.seat)].object;
                        evidence = f.melee ? "held in a player's move" : "after a player's hit";
                        event.was_melee = f.melee;
                        event.from_behind = f.from_behind;
                        event.knee = f.knee;
                        event.killer_hp_fraction = f.hp_fraction;
                    }
                }
                // An elemental gun's burn, poison, jump or blast killed it (ElementDamage: either seat's proc, applied here): an
                // elemental gun's kill to the Bonus Time card, as solo's (ReportEnemyDeath; a tester's Plague flamethrower,
                // 2026-12-26). The game's own flame hits come here; the mod's own flame (DriveFlameStream) deals its damage itself.
                if (const auto blow = TakeModBlow(enemy.object, now, attacker != 0, event.card && event.card->melee)) {
                    event.by_element = blow->damage.elemental;
                    if (event.by_element) evidence = "an element's, an elemental gun's kill";
                    // The flame names its gun, as solo's (ReportEnemyDeath) and the host's own native kills (NativeKillEvent): its
                    // kill's procs, kind and missions are the flamethrower's, in its seat's run (the second read, 2026-12-28).
                    if (!blow->damage.gun.empty()) {
                        event.weapon_id = blow->damage.gun;
                        event.weapon_instance_id = blow->damage.instance;
                        evidence = "the flamethrower's own flame";
                    }
                }
                CountDeath(startup, session, enemy, std::move(event), evidence, attacker, attacker != 0, true, false);
                if (aborted || cleared) return;
            } else if (recovery == Recovery::Replace && session.RetireMissing(enemy.ticket) && tracker->RetireMissing(enemy)) {
                watches.erase(enemy.ticket);
                lastActivity = now;
                RM_LOGI("online combat: replacing removed enemy ticket=%llu id=%u remaining=%d",
                        static_cast<unsigned long long>(enemy.ticket), static_cast<unsigned>(enemy.networkId), session.remaining());
            } else {
                RM_LOGW("online combat: could not reconcile ticket=%llu unit=%08X id=%u state=%d",
                        static_cast<unsigned long long>(enemy.ticket), static_cast<unsigned>(enemy.object),
                        static_cast<unsigned>(enemy.networkId), static_cast<int>(recovery));
                Stop(startup, "The game could not verify an arena enemy's status.");
                return;
            }
        }
    }

    // The won arena's few moments of "running" on the wire, then its clear again: the same result, nothing spawned or paid.
    void TickWonStart(OnlineExperimentalStartup& startup, double now) {
        auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        if (!session || !session->ResumedCleared()) {
            Stop(startup, "The saved run's reward could not be opened."); return;
        }
        if (now < wonUntil) {
            if (now < nextSnapshot) return;
            if (!Publish(startup, netprobe::ArenaPhase::Active, static_cast<int>(startup.budget))) {
                Stop(startup, "Arena state could not be sent."); return;
            }
            nextSnapshot = now + 0.4;
            return;
        }
        if (!Publish(startup, netprobe::ArenaPhase::Cleared, 0)) {
            Stop(startup, "The arena's end could not be confirmed."); return;
        }
        cleared = true;
        clearedAt = now;
        g->onlineWave.displayPhase = 2;
        g->onlineWave.displayRemaining = 0;
        g->onlineWave.message = "Online Rogue arena cleared.";
        RM_LOGI("online resume: host: arena %d's reward opens again", g->onlineWave.arenaNumber);
    }

    void Tick(OnlineExperimentalStartup& startup, double now) {
        if (!started || aborted || cleared) return;
        if (startup.wonStart) {
            TickWonStart(startup, now);
            return;
        }
        std::vector<rm::PlayerSpot> spots;
        auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        if (!session || !session->active()) {
            Stop(startup, "The Rogue run is no longer active."); return;
        }
        const auto timer = ReadMercTimer();
        if (const char* problem = LiveProblem(startup, now, spots)) {
            Stop(startup, problem); return;
        }
        ObserveFalls(*session, now);
        if (falls.Wiped()) {
            playerDied = true;
            Stop(startup, online_survivors::WipeReason(falls.players)); return;
        }
        if (spots.empty()) {
            // Both actors are still bound. Give RE5 its normal dying/rescue interval.
            lastActivity = now;
            RefreshActiveSnapshot(startup, *session, now);
            return;
        }
        switch (countdown.Observe(timer.recent, now)) {
            case online_stage_combat::ClockState::Stopped:
                Stop(startup, "The native countdown stopped updating."); return;
            case online_stage_combat::ClockState::Waiting:
                // The match is still bound. Hold the current progress while the engine resumes.
                RefreshActiveSnapshot(startup, *session, now);
                return;
            case online_stage_combat::ClockState::Running: break;
        }
        if (now >= nextScan) {
            nextScan = now + 0.25;
            Scan(startup, *session, now);
            if (aborted || cleared) return;
        }
        // A "?" stop's timed fight (an ambush, Chela's swarm; 2026-12-20): the host's clock ends it on both PCs.
        if (session->EndOnTime(now)) {
            EndTimedFight(startup, *session, now);
            return;
        }
        ObserveHunter(now);
        if (session->ContractLost() && !contractLostTold) {
            contractLostTold = true;
            RM_LOGI("online stop: host: a player was hit: the no-hit contract is lost (hits %d)", session->controller()->state().arenas.back().hits);
        }
        RescueEnemies(*session, now);
        RetargetFromFallen(now);
        ObserveChampion(*session, now);
        DriveBoss(startup, *session, now);
        if (aborted || cleared) return;
        DriveBossAdds(startup, *session, now);
        if (aborted || cleared) return;
        TakeStuckFallAdds(startup, *session, now);
        if (aborted || cleared) return;
        ObserveElites(now);
        // A boss that waits for a player to come near (Uroboros Mkono's lair) is not one that could not be made: the arena goes on
        // until it comes (2026-12-21, the user: "first time director error, maybe we took to long to go where it spawns"; the
        // Uroboros' own box, since gone, held it past these 30 s).
        if (const auto* rc = session->controller(); rc != nullptr && rc->director() != nullptr && rc->director()->WaitingForPlayer()) {
            if (!bossWaitTold) {
                bossWaitTold = true;
                RM_LOGI("online combat: host: the boss waits for a player to come near its spot");
            }
            lastActivity = now;
        }
        // Nor is a big one held back while the map's ground points are still being learnt (Director::WaitingForGround): the
        // check gives up within a minute, a champion alone in his arena waits 20 s at most (MrPatriot's "Coop Champion is a
        // Coward", 2026-12-25: the Ship Deck's champion was held, and these 30 s ended the run before he could come).
        if (const auto* rc = session->controller(); rc != nullptr && rc->director() != nullptr && rc->director()->WaitingForGround()) {
            if (!groundWaitTold) {
                groundWaitTold = true;
                RM_LOGI("online combat: host: a big one waits for the map's ground check (no point known yet; %.0f s at most when "
                        "alone in the arena)", rm::Director::kGroundWaitAlone);
            }
            lastActivity = now;
        }
        if (!tracker->size() && now - lastActivity > 30.0) { Stop(startup, "The director could not spawn an enemy."); return; }
        // Where a dog can walk from (ground_reach.h), as offline's director: from the arena's first moment, the grace too. The
        // map's key is the online one (CurrentMapKey() is -1 online: every map was "map -1" in the logs, and maps.json's boss
        // maps were checked too, unlike solo).
        if (const rm::RunController* rc = session->controller(); rc != nullptr && rc->director() != nullptr) {
            std::vector<std::array<double, 3>> standing;
            for (const auto& spot : spots) standing.push_back(spot.pos);
            static std::vector<std::array<double, 3>> groundPoints;
            bool groundChecking = false;
            TickGroundReach(now, startup.stage, rc->director()->map(), standing, now - startedAt < rmre5::ground::kRootSeconds, groundPoints,
                            groundChecking);
            session->GroundPoints(groundPoints, groundChecking);
        }
        if (now >= nextSpawn && !waitingForEnemies) {
            bool newEnemiesWait = false;  // a new enemy waits for the guest's word on its loads (online_new_enemies::Gate)
            for (const auto& request : session->Tick(now, spots)) {
                // A champion fight: the champion (the arena's boss, its health its own) and its adds (its map's regular enemies).
                const auto* champion = session->Champion();
                const bool isChampion = request.boss && champion != nullptr && request.unit_class == champion->unit_class && request.hp > 0;
                // Real bosses online (2026-12-09): the arena's own boss, its health its own; one this PC cannot make turns
                // its arena into a champion fight at once.
                const rm::MapBoss* ownBoss = session->Boss();
                // NIGHTMARE online (2026-12-23, desk nightmare-online): a Nightmare boss's second boss (Jill's clone, the second
                // Popokarimu) is a boss's add that is a boss itself, as Mkono (its last point kept on both PCs, counted dead there,
                // then its own fall: TameAddDeaths); its hunter (an Executioner at a champion's health) a big add at its own
                // health, as solo's break-in; its crew and escort plain adds.
                const bool nightmare = ownBoss != nullptr && session->Nightmare() != nullptr;
                const bool nightmareSecond = nightmare && request.add && !request.boss && request.hp > 0 && request.second_boss;
                // A hunter with the boss or the champion, a big add at its own health: Nightmare's, and since 2026-12-28 a stop's (the
                // Executioner's Promise's Slip away into a boss's or a champion's arena; solo's elite, without its affix online:
                // RunController::BeginArena).
                const bool hunterAdd = request.add && !request.boss && request.hp > 0 && request.break_in && !request.second_boss &&
                                       (ownBoss != nullptr || champion != nullptr);
                // A champion's adds, and a real boss's phase adds (2026-12-20, Wesker's: the director's AddWave as solo's); a phase's
                // add that is a boss itself at its own health (2026-12-22, Uroboros Mkono: online_bosses::BossAdd).
                const bool bossAdd = request.add && !request.boss && request.hp > 0 && ownBoss != nullptr &&
                                     (online_bosses::BossAdd(request.unit_class) || nightmareSecond);
                const bool bigAdd = bossAdd || hunterAdd;  // an add at a health of its own
                const bool isAdd = request.add && !request.boss && (request.hp <= 0 || bigAdd) && (champion != nullptr || ownBoss != nullptr);
                const bool isBoss = request.boss && ownBoss != nullptr && request.unit_class == ownBoss->unit_class && request.hp > 0;
                // A big one breaking in, its health its own (ObserveHunter): Hunted's online since 2026-12-20 (then the map's own
                // heavyweight), every one the host's run planned since 2026-12-23 (desk new-enemies-online), from another map too
                // (both PCs loaded its class with the stage: the intermission view's extras).
                const auto* arenaStop = session->ArenaStop();
                const bool isBreakIn = request.break_in && !request.boss && !request.add && request.hp > 0 && request.elite.empty();
                const bool huntedOne = isBreakIn && arenaStop != nullptr && arenaStop->break_in_start;
                if (isBreakIn && !OnlineSpawnableClass(request.unit_class)) {
                    // Its class is not in memory here: the arena goes on without it (the director takes it as made no more).
                    session->SpawnFailed(request.ticket);
                    session->ClassUnavailable(request.unit_class);
                    RM_LOGW("%s: host: the %s %s (%s) is not in memory on this stage; the arena goes on without it",
                            huntedOne ? "online stop" : "online new enemies", huntedOne ? "hunter" : "big one breaking in", request.unit_class.c_str(),
                            request.break_in_name.c_str());
                    continue;
                }
                // The new enemies online (2026-12-23, desk new-enemies-online): a class from another map, a carrier's plaga form or a
                // variant's weapon only when both PCs hold it (online_new_enemies::Gate). Until the guest's PC has said so for this
                // arena a class from elsewhere waits; once it has, one it lacks leaves the arena, a plaga or a weapon it lacks is
                // left off (the Majini comes plain). A carrier's plaga type crosses in RE5's own enemy message (re5_layout.h
                // kEnemyPlagaType), the variants' tricks in the heartbeat's units block (HostUnits).
                const bool regularOne = !request.boss && !request.add && request.hp <= 0;
                int plaga = 0;
                for (const auto& [name, value] : request.fields)
                    if (name == "plaga") plaga = static_cast<int>(value);
                rm::SpawnRequest made = request;  // as it is made: without what the guest's PC lacks
                // A Kijuju look in its own body on both PCs (2026-12-28, desk next-things-for-online R; majini_look.h "A look
                // online") once the guest's PC has said it dresses it (its pulse's Extras::looks), else its plain fighter on both.
                bool lookCrosses = false;
                // One this PC cannot make itself goes to the older checks below (left out as not in memory on this stage).
                if ((regularOne || isBreakIn) && OnlineSpawnableClass(request.unit_class)) {
                    static std::set<std::string> told;
                    static std::uint64_t toldEpoch = 0;
                    if (toldEpoch != startup.epoch) {
                        toldEpoch = startup.epoch;
                        told.clear();
                    }
                    const auto verdict = OnlineNewEnemyVerdict(startup.epoch, now, request.unit_class, plaga, request.variant);
                    if (verdict.wait) {
                        session->SpawnDeferred(request.ticket);  // not yet: no failure (a break-in keeps its tries)
                        newEnemiesWait = true;
                        if (told.insert("wait " + request.unit_class).second)
                            RM_LOGI("online new enemies: host: %s waits for the partner's PC to say it holds it", request.unit_class.c_str());
                        continue;
                    }
                    if (!verdict.allow.unit) {
                        session->SpawnFailed(request.ticket);
                        session->ClassUnavailable(request.unit_class);
                        RM_LOGW("online new enemies: host: %s%s is not in memory on the partner's PC; this arena goes on without it",
                                request.unit_class.c_str(), isBreakIn ? (" (" + request.break_in_name + ", breaking in)").c_str() : "");
                        continue;
                    }
                    if (!verdict.allow.plaga && plaga > 0) {
                        if (told.insert("plaga " + std::to_string(plaga)).second)
                            RM_LOGW("online new enemies: host: plaga %d (%s) is not in memory on both PCs; its carriers come without it", plaga,
                                    PlagaClass(plaga) ? PlagaClass(plaga) : "?");
                        plaga = 0;
                    }
                    if (!verdict.allow.variant && !request.variant.empty()) {
                        if (told.insert("variant " + request.variant).second)
                            RM_LOGW("online new enemies: host: the %s variant's weapon is not in memory on both PCs; its enemies come plain",
                                    request.variant.c_str());
                        made.variant.clear();
                    }
                    lookCrosses = verdict.allow.look;
                    // Said once an arena for each answer and reason (a word that comes late is told too).
                    if (const char* fighter = LookFighter(request.unit_class);
                        fighter != nullptr && told.insert("look " + request.unit_class + " " + verdict.lookWhy).second) {
                        if (verdict.allow.look)
                            RM_LOGI("online kijuju: host: the partner's PC dresses %s: they go there in their own bodies", request.unit_class.c_str());
                        else
                            RM_LOGW("online kijuju: host: %s comes as a plain %s on both PCs: %s", request.unit_class.c_str(), fighter, verdict.lookWhy);
                    }
                } else {
                    plaga = 0;  // a boss, its adds, a champion: no plaga (a profile's look still crosses: OnlinePlacementFields)
                }
                made.plaga = plaga;
                // Project Bingo online (2026-12-25, desk project-bingo-online): one of its enemies is made as the mod's own class
                // and crosses with the mod's id (online_bingo::NetClass) once the guest's PC holds its part (OnlineBingoGate); else
                // the Zealots come as plain Majini, the Sisters stay out and El Gigante's arena is a champion fight, a toast naming
                // the PC that lacks it.
                OnlineBingoVerdict bingo;
                bool bingoPlain = false;
                if (!request.form.empty()) {
                    bingo = OnlineBingoGate(startup.epoch, now, request.form);
                    if (bingo.wait) {
                        session->SpawnDeferred(request.ticket);
                        newEnemiesWait = true;
                        static std::uint64_t toldWait = 0;
                        if (toldWait != startup.epoch) {
                            toldWait = startup.epoch;
                            RM_LOGI("online bingo: host: %s waits for the partner's PC to say it holds its part", request.form.c_str());
                        }
                        continue;
                    }
                    if (!bingo.dti) {
                        OnlineBingoRefused(startup.epoch, request.form, bingo.why);
                        const std::string_view part = online_bingo::PartOfForm(request.form);
                        if (part == rm::bingo::kGiant) {
                            session->SpawnFailed(request.ticket);
                            BossFallBack(startup, *session, now, ("El Gigante " + bingo.why).c_str());
                            break;
                        }
                        if (part != rm::bingo::kCult) {
                            // A Sister: her break-in tries three times at most (Director::SpawnFailed), then the arena goes on
                            // without her. Never the class's ClassUnavailable: the map's own Chainsaw Majini are that class too
                            // (the second read, 2026-12-25).
                            session->SpawnFailed(request.ticket);
                            continue;
                        }
                        bingoPlain = true;  // a plain Majini with the class's own weapon
                        made.form.clear();
                    }
                }
                if (isBoss && !OnlineSpawnableClass(request.unit_class)) {
                    session->SpawnFailed(request.ticket);
                    BossFallBack(startup, *session, now, "its archive is not in memory on the host");
                    break;
                }
                if (request.add && !request.boss && (request.hp <= 0 || bigAdd) && (ownBoss != nullptr || hunterAdd) &&
                    !OnlineSpawnableClass(request.unit_class)) {
                    // A boss phase's add (or a champion's hunter) this stage cannot make here (not in memory, or no class of this
                    // online run): left out for this arena, as solo's director drops a class whose archive is not loaded.
                    session->SpawnFailed(request.ticket);
                    session->ClassUnavailable(request.unit_class);
                    RM_LOGW("online boss: host: the %s's add %s cannot be made on this stage; left out for this arena",
                            ownBoss != nullptr ? ownBoss->name.c_str() : "champion", request.unit_class.c_str());
                    continue;
                }
                if (g->settings.onlineMoreEnemies && request.unit_class != "uEm10" && !request.boss && !request.add && request.hp <= 0 &&
                    !OnlineSpawnableClass(request.unit_class)) {
                    // M11b B7: an allowed class this arena cannot make (not in memory here): gone from its director.
                    session->SpawnFailed(request.ticket);
                    session->ClassUnavailable(request.unit_class);
                    RM_LOGW("online combat: %s is not in memory on this stage; this arena spawns without it", request.unit_class.c_str());
                    continue;
                }
                // An elite (M11b B6) is a regular enemy only, as the director makes them.
                if (!OnlineSpawnableClass(request.unit_class) || (request.boss && !isChampion && !isBoss) || (request.add && !isAdd) ||
                    (request.hp > 0 && !isChampion && !isBoss && !isBreakIn && !bigAdd) ||
                    (!request.elite.empty() && (request.boss || request.add || request.hp > 0))) {
                    session->SpawnFailed(request.ticket);
                    Stop(startup, isChampion ? "The champion's class is not in memory on this stage." : "The director requested an unverified enemy variant.");
                    return;
                }
                auto spec = NativeDirectorSpawn(request, spots, std::nullopt, session->DirectorMap());
                if (!std::all_of(std::begin(spec.pos), std::end(spec.pos), [](float v) { return std::isfinite(v); }) ||
                    (spec.facing && !std::isfinite(*spec.facing))) {
                    session->SpawnFailed(request.ticket);
                    Stop(startup, "The director gave an invalid spawn position or facing."); return;
                }
                // Native event 6 sends the low 16 bits of the initialized arm
                // and the receiver restores the 0x70000 item category.
                // A Zealot's scythe and flail (0x524535xx, Project Bingo's) cross the same way: the partner's PC takes them back
                // (OnlineBingoMade); a plain one in a Zealot's place takes the class's own.
                const bool zealotArm = online_bingo::ZealotArm(request.arm) && (bingo.dti != 0 || bingoPlain);
                if (request.arm != -1 && !zealotArm && (request.arm < 0x70000 || request.arm > 0x7FFFF)) {
                    session->SpawnFailed(request.ticket);
                    Stop(startup, "The director requested an arm the game cannot replicate."); return;
                }
                // The native message does not carry the whole placement descriptor: its plaga type alone (packet byte 0x1A, since
                // 2026-12-23), its weapon's low 16 bits and its look (a profile's montage kept since 2026-12-25: the megaphone
                // Majini's 0, drawn at random before and headless on both PCs; online_new_enemies::OnlinePlacementFields).
                spec.fields = online_new_enemies::OnlinePlacementFields(request.fields, plaga);
                if (made.variant != request.variant) spec.weapon = -1;  // a variant left off: the class's own weapon
                if (spec.weapon < 0 || bingoPlain) spec.weapon = 0x70100;
                if (bingo.dti != 0) {
                    spec.unitDti = bingo.dti;
                    spec.networkClass = online_bingo::NetClass(request.form);
                    std::tie(spec.modCodeBegin, spec.modCodeEnd) = bingounits::CodeRange();
                }
                spec.dynamicNetworkPlacement = true;
                spec.lookCrosses = lookCrosses;
                director::DynamicAnnouncementResult announcement = director::DynamicAnnouncementResult::NotAttempted;
                spec.dynamicAnnouncementResult = &announcement;
                const auto unit = director::Spawn(spec);
                const auto id = unit ? static_cast<std::uint16_t>(ReadOr<std::uint32_t>(unit + 0xD80, 0) & 0xFFFFu) : std::uint16_t{0};
                const char* failure = nullptr;
                if (!unit) failure = "Enemy spawn was refused.";
                else if (!id || announcement != director::DynamicAnnouncementResult::Sent)
                    failure = "The enemy could not be announced to the other player.";
                else if (!tracker->Add({unit, id, request.ticket}))
                    failure = "The enemy conflicts with a live arena registration.";
                else if (!session->Spawned(request.ticket))
                    failure = "The director refused the spawn ticket.";
                if (failure && isBoss && !(unit && tracker->Find(unit))) {
                    // A boss the other PC never heard of: taken away (no death of its own to watch), its arena a champion fight.
                    if (unit) engine::DeleteUnit(unit);
                    session->SpawnFailed(request.ticket);
                    BossFallBack(startup, *session, now, failure);
                    break;
                }
                if (failure) {
                    // An enemy the other player never heard of goes (the game's own death; it was never counted), so no
                    // screen holds one the other lacks; the director's ticket goes back for another try. One the tracker
                    // already holds (a registration that then failed, or a reused pointer) is a state not to guess at: the
                    // stage ends as before.
                    const bool tracked = unit && tracker->Find(unit) != nullptr;
                    // A boss's add that is a boss itself is taken away: its own death is the story's scene (2026-12-22).
                    if (unit && !tracked) (void)(bigAdd ? engine::DeleteUnit(unit) : director::Kill(unit));
                    if (!tracked) session->SpawnFailed(request.ticket);
                    RM_LOGW("online combat: spawn failed ticket=%llu unit=%08X id=%u announcement=%d: %s (%d in a row)",
                            static_cast<unsigned long long>(request.ticket), static_cast<unsigned>(unit),
                            static_cast<unsigned>(id), static_cast<int>(announcement), failure, setbacks.count() + 1);
                    if (tracked || setbacks.Fail(now)) { Stop(startup, failure); return; }
                    nextSpawn = now + online_stage_combat::SpawnSetbacks::kRetrySeconds;  // the director's next tick after a pause
                    continue;  // the batch's other enemies still come
                }
                lastActivity = now;
                // Its class's own health (economy.json enemy_health: the game's Mercenaries values) as solo's director spawn
                // sets it, for every regular enemy and add without a health of its own (2026-12-20, desk next-online-work's
                // fixes: online left every big Majini at RE5's 1,000), set while it settles (ObserveElites). An elite as offline's
                // makes it (M11b B6, 2026-11-30): a mini-boss's health hp_mult times its class's (else its own), its looks and
                // tricks (RegisterElite: its arena's, listed to the guest in the heartbeat), its kill paid as an elite's.
                // A variant's share (a Brute's twice) and a mod variant's (the Requiem Licker's) on top, as solo's (2026-12-23).
                if (!request.boss && request.hp <= 0) {
                    const bool elite = !request.elite.empty();
                    const double mult = (elite ? EliteHpMult(request.elite) : 1.0) * (request.add ? 1.0 : VariantHpMult(made));
                    int own = 0;
                    if (const auto it = g->content->economy().enemy_health.find(request.unit_class); it != g->content->economy().enemy_health.end())
                        own = it->second;
                    else if (mult != 1.0)
                        if (const auto hp = engine::ReadHp(unit); hp && hp->max > 0) own = hp->max;
                    const int want = own > 0 ? static_cast<int>(std::clamp<long>(std::lround(own * mult), 1, 32000)) : 0;
                    if (want > 0) eliteHealth.push_back({unit, request.ticket, want, now, elite, request.unit_class});
                    if (elite) {
                        eliteTickets[request.ticket] = request.elite;
                        RegisterElite(unit, request.elite, now, mult != 1.0 ? want : 0);
                    }
                    // Its variant's or mod's numbers as solo's (2026-12-23), named to the guest by its network id (HostUnits).
                    if (regularOne) RegisterTraits(unit, made, now, mult != 1.0 ? want : 0, id);
                }
                if (bossAdd) {
                    // Its own health as it settles (its update's refill lifted on both PCs: OnlineBossAddUnits), as solo's g_addHealth.
                    const int want = std::clamp(request.hp, 1, 32000);
                    eliteHealth.push_back({unit, request.ticket, want, now, false, request.unit_class});
                    bossAdds[unit] = BossAddUnit{request.ticket, now, request.unit_class, std::nullopt, -1.0e9, nightmareSecond,
                                                 nightmareSecond ? request.break_in_name : request.unit_class};
                    RM_LOGI("online boss: host: the %s's %s %s is a boss itself: health %d, its last point kept on both PCs, counted dead "
                            "there", ownBoss->name.c_str(), nightmareSecond ? "second boss" : "add", request.unit_class.c_str(), want);
                }
                if (hunterAdd) {
                    // Its own health as it settles, and its banner (solo's break-in); the guest's PC names it from the traits.
                    const int want = std::clamp(request.hp, 1, 32000);
                    eliteHealth.push_back({unit, request.ticket, want, now, false, request.unit_class});
                    OnlinePickupNotice(Upper(request.break_in_name) + " BREAKS IN", now);
                    RM_LOGI("%s: host: its hunter %s (%s) breaks in with the %s, health %d", nightmare ? "nightmare" : "online stop",
                            request.break_in_name.c_str(), request.unit_class.c_str(), ownBoss != nullptr ? "boss" : "champion", want);
                }
                // Its traits, its name, the second's banner, its crew (nightmare_drive.inc drives the fight on this arena).
                if (nightmare && (isBoss || nightmareSecond || request.crew)) RegisterNightmareUnit(unit, request, now, std::clamp(request.hp, 0, nightmareSecond && context.players >= 3 ? 32000 : 32767));
                if (isBoss) boss.Spawned(unit, id, request.ticket, request.hp, request.unit_class, ownBoss->name, now);
                if (isBoss) SayBoss();  // the announcer's warning on the host's PC (the guest's from the boss bar)
                if (isBreakIn) {
                    hunter = {unit, request.ticket, request.hp, now};
                    // A mod enemy credits its maker, as solo's banner (the New Enemies workshop's pq-credit).
                    std::string banner = Upper(request.break_in_name) + " BREAKS IN";
                    const auto* mod = made.mod_enemy.empty() ? nullptr : g->content->economy().FindEnemyMod(made.mod_enemy);
                    if (mod != nullptr && mod->Wears(request.unit_class) && !mod->author.empty()) banner += " - MOD BY " + Upper(Plain(mod->author));
                    OnlinePickupNotice(banner, now);
                    if (mod != nullptr && mod->Wears(request.unit_class) && !mod->line.empty()) g->toasts.Push(mod->line);
                    RegisterTraits(unit, made, now, request.hp, id);  // its mod's numbers, and its banner on the guest's PC (HostUnits)
                    RM_LOGI("%s: host: the %s %s (%s) breaks in, ticket=%llu, health %d (it counts as one of the arena's kills)",
                            huntedOne ? "online stop" : "online new enemies", huntedOne ? "hunter" : "big one", request.unit_class.c_str(),
                            request.break_in_name.c_str(), static_cast<unsigned long long>(request.ticket), request.hp);
                }
                // Project Bingo's (online_bingo.inc): KILL FIRST, the Sisters' fury, El Gigante's fight as solo's; the Sisters' health
                // as it settles (two break in at once: the hunter above keeps one). After the break-in's traits (RegisterTraits), which
                // a Sister's own entry builds on (the second read, 2026-12-25: before it, RegisterTraits replaced her name and her age).
                if (bingo.dti != 0) {
                    BingoUnitMade(unit, request.form, request.second_boss, now, std::clamp(request.hp, 0, 32767), session->Nightmare(), false, id);
                    if (isBreakIn) eliteHealth.push_back({unit, request.ticket, std::clamp(request.hp, 1, 32000), now, false, request.unit_class});
                }
                if (isBoss) NotePlaced(unit, spec.pos, now, "spawned");  // where the boss Jill's overdue entrance puts her back
                if (isChampion) {
                    championUnit = unit;
                    championTicket = request.ticket;
                    championId = id;
                    championHp = request.hp;
                    championSpawnedAt = now;
                    championFellAt = -1.0;
                    championAddsSince = -1.0;
                    championPaused = false;
                    promise = {};
                    TakeGuardedRefusals();  // an earlier champion's refused hits are no part of his
                    // A champion boss's title, affixes and enrage as solo's (2026-12-21, the workshop's B).
                    if (const auto* run = session->controller()) RegisterChampionTraits(unit, now, std::min(request.hp, 32767), *run);
                    RM_LOGI("online combat: champion %s (%s) ticket=%llu, health %d", request.unit_class.c_str(), champion->name.c_str(),
                            static_cast<unsigned long long>(request.ticket), request.hp);
                }
                RM_LOGI("online combat: spawned ticket=%llu unit=%08X id=%u%s%s%s", static_cast<unsigned long long>(request.ticket),
                        static_cast<unsigned>(unit), static_cast<unsigned>(id),
                        request.unit_class == "uEm10" ? "" : (" " + request.unit_class + " (more enemies)").c_str(),
                        isChampion ? " (the champion)" : isBoss ? " (the boss)" : isAdd ? (champion ? " (the champion's add)" : " (the boss's add)") : "",
                        request.elite.empty() ? "" : (" (an elite: " + request.elite + ")").c_str());
            }
            // A new enemy that waits for the guest's word: the next ask in half a second (it comes about once a second).
            if (newEnemiesWait) nextSpawn = now + 0.5;
        }
        RefreshActiveSnapshot(startup, *session, now);
    }

    // The champion's health: set while it settles (its first updates may still write its own, as offline's boss), then
    // read each tick for its adds (RunController::ChampionHealth) and both players' boss bar.
    void ObserveChampion(online_run::HostSession& session, double now) {
        if (!championUnit || !tracker) return;
        const auto* enemy = tracker->Find(championUnit);
        if (!enemy || enemy->ticket != championTicket) {
            championUnit = 0;  // counted, or gone
            return;
        }
        const auto hp = engine::ReadHp(championUnit);
        if (!hp || hp->max <= 0) return;
        if (hp->hp > 0 && championHp > 0 && hp->max != championHp && now - championSpawnedAt < 3.0) {
            if (engine::SetHealth(championUnit, championHp))
                RM_LOGI("online combat: champion health %d/%d -> %d", hp->hp, hp->max, championHp);
            return;
        }
        if (const int adds = session.ObserveChampion(std::max(0, hp->hp), hp->max, now); adds > 0)
            RM_LOGI("online combat: the champion at %d/%d calls %d adds", hp->hp, hp->max, adds);
        // A champion boss after each chunk of its health: still and unhurt for a moment, as solo's (2026-12-21, the workshop's B;
        // its hits refused through the tick's SetGuardedUnit: OnlineGuardedChampion).
        const auto* run = session.controller();
        const bool paused = run && run->ChampionPaused(now) && hp->hp > 0;
        if (paused) HoldStill(championUnit, now + 0.25, "champion boss pause");
        if (paused != championPaused) {
            championPaused = paused;
            if (paused) {
                g->notice = "INVULNERABLE";
                g->noticeUntil = now + std::max(1.0, g->content->economy().champions.boss.pause_seconds);
            }
            RM_LOGI("online combat: the champion %s at %d of %d health", paused ? "pauses, unhurt," : "moves again", hp->hp, hp->max);
        }
        WatchPromise(session, hp->hp, hp->max, now);
    }

    // The Executioner's Promise online (2026-12-22, card E, "Online: the rest of the run"), as solo's DriveGuardedChampion: while
    // one of his men stands his hits are refused (every hit of both players lands on this PC's hook: the tick's SetGuardedUnit,
    // OnlineGuardedChampion), said every few seconds with the men left; the last one gone, his health drops to one hit, once.
    // The guest's PC learns both from the heartbeat's stop block (its kGuards count: HostSession::StopHud).
    void WatchPromise(online_run::HostSession& session, int hp, int max, double now) {
        const int left = session.ChampionGuardsLeft();
        const auto* run = session.controller();
        const auto* champion = session.Champion();
        if (left < 0 || !run || !champion || !championUnit) return;
        const char* name = champion->name.c_str();
        const int total = run->ChampionGuards();
        PromiseWatch& w = promise;
        const auto [refused, refusedDamage] = TakeGuardedRefusals();
        if (w.left == -2) {
            w.saidAt = now;
            RM_LOGI("promise: host: the %s %08X cannot be hurt while his %d men stand (on both PCs)", name,
                    static_cast<unsigned>(championUnit), total);
        }
        w.refused += refused;
        w.refusedDamage += refusedDamage;
        if (left != w.left) {
            if (w.left > left) RM_LOGI("promise: host: %d of %d men left", left, total);
            w.left = left;
        }
        if (w.refused > 0 && (now - w.saidAt >= 5.0 || left == 0)) {
            RM_LOGI("promise: host: the %s turned away %d hits (%d damage) with %d men left", name, w.refused, w.refusedDamage, left);
            w.refused = 0;
            w.refusedDamage = 0;
            w.saidAt = now;
        }
        if (left > 0 || w.fell || now - championSpawnedAt < 3.0 || hp <= 0) return;  // his health is set in his first 3 s
        const int to = guards::FallTo(hp);
        if (to < hp && !engine::WriteHp(championUnit, to)) {
            static int failed = 0;
            if (failed++ < 3) RM_LOGW("promise: host: the %s's health could not be set to %d (%d of %d)", name, to, hp, max);
            return;
        }
        w.fell = true;
        RM_LOGI("promise: host: his men are down: the %s falls from %d of %d health to %d, one hit (the guest's PC told by the "
                "heartbeat)", name, hp, max, to);
        g->toasts.Push("His men are down. One hit finishes him.");
    }

    // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): the host's boss as solo's
    // director spawn keeps it (its health set while it settles; the Uroboros' brain released, its holds and scripted kills
    // tamed by solo's own rules through OnlineBossUnit), its health for both players' boss bar, and the guest's sight of it:
    // not seen moving within 15 s, its arena turns into a champion fight (online_bosses::SightCheck).
    void DriveBoss(OnlineExperimentalStartup& startup, online_run::HostSession& session, double now) {
        if (!boss.unit || !tracker) {
            g_onlineHostKeep = 0;  // no boss of its own now (beaten, gone or its champion fallback)
            TakeDeathRefusals();   // a dead boss's refused deaths count for no boss to come
            return;
        }
        const auto* enemy = tracker->Find(boss.unit);
        if (!enemy || enemy->ticket != boss.ticket) {
            if (!boss.fellBack && !boss.beaten) {
                boss.beaten = true;
                RM_LOGI("online boss: host: the %s is beaten %.0f s after its spawn", boss.name.c_str(), now - boss.spawnedAt);
            }
            boss.Gone();
            return;
        }
        const auto hp = engine::ReadHp(boss.unit);
        if (!hp || hp->max <= 0) return;
        if (hp->hp > 0 && boss.hp > 0 && hp->max != boss.hp && now - boss.spawnedAt < 3.0) {
            if (engine::SetHealth(boss.unit, boss.hp))
                RM_LOGI("online boss: host: the %s's health %d/%d -> %d", boss.name.c_str(), hp->hp, hp->max, boss.hp);
            return;
        }
        session.ObserveBoss(std::max(0, hp->hp), hp->max);
        // A Nightmare's escort (NIGHTMARE online, 2026-12-23): Majini as its health falls past its shares, as solo's.
        if (const auto* nightmare = session.Nightmare(); nightmare != nullptr && hp->hp > 0 && now - boss.spawnedAt >= 3.0) {
            if (const int called = session.NightmareHealth(static_cast<double>(hp->hp) / hp->max, now); called > 0) {
                RM_LOGI("nightmare: host: the %s at %d of %d health calls in its escort, %d", nightmare->name.c_str(), hp->hp, hp->max, called);
                OnlinePickupNotice(Plain(nightmare->name) + " calls its escort", now);
            }
        }
        WakeUroborosUnit(boss.unit);
        DriveBossPhases(startup, session, hp->hp, hp->max, now);
        if (aborted || cleared || !boss.unit) return;
        for (int p = 0; p < context.players - 1; ++p) {
            auto& sight = p ? boss.extraSight[p - 1] : boss.sight;
            if (sight.verdict() != online_bosses::Verdict::Waiting) continue;
            netprobe::PeerScope select(p);
            const auto guest = netprobe::TakeGuestSpecials(startup.epoch);
            const auto seen = guest && guest->bossSeen <= 2 ? static_cast<online_bosses::Seen>(guest->bossSeen) : online_bosses::Seen::None;
            const auto verdict = sight.Observe(now, seen, guest ? guest->bossId : 0);
            if (verdict == online_bosses::Verdict::Seen) {
                RM_LOGI("online boss: P%d sees the %s %.1f s after its spawn (%s)", p + 2, boss.name.c_str(),
                        now - boss.spawnedAt, online_bosses::SeenText(sight.last()));
            } else if (verdict == online_bosses::Verdict::FallBack) {
                const std::string why = "P" + std::to_string(p + 2) + " did not see it " +
                                        (online_bosses::StandsStill(boss.cls) ? "within " : "move within ") +
                                        std::to_string(static_cast<int>(online_bosses::kSightSeconds)) +
                                        " s, last report " + online_bosses::SeenText(sight.last());
                BossFallBack(startup, session, now, why.c_str());
                return;
            }
        }
    }

    // Whether the arena's boss keeps its last health point now: a phased boss with a phase left, or down; a boss that counts
    // at its last point (Uroboros Aheri: online_bosses::CountsAtLastPoint) always.
    bool BossKeepsLastPoint(const online_run::HostSession& session) const {
        const rm::MapBoss* own = session.Boss();
        if (!own) return false;
        if (online_bosses::CountsAtLastPoint(boss.cls) || NightmareLastPoint(session) || NightmareSecondComing(session)) return true;
        return !own->phases.empty() && (session.BossPhasesLeft() > 0 || bossPhases.down());
    }

    // NIGHTMARE online (2026-12-23): its second boss stands, or is still to come (both have to fall: the arena counts both).
    static bool NightmareSecondHolds(const online_run::HostSession& session) {
        const auto second = session.NightmareSecond();
        return session.Nightmare() != nullptr && (second == rm::Director::SecondBoss::Standing || second == rm::Director::SecondBoss::Coming);
    }
    // ... still to come (the director waits for a point for it): every Nightmare boss keeps its last point, never counted or
    // gone, so the arena never stands empty waiting for it (the 30 s stall's stop) nor ends without a kill once it is written
    // off (Gone: the boss may fall again as the game has it).
    static bool NightmareSecondComing(const online_run::HostSession& session) {
        return session.Nightmare() != nullptr && session.NightmareSecond() == rm::Director::SecondBoss::Coming;
    }
    // ... and, once it stands, a boss whose own death would end the fight for everyone (a Jill's: NightmareFallSafe) counts at
    // its last point, then leaves in a burst (CountDeath), as solo's.
    bool NightmareLastPoint(const online_run::HostSession& session) const {
        return session.Nightmare() != nullptr && session.NightmareSecond() == rm::Director::SecondBoss::Standing &&
               online_nightmare::KeepsLastPoint(boss.cls, true);
    }

    // A boss's phases online (2026-12-20, the Online: Next Moves workshop's o-bosses: "Uroboros Wesker at 12 (his
    // transformation, drill and last fall), then Wesker's finale"): solo's BossGoesDown and DriveBossDown on the host's own
    // boss (online_bosses::HostPhases). With a phase left it keeps its last point (the hooks: OnlineKeepsLastHealth); at it,
    // it goes down for the phase's seconds (a transformation: while the story's plays, at most 20 s), then gets up with the
    // phase's health and its rise action while the director brings the phase's adds. Its actions reach the guest's copy by the
    // game's own action messages. With no phase left, at its last point it is dead (Wesker's own hits stop there): counted as
    // the last player's hit on it, and its fall is the dead boss's (DriveOnlineBossFall). Uroboros Aheri (no phases) counts
    // at her last point too, or at once when the game asks for her own death and the hooks refuse it (her rocket one-shot).
    void DriveBossPhases(OnlineExperimentalStartup& startup, online_run::HostSession& session, int hp, int maxHp, double now) {
        const rm::MapBoss* own = session.Boss();
        const bool phased = own && !own->phases.empty();
        const bool lastPoint = online_bosses::CountsAtLastPoint(boss.cls) || NightmareLastPoint(session);
        g_onlineHostKeep = BossKeepsLastPoint(session) ? boss.unit : 0;
        g_onlineHostKeepGeneration = g->matchGeneration;
        const int refusals = TakeDeathRefusals();
        if (!phased && !lastPoint) return;
        const std::string action = engine::CurrentActionName(boss.unit);
        const int left = session.BossPhasesLeft();
        if (refusals > 0 && lastPoint)
            RM_LOGW("online boss: host: the game asked for the %s's own death at %d of %d health (%d refused, in %s): counted dead now",
                    boss.name.c_str(), hp, maxHp, refusals, action.c_str());
        // Counted once already with its adds alive: counted again each tick until they are gone (CountDeath).
        const auto step = bossFalling ? online_bosses::PhaseStep::CountDead
                          : phased   ? bossPhases.Step(now, phased, hp, left, action)
                                     : online_bosses::LastPointStep(hp, refusals > 0);
        switch (step) {
            case online_bosses::PhaseStep::Nothing: return;
            case online_bosses::PhaseStep::GoDown: {
                const auto start = session.BossWouldDie(now);
                if (!start) return;
                ClearElementStatus(boss.unit);  // its burns and poisons end with the phase, as solo's
                SafeStore<std::int16_t>(boss.unit + re5::off::kHp, 1);
                const bool down = StartActionSpec(boss.unit, start->phase.down_action);
                if (start->phase.transform && !down) TakeSecondForm(boss.unit, "its down action was refused (online host)");
                online_bosses::PhaseDown phase;
                phase.index = start->index;
                phase.count = start->count;
                phase.seconds = start->phase.down_seconds;
                phase.downAction = start->phase.down_action;
                phase.riseAction = start->phase.rise_action;
                phase.transform = start->phase.transform;
                phase.hp = start->hp;
                bossPhases.WentDown(now, phase, down);
                g_onlineHostKeep = boss.unit;
                std::string adds;
                for (const rm::BossAdd& a : start->phase.adds)
                    adds += " " + a.unit_class + "x" + std::to_string(a.count) + (online_bosses::PhaseAddOnline(a.unit_class) ? "" : " (left out online)");
                RM_LOGI("online boss: host: the %s goes down, phase %d of %d (%s %s, %.0f s; then %d health, %s, adds:%s)", boss.name.c_str(),
                        start->index + 1, start->count, start->phase.down_action.empty() ? "no action" : start->phase.down_action.c_str(),
                        down ? "started" : "refused", start->phase.down_seconds, start->hp,
                        start->phase.rise_action.empty() ? "no rise action" : start->phase.rise_action.c_str(), adds.empty() ? " none" : adds.c_str());
                return;
            }
            case online_bosses::PhaseStep::HoldDown:
                if (hp <= 0) SafeStore<std::int16_t>(boss.unit + re5::off::kHp, 1);
                return;
            case online_bosses::PhaseStep::KeepDown:
                bossPhases.KeptDown(now);
                StartActionSpec(boss.unit, bossPhases.phase().downAction);
                if (hp <= 0) SafeStore<std::int16_t>(boss.unit + re5::off::kHp, 1);
                return;
            case online_bosses::PhaseStep::Rise: {
                const auto& phase = bossPhases.phase();
                if (phase.transform) {
                    if (bossPhases.ranOut())
                        RM_LOGW("online boss: host: the %s's %s ran %.0f s; its form is taken without it", boss.name.c_str(),
                                std::string(online_bosses::ActionName(phase.downAction)).c_str(), online_bosses::kTransformSeconds);
                    ClearTransformFlags("after its transformation (online host)");
                    TakeSecondForm(boss.unit, bossPhases.ranOut() ? "its transformation ran out (online host)" : "its transformation ended (online host)");
                }
                // The game's dead mark (+0x18DC bit 0x80) turns every hit away: cleared, as solo's.
                if (const auto flags = ReadOr<std::uint32_t>(boss.unit + re5::off::kEnemyHitFlags, 0); flags & 0x80u) {
                    SafeStore<std::uint32_t>(boss.unit + re5::off::kEnemyHitFlags, flags & ~0x80u);
                    RM_LOGW("online boss: host: the %s carried the game's dead mark (flags %08X): cleared", boss.name.c_str(), flags);
                }
                const bool healed = engine::SetHealth(boss.unit, phase.hp);
                const bool rose = StartActionSpec(boss.unit, phase.riseAction);
                bossPhases.Rose();
                RM_LOGI("online boss: host: the %s gets up, phase %d of %d: health %d %s, %s %s", boss.name.c_str(), phase.index + 2,
                        phase.count + 1, phase.hp, healed ? "set" : "NOT set", phase.riseAction.empty() ? "no rise action" : phase.riseAction.c_str(),
                        phase.riseAction.empty() ? "" : rose ? "started" : "refused");
                return;
            }
            case online_bosses::PhaseStep::CountDead: {
                const auto* enemy = tracker->Find(boss.unit);
                if (!enemy || enemy->ticket != boss.ticket) return;
                const auto copy = *enemy;
                rm::KillEvent event;
                if (lastBossHit && lastBossHit->enemy == boss.unit) event = NativeKillEvent(*lastBossHit, now);
                event.now = now;
                if (!event.enemy_class || event.enemy_class->empty()) event.enemy_class = boss.cls;
                if (event.target_hp_max <= 0) event.target_hp_max = maxHp;
                const bool byPlayer = lastBossHit && lastBossHit->enemy == boss.unit && lastBossHit->attackerIsPlayer;
                const std::uintptr_t attacker = byPlayer ? lastBossHit->attacker : 0;
                if (!bossFalling)
                    RM_LOGI("online boss: host: the %s is at its last point with no phase left (%s): counted dead, %s", boss.name.c_str(),
                            action.c_str(), byPlayer ? (attacker == context.actors[0].object ? "the host's hit" : "the guest's hit") : "no player's hit known");
                g_onlineHostKeep = 0;
                CountDeath(startup, session, copy, std::move(event), "the boss at its last point", attacker, byPlayer);
                return;
            }
        }
    }

    // The boss's arena as a champion fight (HostSession::FallBackToChampion): its units leave the tracker uncounted and the
    // game (taken away, no death to watch), the champion comes at the director's next tick, and the log says why.
    void BossFallBack(OnlineExperimentalStartup& startup, online_run::HostSession& session, double now, const char* why) {
        const rm::MapBoss* was = session.Boss();
        const std::string name = was ? was->name : boss.name;
        std::vector<std::uintptr_t> units;
        for (const auto& [unit, enemy] : tracker->live()) units.push_back(unit);
        std::string refused;
        const auto tickets = session.FallBackToChampion(online_bosses::kFallbackChampion, online_bosses::kFallbackAdd, now, &refused);
        if (!tickets) {
            RM_LOGW("online boss: host: the %s could not become a champion fight (%s; %s)", name.c_str(), refused.c_str(), why);
            Stop(startup, "The boss could not become a champion fight.");
            return;
        }
        int gone = 0;
        for (const auto unit : units) {
            const auto* enemy = tracker->Find(unit);
            if (!enemy || std::find(tickets->begin(), tickets->end(), enemy->ticket) == tickets->end()) continue;
            const auto copy = *enemy;
            if (tracker->RetireMissing(copy) && engine::DeleteUnit(unit)) ++gone;
        }
        boss.fellBack = true;
        boss.Gone();
        const auto* champion = session.Champion();
        RM_LOGI("online boss: host: the %s turns into this arena's champion fight, the %s, because %s (%d of its units taken away)",
                name.c_str(), champion ? champion->name.c_str() : "?", why, gone);
        g->toasts.Push("The boss did not reach your partner: champion fight");
        nextSpawn = now;
        lastActivity = now;
    }

    // A boss's add that is a boss itself (2026-12-22, Uroboros Mkono in Wesker's finale): its last point is kept (the hooks), so
    // it counts dead there once its health has settled; its killer as the last player's hit on it named.
    void DriveBossAdds(OnlineExperimentalStartup& startup, online_run::HostSession& session, double now) {
        for (auto it = bossAdds.begin(); it != bossAdds.end();) {
            const auto* tracked = tracker ? tracker->Find(it->first) : nullptr;
            if (!tracked || tracked->ticket != it->second.ticket) {
                it = bossAdds.erase(it);
                continue;
            }
            const auto hp = engine::ReadHp(it->first);
            if (!hp || !online_bosses::BossAddCountsDead(hp->hp, hp->max, now - it->second.spawnedAt)) {
                ++it;
                continue;
            }
            const auto copy = *tracked;
            // A player's kill only by a hit of the last moments (kSpecialKillCredit), never as its boss's fall puts it down (the
            // fall's adds are nobody's, as the scan counts the others).
            const bool byPlayer = it->second.hit.has_value() && !bossFalling && now - it->second.hitAt <= kSpecialKillCredit;
            rm::KillEvent event;
            if (byPlayer) event = NativeKillEvent(*it->second.hit, now);
            event.now = now;
            if (!event.enemy_class || event.enemy_class->empty()) event.enemy_class = it->second.cls;
            if (event.target_hp_max <= 0) event.target_hp_max = hp->max;
            const std::uintptr_t attacker = byPlayer ? it->second.hit->attacker : 0;
            if (!(bossFalling && bossFallTicket == it->second.ticket))  // a falling second boss is asked again each tick, said once
                RM_LOGI("online boss: host: the boss's %s %s is at its last point (%d of %d): counted dead, %s",
                        it->second.second ? "second boss" : "add", it->second.name.c_str(), hp->hp, hp->max,
                        byPlayer ? (attacker == context.actors[0].object ? "the host's hit" : "the guest's hit") : "no player's hit known");
            CountDeath(startup, session, copy, std::move(event), "a boss's add at its last point", attacker, byPlayer);
            return;  // the map changed (CountDeath erased it); the next tick looks again
        }
    }

    // The adds left standing after their champion's or boss's fall (2026-12-22, online_bosses::TakeStuckAdd): counted and taken
    // away, so the fall can count and the arena end. Their kills are nobody's.
    void TakeStuckFallAdds(OnlineExperimentalStartup& startup, online_run::HostSession& session, double now) {
        if (!tracker || tracker->size() < 2) return;
        const bool champion = championTicket && online_bosses::TakeStuckAdd(championAddsSince, now);
        const bool ofBoss = !champion && bossFalling && bossFallTicket && online_bosses::TakeStuckAdd(bossAddsSince, now);
        if (!champion && !ofBoss) return;
        const std::uint64_t keep = champion ? championTicket : bossFallTicket;
        std::vector<online_combat::Enemy> left;
        for (const auto& [unit, other] : tracker->live())
            if (other.ticket != keep) left.push_back(other);
        for (const auto& enemy : left) {
            const std::string cls = engine::ClassName(enemy.object);
            const auto hp = engine::ReadHp(enemy.object);
            RM_LOGI("%s", safetynets::RescueLine(safetynets::Net::StuckEnemy,
                                                 Fmt("online ticket=%llu %s still standing %.0f s after the %s fell (health %s, %s): counted and "
                                                     "taken away so the arena can end",
                                                     static_cast<unsigned long long>(enemy.ticket), cls.empty() ? "?" : cls.c_str(),
                                                     now - (champion ? championAddsSince : bossAddsSince), champion ? "champion" : boss.name.c_str(),
                                                     hp ? Fmt("%d/%d", hp->hp, hp->max).c_str() : "unread",
                                                     cls.empty() ? "no action" : engine::CurrentActionName(enemy.object).c_str()))
                              .c_str());
            rm::KillEvent event;
            event.now = now;
            event.enemy_class = cls.empty() ? std::string("uEm10") : cls;
            if (hp) event.target_hp_max = hp->max;
            CountDeath(startup, session, enemy, std::move(event), "an add left standing after its fall", 0, false, true, false);
            if (aborted || cleared) return;
            // A boss's add that is a boss itself goes by its dive (CountDeath queued it: TameAddDeaths deletes it); the rest now.
            if (!cls.empty() && !g_deadBossAdds.count(enemy.object)) engine::DeleteUnit(enemy.object);
        }
        // The next try in another kAddsGoneWait, should one come back.
        (champion ? championAddsSince : bossAddsSince) = now;
    }

    // An enemy's health (M11b B6; every enemy since 2026-12-20): set while it settles (its first updates may still write its
    // own), then left alone.
    void ObserveElites(double now) {
        for (auto it = eliteHealth.begin(); it != eliteHealth.end();) {
            const auto* tracked = tracker ? tracker->Find(it->unit) : nullptr;
            const bool same = tracked && tracked->ticket == it->ticket;
            if (same) {
                const auto hp = engine::ReadHp(it->unit);
                if (hp && hp->hp > 0 && hp->max != it->hp && engine::SetHealth(it->unit, it->hp)) {
                    if (it->elite)
                        RM_LOGI("online combat: elite ticket=%llu health %d/%d -> %d", static_cast<unsigned long long>(it->ticket), hp->hp, hp->max, it->hp);
                    else if (healthToldClasses.insert(it->unitClass).second)
                        RM_LOGI("online combat: %s ticket=%llu health %d/%d -> %d (its class's, economy enemy_health; said once a class an arena)",
                                it->unitClass.c_str(), static_cast<unsigned long long>(it->ticket), hp->hp, hp->max, it->hp);
                }
            }
            it = !same || now - it->spawnedAt > 3.0 ? eliteHealth.erase(it) : std::next(it);
        }
    }

    // Hunted's big one online (2026-12-20, the Online: Next Moves workshop: "the break-in comes through the champion's
    // spawn"): the director's break-in, the arena map's own heavyweight, gets solo's break-in health as it settles (its first
    // updates may still write its own), as the champion's does.
    void ObserveHunter(double now) {
        if (!hunter.unit || !tracker) return;
        const auto* tracked = tracker->Find(hunter.unit);
        if (!tracked || tracked->ticket != hunter.ticket || now - hunter.spawnedAt > 3.0) {
            hunter = {};
            return;
        }
        const auto hp = engine::ReadHp(hunter.unit);
        if (hp && hp->hp > 0 && hp->max != hunter.hp && engine::SetHealth(hunter.unit, hunter.hp))
            RM_LOGI("online stop: host: the hunter ticket=%llu's health %d/%d -> %d", static_cast<unsigned long long>(hunter.ticket), hp->hp,
                    hp->max, hunter.hp);
    }

    // A "?" stop's timed fight online (an ambush, Chela's swarm; 2026-12-20, the Online: Next Moves workshop: "Fight stops
    // online load their fight for both"): its time is up on the host's run clock, so its arena ends as cleared
    // (HostSession::EndOnTime: the Cleared frame, both PCs' results, its prize paid once by FinishArena) and the enemies left
    // standing go down by the game's own death, counting for nothing, as END THIS ARENA's do (CutOnlineArena).
    void EndTimedFight(OnlineExperimentalStartup& startup, online_run::HostSession& session, double now) {
        ObserveFalls(session, now);
        if (falls.Wiped()) {
            playerDied = true;
            Stop(startup, online_survivors::WipeReason(falls.players));
            return;
        }
        const auto* stop = session.ArenaStop();
        const std::string fight = stop ? stop->fight : std::string("timed");
        const bool hold = stop && stop->fight == "hold";  // the Signal Flare's ring held to the end (online_flare.h)
        const auto& arena = session.controller()->state().arenas.back();
        std::uint8_t incapacitated = 0;  // as CountDeath's clear: a player at zero health goes into the next arena's recovery
        for (int seat = 0; seat < context.players; ++seat) {
            const auto hp = engine::ReadHp(context.actors[static_cast<std::size_t>(seat)].object);
            if (hp && hp->max > 0 && hp->hp <= 0) incapacitated |= static_cast<std::uint8_t>(1u << seat);
        }
        clearRecovery = incapacitated;
        if (!Publish(startup, netprobe::ArenaPhase::Cleared, 0)) {
            Stop(startup, "The fight's end could not be confirmed.");
            return;
        }
        cleared = true;
        clearedAt = now;
        g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
        g->onlineWave.displayPhase = 2;
        g->onlineWave.displayRemaining = 0;
        g->onlineWave.message = "Online Rogue fight survived.";
        int standing = 0, downed = 0;
        for (const auto& [unit, enemy] : tracker->live()) {
            (void)enemy;
            ++standing;
            if (const auto hp = engine::ReadHp(unit); hp && hp->hp > 0 && director::Kill(unit)) ++downed;
        }
        OnlinePickupNotice(hold ? "RING HELD   THE CHOPPER IS HERE" : "TIME UP   FIGHT SURVIVED", now);
        RM_LOGI("online stop: host: the %s fight ends on its time (%.0f s%s): %d kills (seat 1 %d, seat 2 %d), %d enemies left standing, "
                "%d put down; its prize is paid with the results",
                fight.c_str(), hold ? stop->hold_seconds : arena.time_limit, hold ? " held in the ring" : "", arena.player_kills,
                arena.seat_kills[0], arena.seat_kills[1], standing, downed);
    }

    void RefreshActiveSnapshot(OnlineExperimentalStartup& startup, const online_run::HostSession& session, double now) {
        if (now < nextSnapshot) return;
        if (!Publish(startup, netprobe::ArenaPhase::Active, session.remaining())) {
            Stop(startup, "Arena state could not be sent."); return;
        }
        nextSnapshot = now + 1.0;
    }

    OnlineEnemyHitBinding BindHit(std::uintptr_t unit) const {
        if (!started || aborted || cleared || !tracker || g->matchGeneration != context.generation) return {};
        const auto* enemy = tracker->Find(unit);
        if (!enemy || (ReadOr<std::uint32_t>(unit + 0xD80, 0) & 0xFFFFu) != enemy->networkId) return {};
        return {context.epoch, enemy->ticket};
    }

    void Hit(OnlineExperimentalStartup& startup, const EnemyHitResult& hit, double now) {
        if (!started || aborted || cleared || !tracker ||
            hit.onlineBinding.epoch != context.epoch) return;
        const auto* found = tracker->FindForHit(hit.enemy, hit.onlineBinding.ticket);
        if (!found) return; // delayed completion from a previous spawn
        const auto enemy = *found;
        std::vector<rm::PlayerSpot> spots;
        auto* session = startup.bridge->Session();
        if (!session || !ReadMercTimer().recent || LiveProblem(startup, now, spots) ||
            (ReadOr<std::uint32_t>(hit.enemy + 0xD80, 0) & 0xFFFFu) != enemy.networkId) return;
        const int removed = watches[enemy.ticket].accountedHealth.Observe(hit.hpBefore, hit.hpAfter, hit.appliedDamage);
        // A native backup has a player slot but no run seat. Her caller earns the damage and kills.
        const int allySeat = hit.attackerIsPlayer ? OnlineAllySeatOf(hit.attacker) : -1;
        // A thrown grenade's or a bomb's hit names the grenade: its thrower's.
        const int thrower = hit.attackerIsPlayer || hit.attacker == 0 ? -1 : OnlineGrenadeThrower(*session, engine::ClassName(hit.attacker));
        if (removed) {
            const int seat = !hit.attackerIsPlayer ? thrower : allySeat >= 0 ? allySeat : context.SeatFor(hit.attacker);
            if (hit.attackerIsPlayer && context.HasSeat(seat)) personal[seat].Damage(removed, now);
            if (const int which = allySeat >= 0 ? BackupIndexOf(hit.attacker) : -1;
                which >= 0 && which < 2 && ++backupHits[which] <= 6)
                RM_LOGI("online backup: host: native %s for P%d hit %s hp %d -> %d", BackupNameOf(hit.attacker), seat + 1,
                        engine::ClassName(hit.enemy).c_str(), hit.hpBefore, hit.hpAfter);
            NoteHurt(*session, hit.enemy, seat, removed, hit.maxHp, now);
            // Frailty online (the Frailty Rework workshop, "each player pays for their own shots"); Sheva's hits are no one's gun.
            if (hit.attackerIsPlayer && allySeat < 0) OnlineChargeGunHit(*session, seat, hit.attacker, removed, hit.rawDamage);
        }
        if (boss.unit && hit.enemy == boss.unit && hit.attackerIsPlayer && allySeat < 0) lastBossHit = hit;
        if (const auto add = bossAdds.find(hit.enemy); add != bossAdds.end() && add->second.ticket == enemy.ticket && hit.attackerIsPlayer &&
            allySeat < 0) {
            add->second.hit = hit;
            add->second.hitAt = now;
        }
        if (hit.killed && boss.unit && enemy.ticket == boss.ticket && BossKeepsLastPoint(*session)) {
            // A phase left (or down): it goes down instead (DriveBossPhases), never counted here; a boss that counts at its
            // last point (Uroboros Aheri) is counted there.
            SafeStore<std::int16_t>(hit.enemy + re5::off::kHp, 1);
            RM_LOGW("online boss: host: a hit took the %s to 0 while its last point is kept: back to 1 (%s)", boss.name.c_str(),
                    online_bosses::CountsAtLastPoint(boss.cls) ? "it counts dead there" : "it goes down");
            return;
        }
        if (hit.killed && allySeat >= 0) {
            // Her kill: its facts without a player's (her gun, her melee are none of the caller's), counted for the caller.
            EnemyHitResult hers = hit;
            hers.attacker = 0;
            hers.attackerIsPlayer = hers.attackerIsLocal = false;
            static int told = 0;
            if (told++ < 12) {
                RM_LOGI("online backup: host: %s killed %s; seat %d's (who called her)", BackupNameOf(hit.attacker), engine::ClassName(hit.enemy).c_str(),
                        allySeat);
            }
            CountDeath(startup, *session, enemy, NativeKillEvent(hers, now), "native hit, the backup partner's",
                       context.actors[static_cast<std::size_t>(allySeat)].object, true);
            return;
        }
        if (hit.killed) {
            auto event = NativeKillEvent(hit, now);
            if (hit.attackerIsPlayer) {
                CountDeath(startup, *session, enemy, std::move(event), "native hit", hit.attacker, true);
                return;
            }
            // Its thrower's kill, a grenade's (2026-12-21, the "Online: the next steps" workshop: "kills by a player's own
            // grenades count for their perks"; the user's session of that day: 13 grenade kills were nobody's); a barrel's is the
            // player's who hurt it a moment ago, for the perks alone.
            const auto& watch = watches[enemy.ticket];
            const auto credit = online_traits::CreditOf(true, -1, thrower, -1,
                                                        watch.hurtSeat >= 0 && now - watch.hurtAt < kSpecialKillCredit ? watch.hurtSeat : -1);
            const std::uintptr_t owner = credit.seat >= 0 ? context.actors[static_cast<std::size_t>(credit.seat)].object : 0;
            if (thrower >= 0) {
                event.grenade = true;
                if (const auto hp = engine::ReadHp(owner); hp && hp->max > 0)
                    event.killer_hp_fraction = static_cast<double>(hp->hp) / hp->max;
            }
            CountDeath(startup, *session, enemy, std::move(event),
                       thrower >= 0 ? "native hit, thrown" : credit.seat >= 0 ? "native hit, no player's: the last who hurt it" : "native hit",
                       owner ? owner : hit.attacker, owner != 0, credit.kill);
        }
    }

    // A counted kill's kind for its player's tally (seatKills): the killer's seat, else the card's player when it was their
    // hold or their grenade; a melee kill, a headshot, a blast (a grenade, a launcher), a handgun's, another gun's.
    void TallyKind(int seat, const rm::KillEvent& event, bool melee, bool hit) {
        const auto* card = event.card ? &*event.card : nullptr;
        const bool grenade = event.grenade || (card && card->grenade);
        if (seat < 0 && card && (card->melee || card->grenade)) seat = card->seat;
        if (seat < 0 || seat >= context.players) return;
        auto& k = seatKills[static_cast<std::size_t>(seat)];
        const auto bump = [](std::uint16_t& n) { if (n < 65535) ++n; };
        const std::optional<std::string>& weapon = event.weapon_id ? event.weapon_id : card ? card->weapon_id : event.weapon_id;
        const rm::WeaponBaseDef* gun = !melee && weapon ? g->content->FindWeapon(*weapon) : nullptr;
        const bool blast = !melee && (grenade || (gun && gun->category == rm::WeaponCategory::Launcher));
        if (melee) bump(k.melee);
        else if (event.headshot || (card && card->headshot)) bump(k.headshots);
        if (blast) {
            bump(k.explosive);
            // One grenade's or rocket's kills come together, a second apart at most (solo's NoteAchievementKill).
            auto& at = blastAt[static_cast<std::size_t>(seat)];
            int& n = blastKills[static_cast<std::size_t>(seat)];
            if (at >= 0.0 && event.now - at <= 1.0) {
                ++n;
            } else {
                n = 1;
                at = event.now;
            }
            k.bestBlast = static_cast<std::uint8_t>(std::max<int>(k.bestBlast, std::min(n, 255)));
        }
        // As solo's NoteAchievementKill (a kill of no gun, a skill's, a burn's or the backup partner's, counts as neither), but a
        // guest's hit whose gun is not known here is another gun: the guest's handgun feat only for kills known to be a handgun's.
        if (!melee) {
            if (blast || (gun ? gun->category != rm::WeaponCategory::Handgun : seat != 0 && hit)) k.other = true;
            else if (gun) bump(k.handgun);
        }
    }

    // `ownKill`: false for one that fires `attacker`'s perks and is no kill of theirs (a barrel's, after they hurt it). `hit`:
    // false for one no hit was seen to make (the scan found it dead: a skill's, a burn's, a fall's).
    void CountDeath(OnlineExperimentalStartup& startup, online_run::HostSession& session,
                    const online_combat::Enemy& enemy, rm::KillEvent event, const char* evidence,
                    std::uintptr_t attacker, bool attackerIsPlayer, bool ownKill = true, bool hit = true) {
        // A champion's fall completes its arena: its adds go first (their deaths counted by the scans as they come), then
        // its own death counts (the scan keeps finding it dead).
        if (championTicket && enemy.ticket == championTicket && tracker->size() > 1) {
            if (attackerIsPlayer && attacker && !championKiller) {
                championKiller = attacker;
                championKill = event;
                championOwn = ownKill;
            }
            if (championFellAt < 0.0 || event.now - championFellAt >= 2.0) {
                if (championFellAt < 0.0) {
                    RM_LOGI("online combat: the champion fell; its %zu adds go with it", tracker->size() - 1);
                    championAddsSince = event.now;
                }
                championFellAt = event.now;
                for (const auto& [unit, other] : tracker->live()) {
                    if (other.ticket == championTicket) continue;
                    if (const auto hp = engine::ReadHp(unit); hp && hp->hp > 0) (void)director::Damage(unit, hp->hp);
                }
            }
            return;
        }
        // The arena's own boss counted with its phases' adds alive (2026-12-20, Wesker's finale): as a champion's, its adds go
        // first (their deaths counted by the scans), then it counts (DriveBossPhases asks again each tick, the scan finds it dead):
        // its arena's clear wants none left. A Nightmare's (NIGHTMARE online, 2026-12-23): the last of its two bosses to fall,
        // the boss or its second (DriveBossAdds asks again each tick); the first goes alone, its crew fights on with the other.
        const auto fallAdd = bossAdds.find(enemy.object);
        const bool secondFalls = fallAdd != bossAdds.end() && fallAdd->second.ticket == enemy.ticket && fallAdd->second.second && !boss.unit &&
                                 session.remaining() <= 1;
        const bool bossFalls = boss.unit && enemy.ticket == boss.ticket && !NightmareSecondHolds(session);
        if ((bossFalls || secondFalls) && tracker->size() > 1) {
            if (attackerIsPlayer && attacker && !bossKiller) {
                bossKiller = attacker;
                bossKill = event;
                bossOwn = ownKill;
            }
            bossFalling = true;
            bossFallTicket = enemy.ticket;
            if (bossFellAt < 0.0 || event.now - bossFellAt >= 2.0) {
                if (bossFellAt < 0.0) {
                    RM_LOGI("online boss: host: the %s fell; its %zu adds go with it", secondFalls ? fallAdd->second.name.c_str() : boss.name.c_str(),
                            tracker->size() - 1);
                    bossAddsSince = event.now;
                }
                bossFellAt = event.now;
                for (const auto& [unit, other] : tracker->live()) {
                    if (other.ticket == enemy.ticket) continue;
                    if (const auto hp = engine::ReadHp(unit); hp && hp->hp > 0) (void)director::Damage(unit, hp->hp);
                }
            }
            return;
        }
        if (bossFallTicket && enemy.ticket == bossFallTicket && bossKiller && bossKill && !attackerIsPlayer) {
            const double when = event.now;
            event = *bossKill;
            event.now = when;
            attacker = bossKiller;
            attackerIsPlayer = hit = true;
            ownKill = bossOwn;
            evidence = "native hit, counted after its adds";
        }
        // The champion counted after its adds: its killer as the hit named it.
        if (championTicket && enemy.ticket == championTicket && championKiller && championKill && !attackerIsPlayer) {
            const double when = event.now;
            event = *championKill;
            event.now = when;
            attacker = championKiller;
            attackerIsPlayer = hit = true;
            ownKill = championOwn;
            evidence = "native hit, counted after its adds";
        }
        g_modBlows.erase(enemy.object);  // counted: a record of the mod's damage left (a native hit's kill) is no later unit's
        online_combat::Observation observation{};
        observation.epoch = context.epoch;
        observation.generation = context.generation;
        observation.enemy = enemy;
        observation.source = attackerIsPlayer ? online_combat::Source::DirectPlayer : online_combat::Source::Unknown;
        observation.attacker = attacker;
        const int attackerSeat = context.SeatFor(attacker);
        observation.attackerSlot = attackerSeat >= 0 ? context.actors[attackerSeat].networkSlot : 0xFF;
        observation.killed = observation.spawnProvenanceVerified = observation.liveMappingVerified = true;
        const auto decision = tracker->Inspect(observation);
        if (decision.decision != online_combat::KillDecision::Eligible || !tracker->Reserve(observation)) {
            Stop(startup, "The tracked death could not be verified."); return;
        }
        event.by_player = decision.seat >= 0 && ownKill;
        event.grant_seat_effects = decision.seat >= 0;
        event.target_frozen = FrozenNow(enemy.object, event.now);  // M11b B6: a frozen one shatters, as solo's
        event.elite = eliteTickets.count(enemy.ticket) != 0;        // M11b B6: an elite's pay, a mini-boss's key
        const auto& damage = watches[enemy.ticket];
        event.last_helper = damage.hurtSeat == decision.seat ? damage.previousHitter : damage.hurtSeat;
        event.hurt_by = watches[enemy.ticket].hurtBy;                // Bonus Time's Tag Team
        if ((boss.unit && enemy.ticket == boss.ticket) || (championTicket && enemy.ticket == championTicket)) {
            if (!event.card) event.card.emplace();
            event.card->boss = true;
        }
        const bool meleeKill = event.was_melee.value_or(false) || (event.card && event.card->melee);
        const auto result = session.Killed(enemy.ticket, decision.seat, event);
        if (!result.counted || !tracker->Complete(observation)) {
            Stop(startup, "The director could not confirm a kill."); return;
        }
        // The Bounty Board's melee contract online (2026-12-20, the Online: Next Moves workshop, E2 "team"): either player's
        // melee kill counts for the team's (the guest's as its copy here plays its melee move, or holds the enemy).
        if (const auto* stop = session.ArenaStop(); meleeKill && stop && stop->contract == "melee") {
            const int count = session.ContractMeleeKills();
            if (count != contractToldAt) {
                contractToldAt = count;
                RM_LOGI("online stop: host: a melee kill (seat=%d) counts for the team's contract: %d of %d%s", decision.seat, count,
                        stop->contract_target, count == stop->contract_target ? ", done" : "");
            }
        }
        // The arena's own boss counted (2026-12-10, the order's NEXT): its arena ends here, and the host keeps it in its fall
        // and clears its death's story flags while the match lasts (OnlineBossFight::Beaten, DriveOnlineBossFall).
        if (boss.unit && enemy.ticket == boss.ticket) {
            const std::uintptr_t fell = boss.unit;
            const bool burst = NightmareLastPoint(session);  // its second stands: it leaves in a burst, no death of its own
            boss.Beaten(event.now);
            if (burst) {
                PlayEliteLook("explosive", fell);
                ClearBossEventFlags(fell, "a Nightmare boss fell before its second (online host)");
                g_onlineDeadBoss.Clear();  // no fall of its own to keep it in
                const bool gone = engine::DeleteUnit(fell);
                RM_LOGI("nightmare: host: the %s fell first, its second still stands: it leaves in a burst, no death of its own (%s)",
                        boss.name.c_str(), gone ? "removed" : "removal FAILED");
            }
        }
        // Plague's cloud (desk next-things-for-online, G, 2026-12-28): a Plague-poisoned enemy's death lets it out here as solo's
        // (its poison the seat's that set it; its look on the guest's PC too, online_gun_wire.inc).
        if (const auto fell = engine::ReadHp(enemy.object)) PlagueOnDeath(enemy.object, fell->max, event.now);
        // M11b B6: the kill's procs (a Cryo kill's chill around, a shatter, a blast) from where it fell, its killer's.
        if (decision.seat >= 0 && !result.procs.empty()) QueueProcs(enemy.object, OnlineKillProcs(session, startup.sittingEpoch, decision.seat, result.procs), decision.seat);
        if (event.by_player && context.players > 2) {
            for (int i = 0; i < context.players; ++i) {
                if (i != decision.seat && (event.hurt_by & (1u << i)) && assists[i] < 65535) ++assists[i];
            }
        }
        if (event.by_player) personal[decision.seat].Kill(event.now, session.SeatChainSeconds(decision.seat));  // Lazy Killer's 6 s
        TallyKind(event.by_player ? decision.seat : -1, event, meleeKill, hit);
        // What the kill gives back: rounds, a reload, a perk's item, in the bag of the player whose kill it was (2026-12-21).
        if (decision.seat >= 0) OnlineKillPays(session, startup.sittingEpoch, decision.seat, result, event.now);
        watches.erase(enemy.ticket);
        eliteTickets.erase(enemy.ticket);
        lastActivity = event.now;
        nextSpawn = event.now + 1.5; // allow the native network manager to retire the dead ID
        nextSnapshot = 0.0;
        g->onlineWave.displayRemaining = session.remaining();
        RM_LOGI("online combat: kill ticket=%llu seat=%d remaining=%d (%s)", static_cast<unsigned long long>(enemy.ticket),
                decision.seat, session.remaining(), evidence);
        // A boss's add that is a boss itself: into the floor and gone, never the story's death (mod.cpp TameAddDeaths).
        if (const auto add = bossAdds.find(enemy.object); add != bossAdds.end() && add->second.ticket == enemy.ticket) {
            QueueAddFall(enemy.object, event.now);
            RM_LOGI("online boss: host: the boss's add %s is beaten: it dives into the floor and goes", add->second.cls.c_str());
            bossAdds.erase(add);
        }
        if (result.arena_complete) {
            ObserveFalls(session, event.now);
            if (falls.Wiped()) {
                playerDied = true;
                Stop(startup, online_survivors::WipeReason(falls.players)); return;
            }
            // A confirmed kill can arrive in the frame a partner starts dying.
            // Carry a zero-HP owner into the replay without charging a death
            // to someone whose rescue window hadn't expired when combat ended.
            std::uint8_t incapacitated = 0;
            for (int seat = 0; seat < context.players; ++seat) {
                const auto hp = engine::ReadHp(context.actors[seat].object);
                if (hp && hp->max > 0 && hp->hp <= 0) incapacitated |= static_cast<std::uint8_t>(1u << seat);
            }
            clearRecovery = incapacitated;
            if (tracker->size() || !Publish(startup, netprobe::ArenaPhase::Cleared, 0)) {
                Stop(startup, "Arena completion could not be confirmed."); return;
            }
            cleared = true;
            clearedAt = event.now;
            g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
            g->onlineWave.displayPhase = 2;
            g->onlineWave.message = "Online Rogue arena cleared.";
        }
    }
};
