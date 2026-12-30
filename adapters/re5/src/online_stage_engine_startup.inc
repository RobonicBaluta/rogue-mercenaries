// RE5 binding for the startup bridge. Include after
// OnlineWaveConditions, online_stage_engine_selection.inc and
// online_startup_grid_callbacks.inc; include online_stage_netprobe.h at file
// scope. The host's run is driven by OnlineStageCombat after preparation.

struct OnlineExperimentalStartup {
    online_startup::NetProbePort transport;
    std::unique_ptr<online_startup::Bridge<online_startup::NetProbePort>> bridge;
    OnlineStartupCatalog catalog;
    online_intermission::OwnerHeals heals;
    std::uint64_t epoch = 0;
    std::uint64_t firstEpoch = 0;
    // The first arena played since both PCs met (firstEpoch but for a saved run going on, whose own is from before): what the
    // guest's perks earned is counted from here on both PCs, so a game started again leaves neither with counts of its own.
    std::uint64_t sittingEpoch = 0;
    int checkpointArena = 0;
    int groupPlayers = 2, ownRunSeat = -1;
    std::uint64_t poseEpoch = 0;
    double posePoll = 0.0, posePublish = 0.0;
    double rematchStart = -1.0, rematchPoll = 0.0, rematchPublish = 0.0;
    int rematchYes = -1;
    // Achievements, the guest: its own kills this arena from the host's last HUD block (sent while the arena is active
    // only; the clear's snapshot has none), for the epoch it came with (-1 none seen).
    int guestOwnKills = -1;
    std::uint64_t guestOwnKillsEpoch = 0;
    bool settlementQueued = false;
    bool confirmedWipe = false;
    bool continuationQueued = false;  // M11b B9: a map travel recorded where this run goes on from
    int continuedArena = 0;           // M11b B9: the arena a saved run went on at (its earnings replace an earlier attempt's)
    // The saved run goes on at a won arena's reward (2026-12-20, online_save_mark.h): nothing to fight, its results open once
    // both bags are back. Until the next arena.
    bool wonStart = false;
    // START AT (test builds, 2026-12-11): the arena this run opened at (0: its first). Such a run posts nothing on either PC:
    // no earnings, banking, continuation, unlocks or achievements (CheckpointOnlineArena, SettleOnlineProfile).
    int startAt = 0;
    // DAILY FOR TWO (online_daily_two.h): the day this run plays as the co-op daily ("" a normal run), every arena's earnings
    // kept under it (RecordOnlineEarnings); a new one's try counted once its first arena starts (CountCoopDaily).
    std::string daily;
    bool dailyToCount = false;
    bool firstDailySeat = true;  // P1 and P3 share the first daily character
    bool dailyOpen = false;  // counted, its first arena not over yet (EndDailyTry)
    // RANDOM drew this player's character in the lobby (Roll the Dice, Wheel of Fortune at the run's end; every achievement
    // online, 2026-12-28). A saved run going on: not known, so not.
    bool randomPick = false;
    bool refused = false;            // Begin refused this match for good: the stage stops with `message`
    std::uint32_t budget = 0;
    std::uint32_t sequence = 0;
    int generation = -1;
    int stage = 0;  // the loaded map's online key (online_maps.h)
    std::uintptr_t owner = 0;
    OnlineDeathBinding deathGroup;
    int deathGeneration = -1;
    bool host = false;
    double nextHeartbeat = 0.0;
    double nextEnemyLog = 0.0;
    std::uint32_t loggedBudget = 0;  // the host's advertised first budget last logged by a guest's Begin
    std::optional<double> routeChosenAt;
    std::string message;
    bool abortAnnounced = false;
    int abortAttempts = 0;

    // What the start waits for, for the log (ExistingOpponentsCleared's last answer).
    std::string waitingFor;

    // No enemy is left from before (a Duo stage's Mercenaries ones, an ended arena's). A campaign room's own units do not count
    // (online_room_units.h): nothing in that room makes them go.
    bool ExistingOpponentsCleared() {
        LookAtOnlineRoom();
        const auto list = ReadOnlineArenaEnemyList();
        waitingFor = "the enemy list, which could not be read";
        if (!list) return false;
        for (std::uint32_t i = 0; i < list->count; ++i) {
            std::uintptr_t object = 0;
            if (!SafeRead(list->array + static_cast<std::size_t>(i) * sizeof(object), object)) return false;
            if (!object || g_onlineRoomUnits.Own(object)) continue;
            waitingFor = OnlineUnitText(object);
            if (!engine::IsKindOf(object, re5::addr::kDtiUEnemy)) return false;
            const auto cls = engine::ClassName(object);
            if (cls.empty()) return false;
            if (cls == "uEm62") continue; // harmless wildlife, not an opponent
            const auto hp = engine::ReadHp(object);
            if (!hp || hp->hp > 0) return false;
        }
        waitingFor.clear();
        return true;
    }

    void AnnounceAbort(const char* reason) {
        message = reason ? reason : "Online preparation stopped.";
        if (bridge) bridge->Stop(message.c_str());
        if (host && epoch && !abortAnnounced && abortAttempts < 3 && sequence != UINT32_MAX) {
            ++abortAttempts;
            netprobe::ArenaSnapshot stopped{epoch, ++sequence, budget, budget, netprobe::ArenaPhase::Aborted, stage};
            abortAnnounced = netprobe::PublishArenaSnapshot(stopped);
        }
    }

    // Bound to the captured match, actual local player, handshake, arena epoch,
    // and inventory exchange. Rechecked by the owner-side inventory adapter
    // before every mutation. This does not authenticate a malicious peer.
    static bool Guard(void* opaque, std::uint64_t expectedEpoch, std::uint32_t revision,
                      int expectedGeneration, std::uintptr_t player) {
        const auto* self = static_cast<const OnlineExperimentalStartup*>(opaque);
        const auto deadline = g_onlineStartupHoldDeadline.load(std::memory_order_relaxed);
        if (!self || !g || !revision || self->epoch != expectedEpoch || self->generation != expectedGeneration ||
            !deadline || GetTickCount64() >= deadline || g->disabled.load(std::memory_order_relaxed) ||
            g->matchGeneration != expectedGeneration || !g->match.inMatch || !IsOnlineMercenaries() ||
            !player || player != self->owner || engine::LocalPlayer() != player || !director::NativeSpawnsBlocked() || !ReadMercTimer().recent ||
            netprobe::GetHandshakeStatus().compatibility != netprobe::Compatibility::Compatible) return false;
        const auto arena = netprobe::GetArenaExchangeStatus();
        const auto inventory = netprobe::GetInventoryExchangeStatus();
        return arena.armed && arena.localIsHost == self->host && arena.localReady && arena.peerReady &&
               arena.hasSnapshot && !arena.snapshotStale && arena.snapshot.epoch == expectedEpoch &&
            arena.snapshot.phase == netprobe::ArenaPhase::Preparing && arena.snapshot.target == self->budget &&
            arena.snapshot.stage == self->stage && rmre5::host::OnlineStageKey() == self->stage &&
               inventory.armed && inventory.epoch == expectedEpoch;
    }

    // `restoreOwn` (M11b B9, CONTINUE ONLINE RUN): puts this player's saved grid and health back before the inventories
    // meet; required when g->onlineContinue is armed.
    bool Begin(double now, std::uint64_t freshHostEpoch, std::function<online_startup::Prepare()> restoreOwn = {}) {
        if (bridge || !g || !g->content || !std::isfinite(now) || !g->match.inMatch || !IsOnlineMercenaries() ||
            g->run->HasActiveRun() ||
            !director::NativeSpawnsBlocked() || !ReadMercTimer().recent) return false;
        const auto arena = netprobe::GetArenaExchangeStatus();
        // M11b B9: a saved run going on opens with its own next arena's budget, not a new run's first.
        const auto* going = g->onlineContinue ? &*g->onlineContinue : nullptr;
        // A new run's first arena: the host's budget at its own Ascension pick (its session's run plays at it); the guest's,
        // the host's advertised one when a level of this content makes it, the host's lobby's level first (2026-12-19: a host
        // at Ascension 8 had its Crowded arena of 63 refused against the 50 both sides reckoned without it).
        // START AT (test builds, the Online: Next Moves workshop's B1, 2026-12-11): a new run opens at its boss when the host
        // chose it and both loaded that boss's stage (the host's: its START AT boss; the guest's: a boss arena under its host's
        // lobby value), else a normal run on both; both then expect its boss alone (online_start_at::kBudget).
        const int loadedStage = rmre5::host::OnlineStageKey();
        // DAILY FOR TWO: a new run as the day's co-op daily (the host's ONLINE CO-OP row, the guest's host's lobby): it opens
        // at its first arena, at no Ascension, each PC playing its seat of the day.
        const std::string dailyHere = going ? std::string() : OnlineDailyHere(arena.localIsHost);
        const rm::DailyPlan dailyPlan = OnlineDailyPlan(dailyHere);
        const auto group = netprobe::CurrentGroup();
        if (!group.Pair() && (group.localRunSeat < 0 || group.Host() != arena.localIsHost)) return false;
        firstDailySeat = group.Pair() ? arena.localIsHost : group.localRunSeat % 2 == 0;
        const auto dailySeat = online_daily::SeatOf(dailyPlan, firstDailySeat);
        // A saved co-op daily going on: its saved seat, lent as the day's was (this profile may not have it open).
        const auto savedDailySeat = going ? OnlineSavedDailySeat() : std::nullopt;
        const int opensAt = going || !dailyHere.empty() ? 0 : OnlineStartAtHere(arena.localIsHost, loadedStage);
        // ... as its boss's Nightmare (NIGHTMARE online, 2026-12-23): the host's row, the guest's host's lobby; its second boss
        // with it in the budget both expect (online_nightmare::StartBudget).
        const bool opensNightmare = opensAt > 1 && OnlineStartAtNightmareHere(arena.localIsHost);
        int ascension = 0;
        std::optional<std::uint32_t> expectedBudget;
        if (going) {
            expectedBudget = 1;
        } else if (opensAt > 1) {
            expectedBudget = OnlineStartBudget(loadedStage, opensNightmare);
            ascension = arena.localIsHost ? g->run->AscensionPick() : online_sessions::HostLobbyAscension();
        } else if (arena.localIsHost) {
            ascension = dailyHere.empty() ? g->run->AscensionPick() : 0;  // a daily plays at none
            expectedBudget = online_startup::FirstCoopBudget(*g->content, ascension, group.players);
        } else if (arena.hasSnapshot && !arena.snapshotStale && arena.snapshot.phase == netprobe::ArenaPhase::Preparing) {
            const int lobby = online_sessions::HostLobbyAscension();
            if (const auto level = online_startup::FirstCoopAscension(*g->content, arena.snapshot.target, lobby, group.players)) {
                ascension = *level;
                expectedBudget = arena.snapshot.target;
                if (*level != lobby && loggedBudget != arena.snapshot.target) {
                    loggedBudget = arena.snapshot.target;
                    RM_LOGI("online startup: the host's first arena (%u enemies) is Ascension %d's; its lobby says %d",
                            arena.snapshot.target, *level, lobby);
                }
            } else if (loggedBudget != arena.snapshot.target) {
                loggedBudget = arena.snapshot.target;
                RM_LOGW("online startup: the host's first arena (%u enemies) is no Ascension level's of this version (its lobby says %d)",
                        arena.snapshot.target, lobby);
                onlinetry::Note("the host's first arena (" + std::to_string(arena.snapshot.target) + " enemies) fits no Ascension level here");
            }
        }
        const auto builtCatalog = OnlineBuildStartupCatalog(!group.Pair());
        if (!arena.armed || !arena.localReady || !arena.peerReady || !expectedBudget || !builtCatalog) return false;
        bool actualHost = false;
        std::vector<rm::PlayerSpot> spots;
        if (!OnlineWaveConditions(now, actualHost, spots) || actualHost != arena.localIsHost) return false;
        if (!online_maps::Supported(loadedStage)) return false;
        stage = loadedStage;
        host = actualHost;
        const nlohmann::json own = going ? nlohmann::json::parse(going->own, nullptr, false) : nlohmann::json();
        const auto ownInt = [&own](const char* key, int fallback) {  // never throws on the game's thread
            const auto it = own.is_object() ? own.find(key) : own.end();
            return it != own.end() && it->is_number_integer() ? it->get<int>() : fallback;
        };
        if (going && (going->host != host || !own.is_object() || !restoreOwn || (host && going->resume.empty()))) {
            refused = true;
            message = going->host != host ? (going->host ? "Your saved online run goes on with you as its host."
                                                         : "Your saved online run goes on with your partner as its host.")
                                          : "Your saved online run's items could not be read.";
            return false;
        }
        groupPlayers = group.players;
        ownRunSeat = group.Pair() ? (host ? 0 : 1) : group.localRunSeat;
        if (going && !online_roster::SavedSeatMatches(group, host, ownInt("players", 2), ownInt("run_seat", group.Pair() ? (host ? 0 : 1) : -1))) {
            refused = true;
            message = "Rejoin this saved run in your original player slot with the same group size.";
            return false;
        }
        if (going && ownInt("stage", -1) != loadedStage) {
            refused = true;
            message = std::string("Your saved online run goes on at ") + online_maps::Name(ownInt("stage", 0)) + ".";
            return false;
        }
        if (host && !ExistingOpponentsCleared()) {
            if (now >= nextEnemyLog) {
                nextEnemyLog = now + 15.0;
                const auto manager = ReadOr<std::uintptr_t>(re5::addr::kSEnemyInstance, 0);
                const auto count = manager ? ReadOr<std::int32_t>(manager + re5::off::kSEnemyCount, -1) : -1;
                const auto array = manager ? ReadOr<std::uintptr_t>(manager + re5::off::kSEnemyArray, 0) : 0;
                RM_LOGI("online startup: waiting for opponents/list (manager=%08X count=%d array=%08X): %s",
                        static_cast<unsigned>(manager), count, static_cast<unsigned>(array), waitingFor.c_str());
            }
            message = g->onlineWave.armedAt > 0 && now - g->onlineWave.armedAt > 120.0
                          ? "Preparation timed out: remaining opponents or enemy list unavailable."
                          : "Clear the remaining Mercenaries enemies before the Rogue arena.";
            return false; // caller must stop/restore the native match on timeout
        }
        budget = *expectedBudget;
        generation = g->matchGeneration;
        owner = engine::LocalPlayer();
        catalog = *builtCatalog;
        // Reject unsupported local actors/selections before binding an epoch on
        // the wire. Any later failure must explicitly announce an abort.
        const auto localCaps = VerifiedCapabilities();
        if (going && host) {
            // The host's budget is the saved run's, from a session made as the bridge will make it.
            const bool pool = autopilot::CanChangeStage() && autopilot::OnlineFlowAvailable();  // the bind's nativeRematch
            bool won = false;
            const auto resumed = online_run::ResumedArenaBudget(g->content, online_run::OnlineRunProfile(g->run->profile()), localCaps,
                                                                pool ? OnlineRunMapPool() : std::vector<int>{},
                                                                OnlineEnemyClasses(), g->settings.onlineBosses || OnlineBossChampion(),
                                                                going->resume, loadedStage, now, g->settings.onlineElites, OnlineBossChampion(),
                                                                OnlineBossStages(), &won, OnlineBingoParts());
            if (!resumed || won != savemark::Won(OnlineSaveMark(going->own))) {
                refused = true;
                message = "Your saved online run could not go on here.";
                return false;
            }
            budget = *resumed;
        } else if (going) {
            if (!arena.hasSnapshot || arena.snapshotStale || arena.snapshot.phase != netprobe::ArenaPhase::Preparing) return false;
            budget = arena.snapshot.target;  // the host's, from its save
        }
        if (!dailyHere.empty() && !dailySeat) {
            refused = true;
            message = "Today's co-op daily could not be planned on this PC.";
            RM_LOGW("online daily: %s: the co-op daily of %s has no seat here", host ? "host" : "guest", dailyHere.c_str());
            return false;
        }
        if (!dailyHere.empty() && !g->run->CoopDailyOpen(dailyHere)) {
            refused = true;
            message = "You played today's co-op daily: one try a day.";
            RM_LOGI("online daily: %s: refused, this PC has played the co-op daily of %s", host ? "host" : "guest", dailyHere.c_str());
            return false;
        }
        auto localSelection = OnlineCaptureStartupSelection(catalog, localCaps, dailySeat ? &*dailySeat : savedDailySeat ? &*savedDailySeat : nullptr);
        if (!localSelection) { message = "Local character, outfit or capabilities are unsupported."; return false; }
        if (going && !group.Pair()) localSelection->savedOwner = static_cast<std::uint8_t>(ownRunSeat + 1);
        if (host) {
            // Caller must generate a fresh session-specific nonzero epoch and
            // ensure no legacy arena snapshot has already been sent.
            if (!freshHostEpoch || arena.hasSnapshot) return false;
            epoch = freshHostEpoch;
        } else {
            if (!arena.hasSnapshot || arena.snapshotStale || arena.snapshot.phase != netprobe::ArenaPhase::Preparing ||
                arena.snapshot.target != budget || arena.snapshot.remaining != budget) return false;
            epoch = arena.snapshot.epoch;
        }
        online_startup::Callbacks callbacks;
        callbacks.players = group.players;
        callbacks.validateSelection = [this](const auto& selection, bool peer, const rm::Capabilities& shared) {
            return OnlineValidateStartupSelection(selection, peer, catalog, shared);
        };
        callbacks.enemyClasses = OnlineEnemyClasses();  // M11b B7
        // The Duo stages and, since 2026-12-06, the campaign areas that work online; since 2026-12-28 the fan maps both PCs have.
        callbacks.arenaPool = OnlineRunMapPool();
        if (host) {
            std::string fans;
            for (const int key : OnlineFanPool()) fans += (fans.empty() ? "" : ", ") + std::string(online_maps::Name(key)) + " (" + std::to_string(key) + ")";
            const bool cemetery = OnlineNemesisFanShared();
            RM_LOGI("online fan maps: host: the run's routes may take %s%s", fans.empty() ? "no fan map (none both PCs have, or not agreed yet)" : fans.c_str(),
                    cemetery ? "; Nemesis may fight in the Raccoon City Cemetery" : "");
        }
        callbacks.runLength = OnlineRunLengthId(*g->run);  // M11b B1: the host's choice in ONLINE CO-OP, while open
        // Champion fights at the boss arenas (the user's pick until bosses are seen online) come with the bosses (test builds;
        // the wider classes are on for every host since 2026-12-09, champion fights not yet).
        // M11b B8 (2026-12-06): with the boss probe on, its boss is every one's champion (the developer config turns the
        // probe on by itself, so an ordinary online run tests it at arena 4).
        callbacks.bossChampion = OnlineBossChampion();
        callbacks.champions = g->settings.onlineBosses || callbacks.bossChampion.has_value();
        callbacks.elites = g->settings.onlineElites;  // M11b B6: the host's profile opens them, as offline
        callbacks.stopDropsWork = engine::Caps().itemDrops;  // the Quartermaster's Bet needs the item maker's hook, as solo's
        callbacks.ownWallets = true;  // each player's own Naira (2026-12-21, M1 "give")
        callbacks.installedEnemyMods = g->run->installed_enemy_mods();  // its mods folder's enemies, as solo's (2026-12-23)
        callbacks.mapEdits = g->run->map_edits();  // the F8 editor's spawn points, as solo's (2026-12-28 p-edits)
        if (host && !callbacks.mapEdits.empty()) RM_LOGI("online map edits: host: %zu edited map(s) go into the run's points", callbacks.mapEdits.size());
        callbacks.nemesisTest = g->settings.testNemesis;  // START AT arena 4 can be Nemesis (desk nemesis-as-a-boss)
        // Project Bingo's parts both PCs run, by their lobby words (2026-12-25, desk project-bingo-online: "only what both PCs run").
        if (host) callbacks.bingoParts = OnlineBingoParts();
        // The lobby exposes one partner. In groups each owner's selection carries its own installed pack bits.
        if (host && group.Pair()) callbacks.pairPacks = OnlinePairPacks();
        if (host && !group.Pair()) callbacks.packCatalog = catalog.packs;
        callbacks.bingoTest = host && g->settings.testProjectBingo;  // solo's test switch: the cult at 2, the Sisters at 3
        callbacks.ascension = ascension;  // the first arena's Ascension level (FirstCoopBudget), as reckoned above
        // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): with Settings::onlineBosses
        // the boss arenas fight the bosses made to work online; the rest stay champion fights (the probe's boss, if on).
        callbacks.bossStages = OnlineBossStages();
        if (host && !callbacks.bossStages.empty()) {
            std::string on, off;
            for (const auto& b : online_bosses::kBosses) {
                const rm::MapDef* map = g->content->FindMapByStage(b.stage);
                if (!map || !map->boss) continue;
                std::string& list = b.online ? on : off;
                list += (list.empty() ? "" : ", ") + map->boss->name;
            }
            RM_LOGI("online boss: real bosses on (TEST BUILD or adapter.json online_bosses): %s; champion fights for %s", on.c_str(),
                    off.empty() ? "none" : off.c_str());
        }
        if (host && callbacks.bossChampion) {
            RM_LOGI("online run: length %s; the boss probe's %s (%s, health %d) where the bosses would be",
                    callbacks.runLength.empty() ? "(the first)" : callbacks.runLength.c_str(), callbacks.bossChampion->name.c_str(),
                    callbacks.bossChampion->unit_class.c_str(), callbacks.bossChampion->hp);
        } else if (host) {
            RM_LOGI("online run: length %s, no boss arenas online yet%s", callbacks.runLength.empty() ? "(the first)" : callbacks.runLength.c_str(),
                    callbacks.champions ? "; champion fights where the bosses would be" : "");
        }
        if (host && callbacks.enemyClasses.size() > 1) {
            std::string list;
            for (const auto& cls : callbacks.enemyClasses) list += " " + cls;
            RM_LOGI("online combat: more enemies on (the default; adapter.json online_more_enemies false turns them off):%s", list.c_str());
        }
        callbacks.makeSandboxProfile = [this](const auto& local, const auto& peer, const rm::Capabilities& shared) {
            return OnlineMakeStartupSandbox(local, peer, catalog, shared);
        };
        SetOnlineStartingGridCallbacks(callbacks, epoch, generation, &OnlineExperimentalStartup::Guard, this,
                                       going ? start_items::StartHands{}
                                             : OnlineStartHandsOf(*localSelection, catalog, localCaps,
                                                                  dailySeat ? &online_daily::SeatPerks(dailyPlan, firstDailySeat) : nullptr));
        if (going) {
            callbacks.continued = true;
            // From the host's fight kept in that arena (online_fight_keep.h): the session plays the arena again from it.
            callbacks.resume = host ? fightkeep::RedoResume(going->resume, going->own, going->fight) : std::string();
            callbacks.prepareOwnInventory = std::move(restoreOwn);
        }
        callbacks.startAt = opensAt;
        callbacks.startAtNightmare = opensNightmare;
        callbacks.daily = dailyHere;
        auto candidate = std::make_unique<online_startup::Bridge<online_startup::NetProbePort>>(transport, std::move(callbacks));
        const auto bind = [&] { return candidate->Begin(g->content, localCaps, *localSelection, epoch, budget, now, stage,
                                                        autopilot::CanChangeStage() && autopilot::OnlineFlowAvailable()); };
        bool bound = false;
        if (host) {
            const auto prepared = online_startup::PublishPreparingAndBind(epoch, budget,
                [](const auto& snapshot) { return netprobe::PublishArenaSnapshot(snapshot); }, bind, stage);
            sequence = prepared.lastSequence;
            abortAnnounced = prepared.abortPublished;
            bound = prepared.bound;
            if (!prepared.preparingPublished) epoch = 0;
            else nextHeartbeat = now + 1.0;
        } else bound = bind();
        if (!bound) {
            AnnounceAbort("Online startup could not be bound to this match.");
            return false;
        }
        bridge = std::move(candidate);
        firstEpoch = sittingEpoch = epoch;
        // RANDOM's draw (WHEEL OF FORTUNE, ROLL THE DICE), as solo's run end checks it: the character it drew (online at once, in
        // the lobby: PickRandom) the one this PC plays, never a daily's fixed seat (the second read, 2026-12-28: a menu RANDOM left
        // on counted a DAILY FOR TWO).
        {
            const auto characters = g->run->Characters();
            randomPick = !going && dailyHere.empty() && g->random && g->selectedCharacter >= 0 &&
                         g->selectedCharacter < static_cast<int>(characters.size()) &&
                         characters[static_cast<std::size_t>(g->selectedCharacter)].id == localSelection->character;
        }
        daily = dailyHere;
        dailyToCount = !dailyHere.empty();
        if (dailyToCount)
            RM_LOGI("online daily: %s: the run is the co-op daily of %s, played as %s (%s) with %zu perks of the day", host ? "host" : "guest",
                    dailyHere.c_str(), dailySeat->character.c_str(), dailySeat->skin.c_str(), online_daily::SeatPerks(dailyPlan, firstDailySeat).size());
        if (going) {
            // A saved co-op daily goes on under its own day (its checkpoint's), its try counted when it began.
            if (const auto& cp = g->run->profile().online_run; cp && cp->first_epoch == going->id && !cp->daily_date.empty()) {
                daily = cp->daily_date;
                RM_LOGI("online daily: %s: the saved run goes on as the co-op daily of %s", host ? "host" : "guest", daily.c_str());
            }
            // M11b B9: the saved run goes on: its earnings in the same checkpoint, its arenas counted on from the save, and
            // kept again if this arena stops (its checkpoint still says where it goes on from).
            firstEpoch = going->id;
            KeepOnlineDeveloperRun(firstEpoch, going->own);
            continuationQueued = true;
            g->onlineWave.arenaNumber = std::max(1, ownInt("arena", 1));
            continuedArena = g->onlineWave.arenaNumber;
            // A won arena's save: its earnings are in the checkpoint already, its reward comes back.
            const int mark = OnlineSaveMark(going->own);
            wonStart = savemark::Won(mark);
            if (wonStart) checkpointArena = g->onlineWave.arenaNumber;
            RM_LOGI("online resume: the saved run %llu goes on at %s on %s (budget %u%s)", static_cast<unsigned long long>(going->id),
                    savemark::Name(mark).c_str(), online_maps::Name(stage), budget, wonStart ? "; nothing to fight, the same reward cards" : "");
            // Left during its fight (card E, 2026-12-22): played again with this player's health and bag of then, as solo's; else
            // a fight kept here that the run does not go on from is forgotten (it was this PC's alone).
            if (!going->fight.empty()) {
                const nlohmann::json fight = nlohmann::json::parse(going->fight, nullptr, false);
                RM_LOGI("online resume: %s: arena %d is played again with this player's health and bag of when it was left (%d health; "
                        "its fight was kept as it went), no Untouched bonus%s", host ? "host" : "guest", g->onlineWave.arenaNumber,
                        fight.is_object() ? fight.value("hp", 0) : 0, host ? "; the session plays it as one played again" : "");
                g->toasts.Push("Arena " + std::to_string(g->onlineWave.arenaNumber) +
                               " again, with the health and ammo you left it with. No Untouched bonus.");
            } else if (const auto& cp = g->run->profile().online_run; cp && cp->first_epoch == going->id && !cp->fight.empty()) {
                const auto forgot = g->run->RecordOnlineFight(going->id, std::string());
                RM_LOGI("online resume: %s: this player's fight kept in arena %d is not gone on from (%s): %s", host ? "host" : "guest",
                        g->onlineWave.arenaNumber, host ? "another arena's" : "the host goes on from its part before the arena",
                        forgot.ok() ? "forgotten" : forgot.message.c_str());
            }
            // The part going on is the one kept: a guest's other part (an arena its host's save never reached) goes. As saved: a
            // fan map's part was moved to Public Assembly as CONTINUE armed it (OnlineContinueOffFanMap).
            if (const auto kept = g->run->KeepOnlinePart(going->id, going->ownAsSaved); !kept.ok())
                RM_LOGW("online resume: the part going on could not be kept: %s", kept.message.c_str());
            g->onlineContinue.reset();
        }
        this->startAt = opensAt > 1 ? opensAt : 0;
        if (opensAt > 1) {
            g->onlineWave.arenaNumber = opensAt;
            const rm::MapDef* map = g->content->FindMapByStage(loadedStage);
            RM_LOGI("start at: %s: the run opens at arena %d on %s (%s%s, budget %u); guns at level %d and fully refined, a rocket "
                    "launcher each, Naira for one shop (%lld); it posts nothing",
                    host ? "host" : "guest", opensAt, online_maps::Name(stage), map && map->boss ? map->boss->name.c_str() : "?",
                    opensNightmare ? " as its Nightmare" : "", budget,
                    rm::StartAtGunLevel(g->content->economy()),
                    static_cast<long long>(rm::StartAtNaira(g->content->economy(), group.players)));
        }
        // M11b B9: an online run kept to go on together, while another one starts, is banked first (its checkpoint would
        // keep the new run's earnings out).
        // A START AT run writes nothing, so a saved run stays saved.
        if (const auto* kept = g->run ? g->run->profile().online_run ? &*g->run->profile().online_run : nullptr : nullptr;
            kept && kept->first_epoch != firstEpoch && this->startAt == 0) {
            const std::uint64_t old = kept->first_epoch;
            const auto receipt = BankSavedOnlineRun(*g->run);
            RM_LOGI("online resume: a new online run starts; the saved one (%llu) %s", static_cast<unsigned long long>(old),
                    receipt.ok() ? "was banked" : receipt.status().message.c_str());
            if (receipt.ok() && !receipt->already_banked) g->toasts.Push("Your saved online run was banked.");
        }
        message = "Preparing player selections and inventories.";
        RM_LOGI("online startup: %s bound %s (stage %d) to epoch=%llu",
                host ? "host" : "guest", online_maps::Name(stage), stage,
                static_cast<unsigned long long>(epoch));
        return true;
    }

    // DAILY FOR TWO: this PC's try counts once, as its first arena starts (the host's combat begun, the guest's arena active;
    // online_stage_engine_runtime.inc): a start that fails before then costs no try.
    void CountDailyTry() {
        if (!dailyToCount) return;
        dailyToCount = false;
        const auto counted = g->run->CountCoopDaily(daily, firstDailySeat ? 0 : 1);
        dailyOpen = counted.ok();
        if (counted.ok()) RM_LOGI("online daily: %s: today's co-op daily (%s) counted: one try, used once arena 1 is over", host ? "host" : "guest", daily.c_str());
        else RM_LOGW("online daily: %s: the co-op daily's try could not be counted: %s", host ? "host" : "guest", counted.message.c_str());
    }

    // The co-op daily ended inside its first arena, neither cleared nor wiped (desk online-3: "a fault inside arena 1 gives the
    // try back"): this player leaving uses the try, anything else leaves the day open (RunController::CountCoopDaily).
    void EndDailyTry(bool byChoice) {
        if (!std::exchange(dailyOpen, false)) return;
        if (byChoice) {
            (void)g->run->SpendCoopDaily(daily);
            RM_LOGI("online daily: %s: this player left the co-op daily of %s in its first arena: the day's try is used", host ? "host" : "guest", daily.c_str());
            return;
        }
        RM_LOGI("online daily: %s: a fault ended the co-op daily of %s in its first arena: the day's try comes back", host ? "host" : "guest", daily.c_str());
        g->toasts.Push("DAILY FOR TWO was cut short: today's try is yours again.");
    }

    void Tick(double now) {
        if (!bridge || !std::isfinite(now)) return;
        if (host && now >= nextHeartbeat && bridge->phase() != online_startup::Phase::Aborted) {
            if (sequence == UINT32_MAX) { AnnounceAbort("Online preparation sequence exhausted."); return; }
            netprobe::ArenaSnapshot preparing{epoch, ++sequence, budget, budget, netprobe::ArenaPhase::Preparing, stage};
            preparing.look = bridge->PreparedLook();
            if (!netprobe::PublishArenaSnapshot(preparing)) { AnnounceAbort("Online preparation heartbeat failed."); return; }
            nextHeartbeat = now + 1.0;
        }
        bridge->Tick(now);
        ReportRepairs();
        if (bridge->phase() == online_startup::Phase::Aborted) AnnounceAbort(bridge->error().c_str());
        else if (bridge->phase() == online_startup::Phase::HostPrepared)
            message = "Both players' inventories are ready.";
        else if (bridge->phase() == online_startup::Phase::GuestWaiting)
            message = "Inventory acknowledged; waiting for the host.";
    }

    // The start's repairs (the Online: The Next Level workshop, N4 "repair", 2026-12-10): each in this log with its cells, items
    // and both counts ("Both logs keep the difference, so I still fix its cause"), and a short line for the player whose own
    // bag changed ("your arrows: 35 -> 30, as the host has them").
    void ReportRepairs() {
        if (!bridge || !g) return;
        for (const auto& repair : bridge->TakeRepairs()) {
            RM_LOGW("online start repair: %s %s", host ? "host:" : "guest:", online_start_repair::LogText(repair).c_str());
            const auto line = online_start_repair::PlayerLine(repair, host, [](std::uint16_t id) { return Plain(GridItemName(id)); });
            if (!line.empty()) g->toasts.Push(line, 8.0);
        }
    }

    // OnlineStageCombat publishes Active after the starting inventories are verified.
};
