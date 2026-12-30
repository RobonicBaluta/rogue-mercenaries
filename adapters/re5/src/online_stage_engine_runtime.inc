// Game-thread lifecycle for the experimental Rogue online stage. Native spawn
// ownership is retained throughout preparation, combat and intermission.
std::unique_ptr<OnlineExperimentalStartup> g_onlineStageStartup;
OnlineStageCombat g_onlineStageCombat;
std::unique_ptr<online_stage::ResultsRuntime> g_onlineStageResults;
std::unique_ptr<OnlineRewardGridGuardContext> g_onlineStageRewardGuard;
std::unique_ptr<online_stage::RewardGridDelivery> g_onlineStageRewardGrid;
std::unique_ptr<OnlineStageIntermission> g_onlineStageIntermission;
std::atomic<bool> g_onlineStageUiLost{false};
std::atomic<bool> g_onlineStageStopRequested{false};
double g_onlineStageNextTerminalSnapshot = 0.0;
bool g_onlineStageResultsFailureLogged = false;

#include "online_map_carry.inc"

void OnlinePickupNotice(std::string message, double now) {
    if (g->settings.nativeMatchUi) {
        g->onlineWave.pickupNotice = Upper(Plain(message));
        g->onlineWave.pickupNoticeUntil = now + 4.0;
    } else g->toasts.Push(std::move(message));
}

#include "online_arena_chests.inc"
#include "online_arena_bonus.inc"

struct OnlineRematch {
    online_maps::Replay replay;
    OnlineMapGear gear;
    std::uint64_t epoch;
    std::uint8_t localSlot, peerSlot;
    double startedAt, readyAt = -1, nextReady = 0;
    bool ending = false, freshExchange = false;
    bool left = false;  // the match being left ended on this PC (TickOnlineMapRematch's Loading)
    online_maps::PartnerGone partnerGone;  // the partner's game left during the trip (its Steam lobby, RE5's removal)
    std::uint32_t removals = 0;            // RE5's removals of the other member as the trip began (steamword::Removals)
    bool goneTold = false;
    std::uint32_t partnerEnds = 0;         // the partner's end messages passed as the trip began (PartnerMatchEndsPassed)
    bool hostEndTold = false;
    bool checkpointRequested = false;
};
std::optional<OnlineRematch> g_onlineMapRematch;
bool g_onlineStopOnTrip = false;  // the last stop came during a trip between arenas (the proofs': the next arena's start)
// An arena that did not start loads again (online_stuck.inc), the same one or another in its place.
struct OnlineReload {
    online_maps::Replay replay;
    bool host = false;
    int stuck = -1;         // the arena that did not start
    double armedAt = 0.0;
    int players = 2;        // party size when this decision was made, even during a handshake reset
    double readyAt = -1.0;  // host has all answers and has saved; guest heard the release
    bool ending = false;    // this PC asked the old match's end
    bool left = false;      // ... and that match ended here
    double arrivedAt = -1.0, inMatchAt = -1.0;  // the new match is here (its partner is waited for), and this player last in it
    std::uint64_t id = 0;   // the saved run that goes on in it (0: a new run's first arena)
    std::optional<std::string> resume, own;  // written after every guest has saved the replacement arena
};
std::optional<OnlineReload> g_onlineReload;
std::atomic<bool> g_onlineReloading{false};  // the same for the menu's drawing, which has no g->mutex
void SetOnlineReload(std::optional<OnlineReload> reload) {
    g_onlineReload = std::move(reload);
    g_onlineReloading = g_onlineReload.has_value();
}
// A load that failed stopped this match: whether its run is saved (the stop card's words; its start was gone already).
struct {
    int generation = -1;
    bool keeps = false;
} g_onlineReloadStop;
// The match an arena loaded again in, both players back in it, until its start begins: a partner lost there leaves nothing that
// would stop the match by itself (StopOnReloadPartnerLost).
struct {
    int generation = -1;
    bool host = false;
    std::uint64_t id = 0;  // the saved run going on in it (0: a new run's first arena)
} g_onlineReloadBack;
// STOP chosen over an arena that would not start, in which match, and whether the run goes on later.
struct OnlineStuckLeft {
    int generation = -1;
    bool stopped = false, keeps = false;
    bool Here(int now) const { return stopped && generation == now; }
};
OnlineStuckLeft g_onlineStuckLeft;
// An online run's next arena is armed (the vote's, or one that loads again) and its match not begun: the menus on the way are
// no stretch of menus (DriveMenuSongs), as offline's music::ArenaOnItsWay.
bool OnlineMapTravelOn() { return g_onlineMapRematch.has_value() || g_onlineReload.has_value(); }
// ... and this match's end was asked for it: its countdown runs out.
bool OnlineTravelEnding() {
    if (g_onlineReload) return g_onlineReload->ending && g->matchGeneration == g_onlineReload->replay.previousGeneration;
    return g_onlineMapRematch && g_onlineMapRematch->ending && g->matchGeneration == g_onlineMapRematch->replay.previousGeneration;
}
struct OnlineStageReturn {
    double startedAt = 0, nextSend = 0;
    std::optional<double> peerReadyAt;
    bool ending = false, rematch = false;
};
std::optional<OnlineStageReturn> g_onlineStageReturn;

// The mod ends this match for a trip: the next arena (the vote's), an arena loading again, or the way back to the menus. Its end
// message passes with a player down (online_maps::TravelEndPasses): it was a map travel's only, so the way back after a run won
// with the partner down held its own end back.
bool OnlineTripArmed() { return g_onlineMapRematch.has_value() || g_onlineReload.has_value() || g_onlineStageReturn.has_value(); }
bool OnlineTripEnding() {
    return (g_onlineMapRematch && g_onlineMapRematch->ending) || (g_onlineReload && g_onlineReload->ending) ||
           (g_onlineStageReturn && g_onlineStageReturn->ending);
}
online_maps::EndFallHold g_onlineEndFallHold;

bool BindOnlineDeathPairInMatch();

bool BindOnlineDeathPair() {
    // Called every tick: the hooks' view of the online run as well (the game's Give keeps a run's guns with their owner in
    // every phase of its matches, map loads and preparations included: hooks_combat.cpp, give_guard.h).
    engine::SetRogueOnlineMatch(InRogueOnlineMatch());
    if (BindOnlineDeathPairInMatch()) {
        const bool trip = OnlineTripArmed();
        g_onlineEndFallHold.Bound(g->matchGeneration, trip, trip && ReadOnlinePairNow().hidden);
        return true;
    }
    // The match ended for a trip with a player down (online_maps::EndFallHold): the fall stays hidden while the old stage is
    // up, so the game shows its results (Duo's way on) and not its "continue?" screen. Once the match is over every end
    // message passes; a pair not bound for a moment while its match is still on keeps the trip's own state.
    const bool was = g_onlineEndFallHold.holding;
    const auto pair = ReadOnlinePairNow();
    const bool over = !g->match.inMatch;
    const bool onTrip = over || OnlineTripArmed();
    if (!g_onlineEndFallHold.Keep(g->matchGeneration, onTrip, pair.hidden, pair.listed)) {
        if (was) {
            RM_LOGI("online map: the fallen player's hold lets go (%s)",
                    !pair.listed ? "the old stage's players are gone" : "the trip stopped with the match on");
        }
        return false;
    }
    KeepOnlineDeathPair(true, over || OnlineTripEnding());
    if (!was) {
        RM_LOGI("online map: the match ends for the trip with a player down (%s): the fall stays hidden until the old stage "
                "closes (no game over screen)",
                g->match.inMatch ? "its match still on" : "the match over");
    }
    return true;
}

bool BindOnlineDeathPairInMatch() {
    if (!OnlineArenaOwnsMatch() || !g_onlineStageStartup || g->onlineWave.displayPhase < 1) return false;
    auto& startup = *g_onlineStageStartup;
    const auto ex = netprobe::GetArenaExchangeStatus();
    if (startup.generation != g->matchGeneration || !startup.owner || engine::LocalPlayer() != startup.owner ||
        !ex.armed || !ex.hasSnapshot || ex.snapshotStale || !ex.localReady || !ex.peerReady ||
        ex.localIsHost != startup.host || ex.snapshot.epoch != startup.epoch || ex.snapshot.stage != startup.stage ||
        (ex.snapshot.phase != netprobe::ArenaPhase::Active && ex.snapshot.phase != netprobe::ArenaPhase::Cleared) ||
        netprobe::GetHandshakeStatus().compatibility != netprobe::Compatibility::Compatible) return false;
    const auto group = netprobe::CurrentGroup();
    if (group.players != startup.groupPlayers) return false;
    OnlineDeathBinding binding;
    binding.players = group.players;
    for (const auto& actor : engine::ReadPlayers().players) {
        if (!actor.object || IsBackupPartner(actor.object)) continue;
        if (actor.control != 0 && actor.control != 2) continue;
        const int seat = group.Pair() ? (actor.control == 0 ? 0 : 1) : group.RunSeat(actor.number);
        if (seat < 0 || actor.slot < 0 || actor.slot >= 4) return false;
        // Put this PC first. Other seats retain run order on both host and guests.
        const int i = group.Pair() ? seat : seat == startup.ownRunSeat ? 0 : seat < startup.ownRunSeat ? seat + 1 : seat;
        if (binding.actors[i] || (i == 0) != (actor.control == 0)) return false;
        binding.actors[i] = actor.object;
        binding.slots[i] = actor.slot;
    }
    if (binding.actors[0] != startup.owner) return false;
    for (int i = 1; i < binding.players; ++i) {
        if (!binding.actors[i]) return false;
        for (int j = 0; j < i; ++j)
            if (binding.actors[j] == binding.actors[i] || binding.slots[j] == binding.slots[i]) return false;
    }
    if (startup.deathGeneration != startup.generation) {
        startup.deathGeneration = startup.generation;
        startup.deathGroup = binding;
    }
    if (startup.deathGroup != binding) return false;
    SetOnlineDeathGroup(binding, startup.host, OnlineTripArmed(), OnlineTripEnding());
    return true;
}

std::optional<netprobe::ArenaHud> OnlineCombatHud() {
    const auto& wave = g->onlineWave;
    if (!wave.ownsMatch || wave.disabled || wave.displayPhase != 1 || !g->match.inMatch ||
        wave.generation != g->matchGeneration || g_onlineMapRematch) return std::nullopt;
    return wave.combatHud;
}

// The personal profile is separate from the throwaway host simulation. Keep
// unsaved work across native map changes and retry in order on disk failures.
struct OnlineProfileWrite {
    std::uint64_t firstEpoch;
    std::string character;
    int arena;
    std::optional<rm::OnlineArenaEarnings> award;
    bool complete;
    // M11b B9: where the run goes on from (RunController::RecordOnlineResume), after its arena's earnings.
    struct Continuation {
        bool host = false;
        std::string partner, resume, own;
    };
    std::optional<Continuation> resume;
    bool replay = false;  // M11b B9: the arena a saved run went on at, played again (RecordOnlineEarnings' replay)
    int ascension = 0;    // the run's Ascension level (the host's), kept with the checkpoint (RecordOnlineEarnings)
    bool unranked = false;  // UNRANKED (2026-12-24): the host's pick, kept with the checkpoint: the record never sent
    int map = -1;         // the arena's map key: this player has fought on it, and won there (RunController::NoteMapFought)
    std::string daily;    // DAILY FOR TWO: the co-op daily's day the run is kept under (RecordOnlineEarnings; "" none)
    // The run's end's banking (2026-12-21, the workshop's L): what this PC knows of it for its feats (BankOnlineEarnings), and
    // for its record on the boards (QueueOnlineReceipt) this PC's side, outfit and perks (the host's own; the guest's are its
    // host's to know) and whether developer settings were on here during it.
    std::optional<rm::OnlineRunFacts> facts;
    bool host = false;
    std::string skin;
    rm::StringMap<int> perks;
    bool developer = false;
    int players = 2, seat = -1;
    std::optional<std::string> partner;  // the partner's leaderboards id, a saved run's own (none: this lobby's partner)
    // The arena's feats beyond the record (every achievement online, 2026-12-28): awarded as it is recorded, never kept.
    std::optional<rm::OnlineArenaFeats> feats;
};
std::deque<OnlineProfileWrite> g_onlineProfileWrites;
double g_onlineProfileRetryAt = 0;
// This PC's banking of the online run (BankOnlineEarnings' summary): its Credits, what it opened, its record before it, for
// solo's run end (ServiceOnlineRunEnd, 2026-12-21).
struct OnlineBanked {
    std::uint64_t firstEpoch = 0;
    rm::RunSummary summary;
};
std::optional<OnlineBanked> g_onlineBanked;

// The online run this PC played with developer settings on (its first epoch; 0 none): its record never posts (2026-12-21, the
// workshop's L; solo's MarkDeveloperRun). NoteOnlineDeveloperRun marks it while the arena plays.
std::uint64_t g_onlineDeveloperRun = 0;

void NoteOnlineDeveloperRun(const char* why) {
    if (!g_onlineStageStartup || !g_onlineStageStartup->firstEpoch || !why) return;
    const std::uint64_t run = g_onlineStageStartup->firstEpoch;
    if (g_onlineDeveloperRun == run) return;
    g_onlineDeveloperRun = run;
    RM_LOGI("leaderboards: the online run online_%llu is played with %s on this PC; its record stays off the boards",
            static_cast<unsigned long long>(run), why);
}

bool OnlineRunWentOn() { return g_onlineStageStartup && g_onlineStageStartup->continuedArena > 0; }

// A saved run going on that was played with developer settings here before its save (another game start since).
void KeepOnlineDeveloperRun(std::uint64_t run, const std::string& own) {
    saved_board::Board board;
    if (!run || g_onlineDeveloperRun == run || !saved_board::Read(own, board) || !board.developer) return;
    g_onlineDeveloperRun = run;
    RM_LOGI("leaderboards: the saved online run online_%llu was played with developer settings; its record stays off the boards",
            static_cast<unsigned long long>(run));
}

// The run length an online run of `arenas` arenas has (0: endless), as economy.json's ladder names it ("" none of them).
std::string OnlineLengthIdOf(int arenas) {
    if (arenas == 0) return "endless";
    const auto& ladder = g->content->economy().ladder;
    for (const auto& l : ladder.lengths)
        if (l.arenas == arenas) return l.id;
    // The finale: one more arena after its length's boss (a marathon that earned it has 13).
    if (const auto* after = ladder.finale.boss >= 0 ? ladder.Find(ladder.finale.after) : nullptr; after && after->arenas + 1 == arenas)
        return after->id;
    return {};
}

// The online run's record goes to the boards (2026-12-21, the "Online: the same run as solo" workshop's L, L1 "pair"): each PC
// posts its own (QueueOnlineReceipt), its side and its partner's leaderboards id (the lobby's look says it) with it; the
// CO-OP board shows the two as one row once both are there, and BOUNTY pays each its own, +10% for an online run. Its place
// on that board is asked for the run's end (StartLanding).
void PostOnlineRun(const OnlineProfileWrite& write, rm::RunSummary& s) {
    s.skin_id = write.skin;
    s.perks = write.perks;
    // The id in this run's partner's look (a former partner's would keep the pair off the board; none: the pair still forms
    // when the partner's record names this player).
    const std::string partner = write.partner.value_or(g_season.partnerLookId);
    g->run->QueueOnlineReceipt(s, write.host, partner, write.developer, write.players, write.seat);
    RM_LOGI("leaderboards: online run %s, this PC's record as the %s (%s/%s, %s, %d of %d arenas, %lld points, partner %s): %s",
            s.run_id.c_str(), write.host ? "host" : "guest", s.character_id.c_str(), s.skin_id.c_str(),
            s.length_id.empty() ? "length unknown" : s.length_id.c_str(), s.arenas_cleared, s.arena_count,
            static_cast<long long>(s.run_score), partner.empty() ? "unknown" : "known",
            s.receipt_queued ? "queued" : ("not posted: " + s.receipt_refusal).c_str());
}

// The saved online run given up (ABANDON SAVED RUN, another online run started): banked, and its record sent as solo's
// abandoned run's is (2026-12-21, the user: "check that 'better together' achievement is achievable too": its arenas counted
// for no board, BOUNTY goal or event mission). What the record needs is in this PC's part of the save (online_saved_board.h).
rm::Result<rm::RunSummary> BankSavedOnlineRun(rm::RunController& run) {
    const auto& cp = run.profile().online_run;
    if (!cp) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "no saved online run");
    OnlineProfileWrite write{cp->first_epoch, {}, 0, {}, false};
    if (const auto saved = ReadSavedOnlineRun(*cp)) { write.players = saved->players; write.seat = saved->runSeat; }
    write.host = cp->host;
    saved_board::Board board;
    const bool known = saved_board::Read(cp->own, board);
    if (known) {
        rm::OnlineRunFacts facts;
        facts.length = board.arenas >= 0 ? OnlineLengthIdOf(board.arenas) : std::string();
        write.facts = facts;
        write.skin = board.skin;
        write.perks = board.perks;
        write.partner = board.partner;
        write.developer = board.developer || g_onlineDeveloperRun == cp->first_epoch;
    }
    auto banked = run.BankOnlineEarnings(write.firstEpoch, false, write.facts ? &*write.facts : nullptr);
    if (!banked.ok() || banked->already_banked) return banked;
    rm::RunSummary summary = *banked;
    if (known) PostOnlineRun(write, summary);
    else RM_LOGI("leaderboards: the saved online run %s is from before its record was kept with the save: not sent", summary.run_id.c_str());
    return banked;
}

void ServiceOnlineProfileWrites(double now) {
    if (!g->run || g_onlineProfileWrites.empty() || now < g_onlineProfileRetryAt) return;
    while (!g_onlineProfileWrites.empty()) {
        const auto& write = g_onlineProfileWrites.front();
        rm::Status status;
        if (write.resume) {
            status = g->run->RecordOnlineResume(write.firstEpoch, write.resume->host, write.resume->partner, write.resume->resume,
                                                write.resume->own);
            if (status.ok()) RM_LOGI("online resume: the run's continuation is saved (%s)", savemark::GoesOn(OnlineSaveMark(write.resume->own)).c_str());
        } else if (write.award) {
            // Saved with the earnings; noting the same arena again on a retry changes nothing. A stop's place: no map fought.
            if (!write.award->stop) g->run->NoteMapFought(write.map, write.arena == 1);
            if (write.award->rating && !write.award->cut) g->run->NoteMapWon(write.map);
            const auto& keptCurse = g->run->profile().ascension.kept_curse;
            const std::string keptBefore = keptCurse.empty() ? std::string() : keptCurse.front();
            status = g->run->RecordOnlineEarnings(write.firstEpoch, write.character, write.arena, *write.award, write.replay,
                                                  write.ascension, write.daily, write.unranked, write.feats ? &*write.feats : nullptr);
            // Ascension's kept curse lets go at a cleared arena (2026-12-28, "Online: the next batch").
            if (status.ok() && !keptBefore.empty() && (keptCurse.empty() || keptCurse.front().empty()))
                RM_LOGI("online ascension: arena %d cleared: this player's kept curse %s lets go (the next Cursed start draws a new one)",
                        write.arena, keptBefore.c_str());
            // Each PC's record of the arena for the boards and the run's end's feats (L): the two PCs' lines should match but
            // for each player's own kinds.
            if (status.ok() && !write.award->stop) {
                const auto& a = *write.award;
                const std::string letter = a.rating ? std::string(rm::RatingName(*a.rating)) : std::string("team wipe");
                RM_LOGI("online record: arena %d, stage %d: %s, %.1f s, %d hits, %lld points, %d of %d kills (%d own); own kinds %s (%d "
                        "headshot, %d melee, %d blast, %d handgun%s%s)", write.arena, a.stage, letter.c_str(), a.seconds, a.hits,
                        static_cast<long long>(a.score), a.kills, a.target, a.own_kills, a.kinds ? "said" : "not said", a.own_headshots,
                        a.own_melee, a.own_explosive, a.own_handgun, a.own_other ? ", another gun" : "", a.own_hit ? ", hit" : ", untouched");
            }
        } else {
            const auto receipt = g->run->BankOnlineEarnings(write.firstEpoch, write.complete, write.facts ? &*write.facts : nullptr);
            status = receipt.status();
            if (receipt.ok() && !receipt->already_banked) {
                // A Nightmare beaten at the run's last arena (2026-12-28, "Online: the next batch"): the run's Credits grown.
                if (receipt->nightmare_credits > 0)
                    RM_LOGI("online run end: a Nightmare beaten at the run's last arena: the run's Credits x%.2f (+%lld before the "
                            "complete bonus and Ascension), %lld banked", g->content->economy().nightmare.pay.last_credits_mult,
                            static_cast<long long>(receipt->nightmare_credits), static_cast<long long>(receipt->credits_banked));
                g->toasts.Push("Banked " + std::to_string(receipt->credits_banked) + " Rogue credits.");
                rm::RunSummary banked = *receipt;
                PostOnlineRun(write, banked);  // its record for the boards (L)
                StartLanding(banked);
                g_onlineBanked = OnlineBanked{write.firstEpoch, std::move(banked)};
            }
        }
        if (!status.ok()) {
            RM_LOGW("online profile: %s", status.message.c_str());
            if (status.code == rm::ErrorCode::PersistenceFailed || status.code == rm::ErrorCode::IoError) {
                if (g_onlineProfileRetryAt == 0) g->toasts.Push("Could not save Rogue credits. Retrying.");
                g_onlineProfileRetryAt = now + 5;
                return;
            }
        }
        g_onlineProfileWrites.pop_front();
        g_onlineProfileRetryAt = 0;
    }
}

// The run's Ascension level for this PC's record: the host's session's, the guest's from the host's lobby.
int OnlineRecordAscension(const OnlineExperimentalStartup& startup) {
    if (!startup.host) return online_sessions::HostLobbyAscension();
    const auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
    const auto* run = session ? session->controller() : nullptr;
    return run ? run->RunAscension() : 0;
}

// Ascension's Cursed start online (2026-12-28, "Online: the next batch"): the curse the host's run drew for this PC's player
// (the curse card's Ascension one, OnlineSeatCurses: the host's from its own run, the guest's from the host's crates message)
// kept in this PC's profile as solo's run keeps its own, so a run left or lost before an arena is cleared gives it again in
// the next one, solo or online (the lobby's selection carries it: OnlineSeatContext::kept_curse). Only at a new run's first
// arena, before its record (RecordOnlineEarnings lets it go at a cleared arena); once a run. A START AT run keeps nothing.
std::uint64_t g_onlineCurseKeptRun = 0;    // the run settled: kept, or nothing to keep (asked once, not each frame of arena 1)
std::uint64_t g_onlineCurseFailedRun = 0;  // a save that failed: tried again every 5 s, said once
double g_onlineCurseRetryAt = 0;

void KeepOnlineAscensionCurse(const OnlineExperimentalStartup& startup) {
    if (!g || !g->run || !g->content || !startup.firstEpoch || g_onlineCurseKeptRun == startup.firstEpoch || startup.startAt > 1 ||
        startup.continuedArena > 0 || startup.checkpointArena > 0 || startup.settlementQueued || !startup.daily.empty() ||
        g->onlineWave.arenaNumber != 1) return;
    const int level = OnlineRecordAscension(startup);
    if (level <= 0 || !rm::ResolveAscension(g->content->economy().ascension, level).cursed_start) {
        g_onlineCurseKeptRun = startup.firstEpoch;  // no Cursed start at this level
        return;
    }
    std::array<std::uint32_t, 2> seats{};
    if (!OnlineSeatCurses(seats)) return;
    const cursecard::Wire wire = cursecard::Unpack(seats[startup.host ? 0u : 1u]);
    const auto& curses = g->content->stops().curses;
    if (!cursecard::Valid(wire)) return;
    if (wire.ascension == 0 || wire.ascension > curses.size()) {
        g_onlineCurseKeptRun = startup.firstEpoch;  // the host's run drew this player none (no curse it could give)
        return;
    }
    const double now = Now();
    if (g_onlineCurseFailedRun == startup.firstEpoch && now < g_onlineCurseRetryAt) return;
    const std::string& curse = curses[wire.ascension - 1u];
    if (const rm::Status kept = g->run->KeepOnlineCurse(curse); kept.ok()) {
        g_onlineCurseKeptRun = startup.firstEpoch;
        RM_LOGI("online ascension: %s: this player's Cursed start curse %s (A%d) is kept until an arena is cleared: leave or die before "
                "that and the next run, solo or online, has it again", startup.host ? "host" : "guest", curse.c_str(), level);
    } else {
        if (g_onlineCurseFailedRun != startup.firstEpoch)
            RM_LOGW("online ascension: %s: this player's Cursed start curse %s could not be kept (trying again every 5 s): %s",
                    startup.host ? "host" : "guest", curse.c_str(), kept.message.c_str());
        g_onlineCurseFailedRun = startup.firstEpoch;
        g_onlineCurseRetryAt = now + 5.0;
    }
}

// A "?" stop passed with no fight (2026-12-21): the core's run counts it as its layer's arena (ChooseStop), so this PC's
// record keeps its place, or the next arena's earnings were refused as out of order (the Credits of every arena after a
// stop lost, a whole run never banked as complete). Each PC records it as the stop settles there (ApplyLocalStop), after
// the arena before it (queued at its clear) and before the next map's save.
void RecordOnlineStopArena(std::uint64_t run, int arena) {
    if (!g_onlineStageStartup || !g || !g->run) return;
    auto& startup = *g_onlineStageStartup;
    if (!startup.bridge || !startup.firstEpoch || startup.firstEpoch != run || startup.settlementQueued || arena < 1) return;
    const char* who = startup.host ? "host" : "guest";
    if (startup.startAt > 1) {
        RM_LOGI("start at: %s: the stop at arena %d is not recorded (a START AT run posts nothing)", who, arena);
        return;
    }
    OnlineProfileWrite write{startup.firstEpoch, startup.bridge->LocalCharacter(), arena, rm::OnlineArenaEarnings::Stop(), false};
    write.daily = startup.daily;
    write.ascension = OnlineRecordAscension(startup);
    write.unranked = OnlineRunUnranked();
    RM_LOGI("online stop: %s: arena %d is the stop's (no fight), kept in this PC's record of the run so the next arena's earnings follow it",
            who, arena);
    g_onlineProfileWrites.push_back(std::move(write));
    ServiceOnlineProfileWrites(Now());
}

// Every achievement online (2026-12-28, desk next-things-for-online's A): this player's part of the run's end's feats, kept for
// the online run `run` (its first epoch) across its maps: their heals (OnlineHeal) and their build at the host's last clear (All
// of It, Old Reliable). RANDOM's draw is the startup's (randomPick).
struct OnlineOwnFeats {
    std::uint64_t run = 0;
    int heals = 0;
    bool statsFull = false;
    int topLevel = 0;
};
OnlineOwnFeats g_onlineOwnFeats;

OnlineOwnFeats& OnlineOwnFeatsOf(std::uint64_t run) {
    if (g_onlineOwnFeats.run != run) g_onlineOwnFeats = OnlineOwnFeats{run};
    return g_onlineOwnFeats;
}

// This PC's player healed in the online run (OnlineHeal; Iron Will, Field Medic).
void CountOnlineOwnHeal() {
    if (!g_onlineStageStartup || !g_onlineStageStartup->firstEpoch) return;
    ++OnlineOwnFeatsOf(g_onlineStageStartup->firstEpoch).heals;
}

// The arena's feats on this PC (every achievement online): the chain and the par time the team's, the blast, the boss's hits and
// the build this player's (its seat in the host's clear), and this PC's own player's health now, at the clear.
rm::OnlineArenaFeats OnlineArenaFeatsOf(OnlineExperimentalStartup& startup, int bestChain, bool halfPar, const netprobe::ArenaSeatKills& own,
                                        std::string_view side) {
    rm::OnlineArenaFeats f;
    f.best_chain = bestChain;
    f.half_par = halfPar;
    f.best_blast = own.bestBlast;
    f.boss_knife = own.bossKnife;
    f.boss_other = own.bossOther;
    if (const auto hp = engine::ReadHp(engine::LocalPlayer()); hp && hp->max > 0)
        f.health_left = std::clamp(static_cast<double>(hp->hp) / hp->max, 0.0, 1.0);
    auto& run = OnlineOwnFeatsOf(startup.firstEpoch);
    run.statsFull = own.statsFull;
    run.topLevel = own.topLevel;
    RM_LOGI("online feats: %.*s: arena %d: best chain %d, best blast %d, boss hit by %s, %s, health %.0f%% at the clear; build stats %s, "
            "uncapped gun level %d", static_cast<int>(side.size()), side.data(), g->onlineWave.arenaNumber, f.best_chain, f.best_blast,
            f.boss_knife && f.boss_other ? "the knife and more" : f.boss_knife ? "the knife alone" : f.boss_other ? "no knife" : "nothing",
            f.half_par ? "half the par time" : "over half the par time", f.health_left * 100.0, run.statsFull ? "full" : "not full",
            run.topLevel);
    return f;
}

// A "?" stop taken in the online run `run` (every achievement online, 2026-12-28): CAREER's Wanderer in this player's own
// profile, as solo's choice counts it (a START AT run counts nothing).
struct SquadStage {
    int arena, map;
    bool wipe, stop;
    netprobe::TeamRound totals;
};
struct SquadHistory {
    std::uint64_t run = 0;
    int seat = 0, players = 0;
    std::vector<SquadStage> stages;
    void Keep() const {
        if (stages.empty()) return;
        nlohmann::json saved = nlohmann::json::array();
        for (const auto& s : stages) {
            nlohmann::json rows = nlohmann::json::array();
            for (const auto& v : s.totals.people)
                rows.push_back({v.damage,v.naira,v.bonus,v.kills,v.assists,v.rescues,v.downs,v.missions});
            saved.push_back({s.arena,s.map,s.wipe,s.stop,s.totals.harder,rows});
        }
        WriteSeasonLines(ShopFile(L"group_history.txt"),{std::to_string(run),std::to_string(players),std::to_string(seat),saved.dump()});
    }
    void Read(std::uint64_t id,int size,int own,int arena,bool won) {
        run = id; players = size; seat = own; stages.clear();
        const auto lines = ReadShopLines(ShopFile(L"group_history.txt"));
        if (lines.size()!=4 || lines[0]!=std::to_string(id) || lines[1]!=std::to_string(size) ||
            lines[2]!=std::to_string(own) || lines[3].size()>2000000) return;
        try {
            const auto saved=nlohmann::json::parse(lines[3]);
            if (!saved.is_array()) return;
            for (const auto& s : saved) {
                SquadStage stage{s.at(0).get<int>(),s.at(1).get<int>(),s.at(2).get<bool>(),s.at(3).get<bool>(),{}};
                if (stage.arena>arena || (stage.arena==arena && !won)) break;
                stage.totals.harder=s.at(4).get<bool>();
                for (int i=0;i<size;++i) {
                    const auto& v=s.at(5).at(i);
                    stage.totals.people[i]={v.at(0).get<std::uint32_t>(),v.at(1).get<std::uint32_t>(),v.at(2).get<std::uint32_t>(),
                        v.at(3).get<std::uint16_t>(),v.at(4).get<std::uint16_t>(),v.at(5).get<std::uint16_t>(),
                        v.at(6).get<std::uint16_t>(),v.at(7).get<std::uint16_t>()};
                }
                stages.push_back(stage);
            }
        } catch (const std::exception&) { stages.clear(); }
    }
    void Note(std::uint64_t id, int own, int size, int arena, int map, bool wipe, const netprobe::TeamRound& totals) {
        if (id != run) { run = id; stages.clear(); }
        seat = own;
        players = size;
        if (!stages.empty() && stages.back().arena == arena) return;
        stages.push_back({arena, map, wipe, false, totals});
        Keep();
    }
} g_squadHistory;

void CountOnlineStopTaken(std::uint64_t run, int arena) {
    if (!g_onlineStageStartup || !g || !g->run || !run || g_onlineStageStartup->firstEpoch != run || g_onlineStageStartup->startAt > 1)
        return;
    if (g_squadHistory.run == run && !g_squadHistory.stages.empty() && g_squadHistory.stages.back().arena <= arena)
        { g_squadHistory.stages.back().stop = true; g_squadHistory.Keep(); }
    g->run->CountOnlineStop(run, arena);
    RM_LOGI("online feats: a stop taken counts for Wanderer (%lld stops in this profile)",
            static_cast<long long>(g->run->profile().achievements.counters.count("stops") ? g->run->profile().achievements.counters.at("stops") : 0));
}

// An arena's earnings' kinds of kill for this player (2026-12-21, the workshop's L): CAREER's headshots, melee and blast kills
// and the run's end's Flawless and handgun feats, none above the arena's kills.
void OnlineAwardKinds(rm::OnlineArenaEarnings& award, const netprobe::ArenaSeatKills& own, int kills) {
    const auto most = [&](std::uint16_t n) { return std::min<int>(n, std::max(0, kills)); };
    award.kinds = true;
    award.own_headshots = most(own.headshots);
    award.own_melee = most(own.melee);
    award.own_explosive = most(own.explosive);
    award.own_handgun = most(own.handgun);
    award.own_other = own.other;
    award.own_hit = own.hit;
}

void CheckpointOnlineArena(OnlineExperimentalStartup& startup, const netprobe::ArenaExchangeStatus& exchange) {
    const int arena = g->onlineWave.arenaNumber;
    if (!startup.bridge || !startup.firstEpoch || startup.settlementQueued || arena <= startup.checkpointArena ||
        startup.generation != g->matchGeneration) return;
    std::optional<rm::OnlineArenaEarnings> award;
    std::optional<rm::OnlineArenaFeats> feats;  // a clear's (every achievement online, 2026-12-28)
    if (startup.host && g_onlineStageCombat.playerDied && g_onlineStageCombat.wipe) {
        // The local core verified this wipe even if the final Steam send failed.
        const auto& wipe = *g_onlineStageCombat.wipe;
        award = rm::OnlineArenaEarnings{online_startup::AwardTarget(startup.budget, wipe.kills), static_cast<int>(wipe.kills), wipe.credits, {}, false};
        award->seconds = wipe.seconds;  // the boards' unfinished arena (L)
    } else if (startup.host && g_onlineStageCombat.cleared) {
        const auto* session = startup.bridge->Session();
        // The arena finished, not the run's last result (a "?" stop settled after it has its own; 2026-12-09).
        if (const auto* finished = session ? session->FinishedArenaResult() : nullptr; finished && finished->arena == arena) {
            const auto& result = *finished;
            award = rm::OnlineArenaEarnings{online_startup::AwardTarget(startup.budget, static_cast<std::uint64_t>(std::max(0, result.kills))),
                                            result.kills, result.credits_accrued,
                                            result.rating, result.no_damage};
            award->cut = result.cut;  // END THIS ARENA online (2026-12-09)
            award->score = result.score;  // the arena's points (a co-op daily's score is their sum)
            // The arena's row on the boards (L), in whole seconds as the clear sends it: the guest's record has the same.
            award->seconds = static_cast<double>(static_cast<std::uint32_t>(std::max(0.0, result.time_seconds)));
            award->hits = result.hits;
            if (result.boss && !result.cut) {
                award->boss = host::OnlineStageKey();  // real bosses online (2026-12-09): its own boss beaten
                award->nightmare = !result.nightmare.empty();  // ... as a Nightmare (NIGHTMARE online, 2026-12-23)
                // GIANT SLAYERS (Project Bingo online, 2026-12-25): El Gigante beaten with both players having climbed him.
                award->both_climbed = OnlineBingoGiantKey(award->boss) && OnlineGiantBothClimbed();
            }
            // Achievements (rm/achievements.h): S+ and this player's own kills (the host's seat 0).
            award->plus = result.plus;
            if (const auto* run = session->controller()) {
                const auto& arenas = run->state().arenas;
                for (auto it = arenas.rbegin(); it != arenas.rend(); ++it) {
                    if (it->arena != result.arena) continue;
                    award->own_kills = it->seat_kills[0];
                    // This player's kills by kind and whether they were hit (the workshop's L), as the clear sends them.
                    netprobe::ArenaSeatKills own = g_onlineStageCombat.seatKills[0];
                    own.hit = it->seat_damage_taken[0] > 0.0;
                    OnlineAwardKinds(*award, own, result.kills);
                    break;
                }
            }
            // Every achievement online (2026-12-28): the clear's feats as the host's clear sends them, its own seat's.
            if (!result.cut) {
                auto* hostSession = startup.bridge->Session();
                netprobe::ArenaSeatKills mine = g_onlineStageCombat.seatKills[0];
                const auto build = hostSession ? hostSession->SeatBuildFeats(0) : rm::RunController::BuildFeatFacts{};
                mine.statsFull = build.stats_full;
                mine.topLevel = static_cast<std::uint8_t>(std::clamp(build.top_level, 0, 255));
                const auto* run = hostSession ? hostSession->controller() : nullptr;
                feats = OnlineArenaFeatsOf(startup, result.best_chain, run && run->ArenaHalfPar(result.time_seconds), mine, "host");
            }
        }
    } else if (!startup.host) {
        award = startup.bridge->GuestEarnings(exchange);
        if (award && award->rating && !award->cut) {
            award->boss = OnlineGuestBossBeaten();  // real bosses online (2026-12-09)
            // ... as a Nightmare, the host's heartbeat said (NIGHTMARE online, 2026-12-23).
            award->nightmare = award->boss >= 0 && OnlineGuestNightmareFought(award->boss);
        }
        // The arena's row on the boards (L): its time and the team's hits as the host's clear or wipe says them.
        if (award && exchange.snapshot.result) {
            award->seconds = exchange.snapshot.result->seconds;
            if (exchange.snapshot.result->detail) award->hits = exchange.snapshot.result->detail->hits;
            // GIANT SLAYERS (Project Bingo online, 2026-12-25): both seats climbed El Gigante, as the host's clear says it.
            if (const auto& detail = exchange.snapshot.result->detail; detail && award->boss >= 0 && OnlineBingoGiantKey(award->boss))
                award->both_climbed = detail->seats[0].climbed && detail->seats[1].climbed;
        } else if (award && exchange.snapshot.wipe) {
            award->seconds = exchange.snapshot.wipe->seconds;
        }
        // Achievements: S+ from the host's clear, and this player's own kills (seat 1) from the host's last HUD block of this
        // arena (the clear's snapshot has none; none seen: unknown, the team's count stands in).
        if (award && exchange.snapshot.result) {
            award->plus = exchange.snapshot.result->score && exchange.snapshot.result->score->plus;
            if (exchange.snapshot.result->score) award->score = exchange.snapshot.result->score->score;  // the host's clear's points
            if (exchange.snapshot.hud) award->own_kills = static_cast<int>(exchange.snapshot.hud->seats[1].creditedKills);
            else if (startup.guestOwnKills >= 0 && startup.guestOwnKillsEpoch == exchange.snapshot.epoch)
                award->own_kills = startup.guestOwnKills;
            // This player's kills by kind and whether they were hit (the workshop's L): the host's clear's seat 1.
            if (const auto& detail = exchange.snapshot.result->detail) {
                OnlineAwardKinds(*award, detail->seats[1], static_cast<int>(exchange.snapshot.result->kills));
                // Every achievement online (2026-12-28): the clear's feats, the team's and this player's seat.
                if (award->rating && !award->cut) feats = OnlineArenaFeatsOf(startup, detail->bestChain, detail->halfPar, detail->seats[1], "guest");
            }
        }
    }
    if (!award) return;
    if (startup.groupPlayers > 2 && startup.groupPlayers <= 4 && startup.ownRunSeat >= 0 && startup.ownRunSeat < startup.groupPlayers) {
        const auto report = startup.host ? g_onlineStageCombat.report :
            exchange.snapshot.epoch == startup.epoch && exchange.snapshot.players == startup.groupPlayers ? exchange.snapshot.team : nullptr;
        if (report) {
            award->own_kills = report->people[startup.ownRunSeat].kills;
            g_squadHistory.Note(startup.firstEpoch, startup.ownRunSeat, startup.groupPlayers, arena, host::OnlineStageKey(),
                                startup.host ? g_onlineStageCombat.playerDied : exchange.snapshot.wipe.has_value(), *report);
        }
    }
    award->stage = host::OnlineStageKey();  // the map it was played on (the boards' row, L)
    // MISSIONARIES (Project Bingo; the "Los Iluminados on every map" workshop, 2026-12-25): Los Iluminados' arena, its Zealots
    // made as the mod's own on this PC. Counted only for a clear (AchievementOnlineArena).
    award->cult = OnlineCultFought();
    // A "?" stop's Credits (2026-12-20): with the arena after it, a fight's prize only if that arena was cleared.
    if (const auto stopCredits = std::exchange(g_onlineStopCredits, {});
        stopCredits.run == startup.firstEpoch && (stopCredits.now > 0 || stopCredits.onClear > 0)) {
        award->stop_credits = stopCredits.now + (award->rating && !award->cut ? stopCredits.onClear : 0);
        RM_LOGI("online stop: %s: arena %d banks %lld Credits from the stop before it (%lld at the stop, its fight's %lld %s)",
                startup.host ? "host" : "guest", arena, static_cast<long long>(award->stop_credits), static_cast<long long>(stopCredits.now),
                static_cast<long long>(stopCredits.onClear), award->rating && !award->cut ? "paid" : "not won");
    }
    if (startup.startAt > 1) {
        // START AT (test builds, the Online: Next Moves workshop's B1, 2026-12-11: "... and posts nothing"): no earnings, so no
        // Credits, maps, unlocks or achievements, on either PC.
        RM_LOGI("start at: %s: arena %d's earnings are not recorded (%d kills, %lld Credits, %s): a START AT run posts nothing",
                startup.host ? "host" : "guest", arena, award->kills, static_cast<long long>(award->credits),
                award->rating ? "cleared" : "a wipe");
        startup.checkpointArena = arena;
    } else {
        OnlineProfileWrite write{startup.firstEpoch, startup.bridge->LocalCharacter(), arena, award, false};
        write.feats = feats;
        write.replay = arena == startup.continuedArena;
        write.map = host::OnlineStageKey();
        write.daily = startup.daily;
        // Ascension: the run's level, the host's (its session's run; the guest reads it from the host's lobby).
        write.ascension = OnlineRecordAscension(startup);
        write.unranked = OnlineRunUnranked();
        if (write.unranked) RM_LOGI("online unranked: arena %d recorded as an UNRANKED run's (%s): its record stays off the boards", arena,
                                    startup.host ? "the host's pick" : "the host's lobby");
        g_onlineProfileWrites.push_back(std::move(write));
        startup.checkpointArena = arena;
        ServiceOnlineProfileWrites(Now());
    }
    // A clear always has a rating. Only the core's two-seat failure or its
    // verified, owner-bound wire receipt can generate an unrated award.
    if (!award->rating) {
        if (!startup.confirmedWipe) voiceout::Say(rm::voices::Moment::Over);  // the announcer: the team wiped, on both PCs
        startup.confirmedWipe = true;
        if (autopilot::BeginOnlineMatchReturn(startup.host, true))
            RM_LOGI("online return: verified team wipe, awaiting native defeat sequence");
    }
}

constexpr char kOnlineStoppedByHost[] = "Stopped by host.";  // the developer window's stop

// When this player last had RE5's pause menu open, and the last stop's reason: whether an ended arena was left by choice.
double g_onlinePauseSeenAt = -1.0e9;
std::string g_onlineStopReason;

bool OnlineLeftByChoice(double now) {
    return OnlineRunCardLeaving() != nullptr || g_onlineStopReason == kOnlineStoppedByHost || now - g_onlinePauseSeenAt < 4.0;
}

void SettleOnlineProfile() {
    if (!g_onlineStageStartup) return;
    auto& startup = *g_onlineStageStartup;
    CheckpointOnlineArena(startup, netprobe::GetArenaExchangeStatus());
    if (startup.checkpointArena == 0) startup.EndDailyTry(OnlineLeftByChoice(Now()));
    if (startup.checkpointArena == 0 || startup.settlementQueued) return;
    if (startup.startAt > 1) {
        // START AT: nothing recorded, so nothing to bank or keep (a saved online run from before stays saved).
        startup.settlementQueued = true;
        RM_LOGI("start at: %s: the run ends at arena %d; nothing banked or kept (a START AT run posts nothing)",
                startup.host ? "host" : "guest", startup.checkpointArena);
        return;
    }
    const bool complete = startup.checkpointArena == g->onlineWave.arenaNumber &&
                          g_onlineStageResults && g_onlineStageResults->finished();
    // However the match ended on the results: the won arena's save if it still waits (online_run_card.inc).
    if (!complete) OnlineRunCardSaveAtStop("the match ended");
    // M11b B9 (2026-11-30, the user: "a way to continue playing the same run together after someone dropped"): a run that
    // stopped before its end, with where it goes on from recorded at a map travel, is kept for CONTINUE ONLINE RUN instead
    // of banked (ABANDON there banks it); a finished run or a team wipe is banked as before.
    if (!complete && !startup.confirmedWipe && startup.continuationQueued) {
        startup.settlementQueued = true;
        RM_LOGI("online resume: the run stopped before its end; kept for CONTINUE ONLINE RUN, not banked");
        // N5 "press" (2026-12-10): back in ONLINE CO-OP the host's game hosts the run again and the partner's looks for it,
        // unless both chose SAVE AND LEAVE (online_rejoin.inc).
        const bool leaving = OnlineRunCardLeaving() != nullptr || g_onlineStuckLeft.Here(g->matchGeneration);
        NoteOnlineRunKept(startup.host, startup.firstEpoch, leaving);
        g->toasts.Push(leaving ? "Run saved: CONTINUE ONLINE RUN in ONLINE CO-OP picks it up with your partner."
                       : startup.host ? "Run saved: back in ONLINE CO-OP your game hosts it again for your partner."
                                      : "Run saved: back in ONLINE CO-OP your game looks for your host to rejoin.");
        return;
    }
    OnlineProfileWrite bank{startup.firstEpoch, {}, 0, {}, complete};
    // What this PC knows of the run's end (2026-12-21, the workshop's L): its length (the host's run end's, else the run length
    // the lobby published), and at a win each player's part as the host's run end says it.
    rm::OnlineRunFacts facts;
    int arenas = -1;
    if (const auto end = g_onlineStageUiHost.ViewModel().FinishedRun()) {
        const int seat = startup.host ? 0 : 1;
        arenas = (end->flags & online_screens::kEndEndless) ? 0 : end->arenaCount;
        facts.arena_count = end->arenaCount;  // the record's (13 with the finale; an endless run's so far)
        facts.bought = ((end->bought >> seat) & 1u) != 0;
        facts.curses = end->curses[static_cast<std::size_t>(seat)];
        facts.naira_left = end->PurseOf(seat).left;
    } else if (const auto published = startup.host ? std::optional<int>(online_sessions::HostRunArenas()) : online_sessions::HostLobbyRunArenas()) {
        arenas = *published;
    }
    facts.length = arenas >= 0 ? OnlineLengthIdOf(arenas) : std::string();
    {  // Every achievement online (2026-12-28): this player's heals in the run and RANDOM's draw; its build at the last clear, as
       // the host's clear said it (at any run's end, a wipe's too, as solo's RunFeats).
        const auto& own = OnlineOwnFeatsOf(startup.firstEpoch);
        facts.stats_full = own.statsFull;
        facts.top_level = own.topLevel;
        facts.heals = startup.continuedArena > 0 ? std::max(own.heals, 1) : own.heals;  // a saved run's: at least one, as solo's
        facts.random = startup.randomPick;
    }
    bank.facts = facts;
    bank.host = startup.host;
    bank.skin = OnlineLocalSkin();  // the bridge's pick, else the menu's (the boards refuse a record with no outfit)
    if (auto* session = startup.host && startup.bridge ? startup.bridge->Session() : nullptr) bank.perks = session->SeatPerks(0);
    bank.players = startup.groupPlayers;
    bank.seat = startup.ownRunSeat;
    bank.developer = g_onlineDeveloperRun == startup.firstEpoch;
    RM_LOGI("online run end: %s: banking the run (%s, length %s, %s, %d curse(s), %lld Naira left, %d heal(s)%s%s, uncapped gun level %d%s)",
            startup.host ? "host" : "guest", complete ? "complete" : startup.confirmedWipe ? "a team wipe" : "stopped",
            facts.length.empty() ? "unknown" : facts.length.c_str(), facts.bought ? "bought in a shop" : "bought nothing", facts.curses,
            static_cast<long long>(facts.naira_left), facts.heals, facts.random ? ", RANDOM's draw" : "", facts.stats_full ? ", stats full" : "",
            facts.top_level, bank.developer ? ", developer settings on" : "");
    g_onlineProfileWrites.push_back(std::move(bank));
    startup.settlementQueued = true;
    ServiceOnlineProfileWrites(Now());
}

// The run's end as solo's (2026-12-21, desk online-screens-as-solo-s-stage-clear-run, the "Online: the same run as solo"
// workshop's V; online it was RUN COMPLETE and a toast): once the host's run's summary is in the finished view and this PC has
// banked the run (a START AT run banks nothing: no Credits), runend::Build's screen in place of RUN COMPLETE: the host's rank,
// every arena's letter and the run's totals, with this PC's own Credits, unlocks, achievements and record. Since 2026-12-21
// (the workshop's L) its place on the CO-OP board as solo's (LandingFor, kept current while it shows) and the BOUNTY it paid.
// While it shows, this PC's own record may go out in the match (OnlineRunEndSends).
bool OnlineRunEndShowing() { return g_onlineStageStartup && g_onlineStageUiHost.ViewModel().ShowsRunEnd(); }

void ServiceOnlineRunEnd() {
    if (!g_onlineStageStartup || !g || !g->run || !g->content) return;
    auto& startup = *g_onlineStageStartup;
    auto& model = g_onlineStageUiHost.ViewModel();
    if (model.ShowsRunEnd()) {
        // Its board's place as it comes (sent, posted, landed) and what the run paid.
        static double nextLook = 0.0;
        const double now = Now();
        if (now < nextLook || !g_onlineBanked || g_onlineBanked->firstEpoch != startup.firstEpoch) return;
        nextLook = now + 0.5;
        AskOnlineLandingAgain(g_onlineBanked->summary.run_id, now);  // its row once the partner's record is there (L1 "pair")
        const auto landing = LandingFor(g_onlineBanked->summary);
        const bool boards = g_season.catalogue && g_boards.loaded && !g_boards.unlocked;
        if (landing && model.UpdateRunEndBoards(*landing, boards ? SeasonPayLine(g_onlineBanked->summary.run_id) : std::string()))
            g_onlineStageUiHost.RequestRefresh();
        return;
    }
    const auto run = model.FinishedRun();
    if (!run) return;
    const bool startAt = startup.startAt > 1;
    const rm::RunSummary* bank = g_onlineBanked && g_onlineBanked->firstEpoch == startup.firstEpoch ? &g_onlineBanked->summary : nullptr;
    if (!bank && !startAt) return;  // its banking first (ServiceOnlineProfileWrites)
    std::vector<std::string> names;
    const rm::RunSummary s = online_screens::WithBank(online_screens::SummaryOf(*run, *g->content, &names, startup.host ? 0 : 1), bank);
    const std::string dailyNext = s.daily_date.empty() ? std::string()
        : dailyclock::AfterRun(s.daily_date, DailyToday(), static_cast<std::int64_t>(std::time(nullptr)));
    const auto id = static_cast<std::uint32_t>(std::hash<std::string>{}("online-end/" + std::to_string(startup.firstEpoch)));
    nativemenu::RunEnd end = online_stage_ui::Model::RunEndOf(s, names, *g->content, g->run->profile().credits.balance(), dailyNext, id);
    if (!s.daily_date.empty()) {
        // DAILY FOR TWO in a mod's outfit (qp-credit): the mod and its makers beside the daily's chip. The online summary
        // carries no skin: this PC's seat of that day.
        const auto seat = online_daily::SeatOf(g->run->Daily(s.daily_date), startup.firstDailySeat);
        if (const auto mod = seat ? DailyModOf(seat->character, seat->skin) : std::nullopt) {
            const auto at = std::find_if(end.badges.begin(), end.badges.end(), [](const auto& c) { return c.title.rfind("DAILY RUN", 0) == 0; });
            end.badges.insert(at == end.badges.end() ? at : at + 1,
                              nativemenu::RunEnd::Chip{"MOD   " + Upper(mod->name), mod->author.empty() ? std::string("The day's outfit.") : "Made by " + mod->author + ".",
                                                       "star", 0xFFF08A24u});
        }
    }
    AddRunEndUnlocks(end, s, *g->run);  // what the run opened on this PC (solo's chips)
    if (const auto* got = g->run->OnlineRunAchievements(startup.firstEpoch))
        AddAchievementChips(end, *g->run, *got);  // what it earned here (achievements_drive.inc)
    end.creditGoal = CreditGoalLine(*g->run, &end.creditGoalShare);
    // Where it lands on the CO-OP board, else the boards' chip; the name in its look and the BOUNTY it paid (L), as solo's.
    if (bank) {
        if (auto landing = LandingFor(*bank)) end.landing = std::move(*landing);
        else end.badges.push_back(BoardsChip(s));
        if (g_season.catalogue && g_boards.loaded && !g_boards.unlocked) {
            end.name = Plain(g_boards.who.name);
            end.look = g_season.shown;
            end.bounty = SeasonPayLine(s.run_id);
            end.goal = SeasonGoalLine(&end.goalShare);
        }
    }
    const std::size_t opened = end.unlocks.size();
    const std::string rank = end.rank.empty() ? std::string("none") : end.rank;
    if (!model.SetRunEnd(std::move(end), runend::Title(s))) return;
    g_onlineStageUiHost.RequestRefresh();
    RM_LOGI("online run end: %s: %s, %d of %d arenas, rank %s on %lld points (par sum from the host's results), %lld Credits banked "
            "here, %zu unlocks and achievements%s",
            startup.host ? "host" : "guest", runend::Title(s).c_str(), s.arenas_cleared, s.arena_count, rank.c_str(),
            static_cast<long long>(s.run_score), static_cast<long long>(s.credits_banked), opened,
            startAt ? " (START AT: nothing banked)" : "");
}

// M11b A6 (2026-11-29): a stopped online arena (the partner gone, an exchange that failed) ends the native match after a
// short notice and takes this player back to ONLINE CO-OP, the run banked already (SettleOnlineProfile). RE5's own
// Mercenaries had carried on with its own enemies and the player was left in it (the PC's 0.3.2m test, 10:55: "native
// spawns allowed", then minutes in the match). A team wipe keeps its own way back (the native defeat, CheckpointOnlineArena).
// The return's steps and times are safety_nets.h's (OnlineStopReturns, StepOnlineStopReturn; 2026-12-09).
std::optional<safetynets::OnlineStopReturn> g_onlineStopReturn;

void ServiceOnlineStopReturn(double now) {
    if (!g_onlineStopReturn) return;
    auto& r = *g_onlineStopReturn;
    const safetynets::OnlineReturnStep step = safetynets::StepOnlineStopReturn(r, g->matchGeneration, g->match.inMatch, now);
    if (step == safetynets::OnlineReturnStep::Cancel) {
        g_onlineStopReturn.reset();
        return;
    }
    if (step == safetynets::OnlineReturnStep::Wait) return;
    const bool menus = autopilot::BeginOnlineMatchReturn(r.host);
    SetMercTimerFloor(-1.0f);
    RequestMercMatchEnd();
    RM_LOGI("online return: the stopped arena's match end requested (%s)", menus ? "back to ONLINE CO-OP" : "the menu's navigation unavailable");
}

void StopOnlineStage(const char* reason) {
    auto& wave = g->onlineWave;
    if (g_onlineStageStartup && g_onlineStageStartup->groupPlayers > 2 && wave.ownsMatch) {
        auto& info = g_groupRecovery;
        info.run = g_onlineStageStartup->firstEpoch;
        info.cause = reason && *reason ? reason : "Group connection ended.";
        info.ballots.clear();
        if (auto* session = g_onlineStageStartup->bridge ? g_onlineStageStartup->bridge->Session() : nullptr;
            session && session->phase() == rm::Phase::RouteSelection)
            for (int i=0; i<session->Seats(); ++i) {
                const auto pick = session->RouteVoteForSeat(i);
                info.ballots += "P" + std::to_string(i+1) + (pick ? " #" + std::to_string(*pick+1) : " abstained") + "  ";
            }
    }
    g_onlineStopReason = reason ? reason : "";
    g_onlineNextExtras.reset();  // the run's next arena's new enemies (desk new-enemies-online): never the next run's
    const bool owned = wave.ownsMatch;
    // A stop on the way is the match's this player is in now: with the old one's number the stage's clean-up would take the
    // way back with it, and the player stayed alone in a plain Duo match.
    const bool onTheWay = g_onlineMapRematch || g_onlineReload;
    g_onlineStopOnTrip = static_cast<bool>(g_onlineMapRematch);
    if (onTheWay && g->match.inMatch) wave.generation = g->matchGeneration;
    if (g_onlineStageStartup && !g_onlineStageStartup->host)
        CheckpointOnlineArena(*g_onlineStageStartup, netprobe::GetArenaExchangeStatus());
    g_onlineChests.Clear(true);
    // Bonus Time's card ends with the match: neither paid nor missed.
    if (auto* session = g_onlineStageStartup && g_onlineStageStartup->bridge ? g_onlineStageStartup->bridge->Session() : nullptr)
        session->WithSeatRun(0, [&](rm::RunController& run) { run.EndBonusCards(Now(), reason ? reason : "the online stage stopped"); });
    g_onlineBonus.Clear(true);
    ClearOnlineSupply(true);
    if (g_onlineMapRematch) {
        // Outside a match with RE5's lobby still to leave (its error box, or before the start), back to ONLINE CO-OP, where a
        // kept run's rejoin starts by itself (2026-12-23, lobby 109775244189015183: the guest's stop left RE5's error box to
        // RE5, which went to the title screen, and its rejoin never started).
        autopilot::EndOnlineRematch(!g->match.inMatch);
        ClearMercMatchEnd();
        g_onlineMapRematch.reset();
        host::CancelEarlyOnlineGate();
        host::ResetRogueOnlineHostMatch();
        if (!g->match.inMatch) g->onlineMenuMode = 0;
    }
    const bool back = std::exchange(g_onlineReloadBack.generation, -1) == g->matchGeneration &&
                      !(g_onlineStageStartup && g_onlineStageStartup->bridge);
    if (g_onlineReload || back) {
        const bool hosted = g_onlineReload ? g_onlineReload->host : g_onlineReloadBack.host;
        const std::uint64_t run = g_onlineReload ? g_onlineReload->id : g_onlineReloadBack.id;
        g_onlineReloadStop = {g->matchGeneration, run != 0};
        if (g_onlineReload) {
            SetOnlineReload(std::nullopt);
            autopilot::EndOnlineRematch();
            ClearMercMatchEnd();
        }
        host::CancelEarlyOnlineGate();
        host::ResetRogueOnlineHostMatch();
        if (!g->match.inMatch) g->onlineMenuMode = 0;
        // Its start went as the load was armed, so the run's save is all there is to say.
        if (run) {
            const bool leaving = g_onlineStuckLeft.Here(g->matchGeneration);
            NoteOnlineRunKept(hosted, run, leaving);
            g->toasts.Push("Run saved: CONTINUE ONLINE RUN in ONLINE CO-OP picks it up with your partner.");
        }
    }
    g_onlineStartupHoldDeadline = 0;
    g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
    if (g_onlineStageStartup) {
        if (g_onlineStageCombat.started && !g_onlineStageCombat.cleared)
            g_onlineStageCombat.Stop(*g_onlineStageStartup, reason);
        else if (!g_onlineStageCombat.cleared)
            g_onlineStageStartup->AnnounceAbort(reason);
    }
    OnlineRunCardSaveAtStop(reason);  // a won arena's save still waiting for the partner's (online_run_card.inc)
    SettleOnlineProfile();
    if (safetynets::OnlineStopReturns(owned, g->match.inMatch, g_onlineStopReturn.has_value(),
                                      g_onlineStageStartup && g_onlineStageStartup->confirmedWipe, autopilot::ReturningFromOnlineMatch())) {
        g_onlineStopReturn = safetynets::OnlineStopReturn{Now() + safetynets::kOnlineStopReturnSeconds, g->matchGeneration, wave.isHost, false};
        // The run is saved or banked (SettleOnlineProfile); this player leaves the stopped match for ONLINE CO-OP.
        RM_LOGW("%s", safetynets::RescueLine(safetynets::Net::OnlineStopped,
                                             Fmt("%s; the match ends in %.0f s and ONLINE CO-OP opens (the run saved or banked)",
                                                 reason ? reason : "stopped", safetynets::kOnlineStopReturnSeconds))
                          .c_str());
    }
    // Keep the last valid readiness until the guest receives the wipe. Withdrawing
    // it here could overtake the partial-credit receipt on the other machine.
    if (wave.exchangeArmed && !(wave.isHost && g_onlineStageStartup && g_onlineStageStartup->confirmedWipe))
        netprobe::PublishArenaReadiness(false);
    if (g_onlineStageUiHost.SuppressNormalUi()) g_onlineStageUiHost.RequestClose();
    wave.message = reason ? reason : "Online stage stopped.";
    wave.displayPhase = 3;
    wave.ownsMatch = false;
    wave.disabled = true;
    g->toasts.Push("Online Rogue stage stopped: " + wave.message);
    RM_LOGW("online stage: stopped: %s", wave.message.c_str());
}

// The online stage's start (and the bought heals it keeps) is about to go: a heal still waiting is lost, said here.
void NoteOnlineShopHealsLost(const char* when) {
    if (g_onlineStageStartup && g_onlineStageStartup->heals.ShopHeals())
        RM_LOGW("online shop heal: %u bought heal(s) never reached this player (%s)", g_onlineStageStartup->heals.ShopHeals(), when);
}

#include "online_stuck.inc"

void OnlineStageHit(const EnemyHitResult& hit, double now) {
    if (g_onlineStageStartup) g_onlineStageCombat.Hit(*g_onlineStageStartup, hit, now);
}

// Why a bought shop heal still waits on its owner's PC, told when the reason changes (at most 16 lines a match). Discord
// "+50%/+30% Health Pickup on Shop Doesn't Always Work" (2026-12-29): the logs could not show a heal held or lost.
void NoteOnlineShopHealHeld(const OnlineExperimentalStartup& startup, const char* why) {
    static int generation = -1, lines = 0;
    static std::string last;
    if (generation != g->matchGeneration) {
        generation = g->matchGeneration;
        lines = 0;
        last.clear();
    }
    if (!why || !startup.heals.ShopHeals()) {
        last.clear();
        return;
    }
    if (last == why || lines >= 16) return;
    last = why;
    ++lines;
    RM_LOGI("online shop heal: %u bought heal(s) wait: %s", startup.heals.ShopHeals(), why);
}

bool ServiceOnlineHeals(OnlineExperimentalStartup& startup, const netprobe::ArenaExchangeStatus& arena) {
    if (!startup.bridge || !startup.bridge->MatchesArena(arena) || startup.generation != g->matchGeneration ||
        (arena.snapshot.phase != netprobe::ArenaPhase::Active && arena.snapshot.phase != netprobe::ArenaPhase::Cleared)) {
        NoteOnlineShopHealHeld(startup, "no arena of this online stage is playing (a load or a map change)");
        return true;
    }
    if (!startup.heals.ObserveCombat(startup.epoch, arena.snapshot.earnedHealHp[startup.host ? 0 : 1])) return false;
    if (!startup.heals.Pending()) {
        NoteOnlineShopHealHeld(startup, nullptr);
        return true;
    }
    const auto owner = engine::LocalPlayer();
    const char* held = nullptr;
    if (!owner || owner != startup.owner) held = "this PC's player is not the character the arena began with";
    else if (g->matchGeneration != startup.generation || !g->match.inMatch || !IsOnlineMercenaries()) held = "not in the online match";
    else if (!arena.localReady || !arena.peerReady) held = "the two PCs are not both ready";
    else if (engine::HumanPlayerSlot(owner) < 0) held = "the player has no slot";
    else if (ReadOr<int>(owner + re5::off::kPlayerControl, -1) != 0) held = "the player is not under this PC's control";
    else if (ReadOr<std::uint32_t>(owner + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) held = "the player is dying or down";
    if (held) {
        NoteOnlineShopHealHeld(startup, held);
        return true;
    }
    const auto hp = engine::ReadHp(owner);
    if (!hp) {
        NoteOnlineShopHealHeld(startup, "the player's health could not be read");
        return true;
    }
    // The kills' heals seen while the owner stands at full go (OwnerHeals::LetGoCombatAtFull: now or never).
    if (const int gone = startup.heals.LetGoCombatAtFull(hp->hp, hp->max); gone > 0) {
        static int letGoGeneration = -1, letGoLines = 0, letGoTotal = 0;
        if (letGoGeneration != g->matchGeneration) {
            letGoGeneration = g->matchGeneration;
            letGoLines = letGoTotal = 0;
        }
        letGoTotal += gone;
        if (letGoLines++ < 3)
            RM_LOGI("online: %d HP of kill heals let go at full health (%d this match): a kill's heal is now or never", gone, letGoTotal);
    }
    const auto target = startup.heals.Target(hp->hp, hp->max);
    if (!target) {
        NoteOnlineShopHealHeld(startup, hp->hp <= 0 ? "the player has no health (down)"
                                        : hp->hp >= hp->max ? "the player is at full health: it lands at the first hit"
                                                            : "the player's health maximum is out of range");
        return true;
    }
    if (engine::LocalPlayer() != owner || !engine::WriteHp(owner, *target)) {
        NoteOnlineShopHealHeld(startup, "the health write did not take");
        return true;
    }
    const auto bought = startup.heals.ShopHeals();
    const int killHp = startup.heals.KillHp();
    // An uncertain readback after a successful write must never heal twice.
    startup.heals.Applied();
    const auto after = engine::ReadHp(owner);
    if (!after || after->hp != *target || after->max != hp->max) return false;
    if (bought) RM_LOGI("online: owner healed %d -> %d/%d (%u shop heal(s), %d HP of kills)", hp->hp, after->hp, after->max, bought, killHp);
    else RM_LOGI("online: owner healed %d -> %d/%d", hp->hp, after->hp, after->max);
    // G-Virus Surge's heals (the Sherry surge rework, 2026-12-27): green off the ring, as solo's (ApplyHeals).
    if (after->max > 0 && after->hp > hp->hp && SurgeHealing(owner, Now()))
        g_surgeHeals[startup.host ? 0 : 1].Add(static_cast<double>(after->hp - hp->hp) / after->max, Now());
    return true;
}

bool OnlineGuestActiveGridMatches(OnlineExperimentalStartup& startup) {
    const auto player = engine::LocalPlayer();
    const auto valid = [&] {
        const auto arena = netprobe::GetArenaExchangeStatus();
        return g && startup.bridge && !startup.host && g->match.inMatch && IsOnlineMercenaries() &&
            g->matchGeneration == startup.generation && player && player == startup.owner && engine::LocalPlayer() == player &&
            engine::HumanPlayerSlot(player) >= 0 && director::NativeSpawnsBlocked() && ReadMercTimer().recent &&
            arena.armed && !arena.localIsHost && arena.localReady && arena.peerReady && arena.hasSnapshot &&
            !arena.snapshotStale && arena.snapshot.epoch == startup.epoch &&
            arena.snapshot.phase == netprobe::ArenaPhase::Active && arena.snapshot.target == startup.budget &&
            arena.snapshot.stage == startup.stage && host::OnlineStageKey() == startup.stage &&
            netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
    };
    // N4 "repair" (2026-12-10): a bag that differs now becomes the agreed copy and is said; only an unreadable one stops.
    OnlineInventoryLocalView view;
    const bool kept = valid() && OnlineRemoteCachesDisjoint(player) && ReadOnlineInventoryLocal(player, view) &&
                      valid() && startup.bridge->KeepGuestBagAtActivation(view.cells);
    startup.ReportRepairs();
    return kept;
}

// M11b B9, CONTINUE ONLINE RUN: this player's saved grid and health (its own part of the checkpoint, SaveOnlineContinuation)
// put back before the inventories meet, as a map travel puts them back. Empty when no run goes on or its part cannot be read.
std::function<online_startup::Prepare()> OnlineContinueRestore(OnlineExperimentalStartup& startup) {
    if (!g->onlineContinue) return {};
    auto gear = std::make_shared<OnlineMapGear>();
    // Its fight kept in that arena when the run goes on from it (card E, 2026-12-22): the health and bag of then.
    const bool fight = !g->onlineContinue->fight.empty();
    try {
        const nlohmann::json own = nlohmann::json::parse(fight ? g->onlineContinue->fight : g->onlineContinue->own, nullptr, false);
        if (!own.is_object() || !own.contains("cells") || !own["cells"].is_array() || own["cells"].size() != online_inventory::kCells ||
            !own.contains("maxima") || !own["maxima"].is_array() || own["maxima"].size() != online_inventory::kCells) return {};
        for (std::size_t i = 0; i < online_inventory::kCells; ++i) {
            const auto& c = own["cells"][i];
            if (!c.is_array() || c.size() != 5) return {};
            gear->cells[i].item = c[0].get<std::uint16_t>();
            gear->cells[i].count = c[1].get<std::uint16_t>();
            gear->cells[i].levels0 = c[2].get<std::uint32_t>();
            gear->cells[i].levels1 = c[3].get<std::uint32_t>();
            gear->cells[i].equipped = c[4].get<bool>();
            gear->maxima[i] = own["maxima"][i].get<int>();
        }
        gear->hp = own.value("hp", 0);
        gear->hpMax = own.value("hp_max", 0);
        gear->fallen = own.value("fallen", false);
        gear->equipped = own.value("equipped", -1);
    } catch (const std::exception&) {
        return {};
    }
    if (gear->hp <= 0 && !gear->fallen) return {};
    static int said = -1;  // asked every tick until the arena begins: said once a match
    if (said != startup.generation) {
        said = startup.generation;
        RM_LOGI("online resume: this player's saved items go back on (%d cells%s)",
                static_cast<int>(std::count_if(gear->cells.begin(), gear->cells.end(), [](const auto& c) { return c.item != 0; })),
                fight ? (", from the fight kept, " + std::to_string(gear->hp) + " health").c_str() : "");
    }
    return [gear, &startup] { return gear->Restore(startup); };
}

// This PC's player's guns that are back at every arena (online_restock.h): the host's from its session, the guest's as its
// last view of this intermission names its seat's guns, kept for the arena: taking up the next one on the same map
// (netprobe::AdoptNextArena) clears the view.
std::vector<std::uint16_t> OnlineRestockGuns(const OnlineExperimentalStartup& startup) {
    if (startup.host) {
        std::vector<std::uint16_t> guns;
        auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        if (session)
            for (const std::int64_t item : session->RestockWeaponItems(0))
                if (!session->KeepsGun(0, item)) guns.push_back(static_cast<std::uint16_t>(RecordItemId(static_cast<std::uint32_t>(item))));
        return guns;
    }
    static std::uint64_t keptEpoch = 0;
    static std::vector<std::uint16_t> kept;
    if (const auto view = netprobe::LatestIntermissionView(); view && view->epoch == startup.epoch && g->content) {
        kept = online_restock::Guns(*g->content, *view);
        keptEpoch = startup.epoch;
    }
    return keptEpoch == startup.epoch ? kept : std::vector<std::uint16_t>{};
}

// The next arena on the same map keeps the bag in the match, so a gun due back is put into it as a travel's bag is put on:
// empty when none is due, or when the bag cannot be read now (the arena starts without it).
std::function<online_startup::Prepare()> OnlineSameMapRestock(OnlineExperimentalStartup& startup) {
    const auto guns = OnlineRestockGuns(startup);
    if (guns.empty()) return {};
    auto gear = std::make_shared<OnlineMapGear>();
    gear->sameMap = true;
    const char* why = nullptr;
    if (!gear->Capture(startup.owner, false, &why)) {
        RM_LOGW("online restock: not put back on this map: %s", why ? why : "the bag could not be read");
        return {};
    }
    gear->Restock(guns);
    if (std::none_of(gear->back.begin(), gear->back.end(), [](const auto& p) { return p.cell >= 0; })) {
        gear->TellRestock();
        return {};
    }
    // The bag is in the match either way, so a gun that cannot be put in, or that takes too long, never holds up or stops the
    // arena: it starts with the bag as it is. A moment without the guard (the exchange's own) is waited out.
    return [gear, &startup, since = -1.0]() mutable {
        using online_startup::Prepare;
        const double now = Now();
        if (since < 0.0) since = now;
        const bool late = now - since > 12.0;
        const bool live = OnlineExperimentalStartup::Guard(&startup, startup.epoch, 1, startup.generation, startup.owner) &&
                          OnlineRemoteCachesDisjoint(startup.owner);
        const auto done = live ? gear->Restore(startup) : Prepare::Pending;
        if (done == Prepare::Ready || (done == Prepare::Pending && !late)) return done;
        RM_LOGW("online restock: %s on this map: the arena starts with the bag as it is",
                done == Prepare::Pending ? "not in the bag after 12 s" : "could not be put back");
        for (const auto& p : gear->back) if (p.cell >= 0) g->toasts.Push(GridItemName(p.item) + ": not back this arena");
        return Prepare::Ready;
    };
}

// CONTINUE after a drop mid-fight (card E, 2026-12-22, online_fight_keep.h): this PC's own player's health and bag kept beside its
// part of the saved run as the fight goes, as solo's (SaveFightAsItGoes): from 6 s into it (12 s at an arena with the soldier's
// gift, which the arena played again does not give again: it must be in the bag first; the host 2 s after the guest,
// fightkeep::FirstLook; a gift with no room in a full bag waits, and a drop loses it), looked at every 3 s, written when it
// changed, the bag as it is (a fired launcher stays fired, as solo's: nothing comes back twice). Only with this arena's own save
// (none: nothing kept, CONTINUE starts it as saved), never while this player is down, dying or fallen (the last one stands),
// nor ahead of the profile's earlier writes. A START AT run keeps nothing (it is never saved).
fightkeep::Cadence g_onlineFightKeep;
OnlineProfileWrite::Continuation OnlineContinuationPart(const OnlineExperimentalStartup& startup, const OnlineMapGear& gear, int stage, int arena,
                                                        bool won);  // below

void KeepOnlineFight(OnlineExperimentalStartup& startup, double now) {
    auto& k = g_onlineFightKeep;
    if (!g->run || !g->content || !startup.bridge || !startup.firstEpoch || startup.startAt > 1 || startup.confirmedWipe) return;
    // The arena's gift seen once is its gift (a tick without the HUD never shortens the wait); no look without the HUD.
    const auto hud = OnlineCombatHud();
    static std::uint64_t giftArena = 0;
    if (hud && hud->stop && (hud->stop->gift || hud->stop->drop)) giftArena = startup.epoch;  // ... or the supply drop
    if (!hud || !k.Due(startup.epoch, now, fightkeep::FirstLook(startup.host, giftArena == startup.epoch)) || !g_onlineProfileWrites.empty() ||
        engine::LocalPlayer() != startup.owner) return;
    const auto& cp = g->run->profile().online_run;
    const int arena = g->onlineWave.arenaNumber;
    if (!cp || cp->first_epoch != startup.firstEpoch || !fightkeep::PartOf(cp->own, arena, startup.stage)) return;
    const auto health = engine::ReadHp(startup.owner);
    const auto exchange = netprobe::GetArenaExchangeStatus();
    if (!health || health->hp <= re5::off::kPlayerDownAtHp || (exchange.snapshot.fallenSeats & netprobe::LocalSeatBit(startup.host)) != 0) return;
    OnlineMapGear gear;
    if (!gear.Capture(startup.owner, false)) return;
    const std::string fight = fightkeep::Marked(OnlineContinuationPart(startup, gear, startup.stage, arena, false).own);
    if (fight.empty() || fight == cp->fight) return;
    if (const rm::Status saved = g->run->RecordOnlineFight(startup.firstEpoch, fight); !saved.ok()) {
        if (!std::exchange(k.failedSaid, true))
            RM_LOGW("fight: online: %s: arena %d not kept as it goes (%s): CONTINUE ONLINE RUN starts it with the save's health and bag",
                    startup.host ? "host" : "guest", arena, saved.message.c_str());
        return;
    }
    if (++k.saves > 1) return;
    auto* session = startup.host ? startup.bridge->Session() : nullptr;
    RM_LOGI("fight: online: %s: arena %d kept as it goes (health %d of %d, %d items): leaving it, CONTINUE ONLINE RUN plays it again "
            "with the health and ammo of then, no Untouched%s", startup.host ? "host" : "guest", arena, gear.hp, gear.hpMax,
            static_cast<int>(std::count_if(gear.cells.begin(), gear.cells.end(), [](const auto& c) { return c.item != 0; })),
            session && session->ResumedRedone() ? "; this arena is one played again (its fight was left before)" : "");
}

// A START AT run's guns are fully upgraded from its first fight (online_restock.h StartAtSteps), on this PC's own player.
void DriveOnlineStartAtGuns(OnlineExperimentalStartup& startup, double now) {
    static double next = 0.0;
    if (startup.startAt <= 1 || startup.epoch != startup.firstEpoch || now < next || !g->content) return;
    next = now + 0.5;
    if (!startup.owner || engine::LocalPlayer() != startup.owner) return;
    // Every gun the bag has held in this arena: a rocket launcher that is fired leaves it, and its further rockets go by its steps.
    static std::uint64_t run = 0;
    static std::vector<std::uint32_t> ids;
    if (run != startup.firstEpoch) {
        run = startup.firstEpoch;
        ids.clear();
    }
    for (const GridCell& c : ReadGrid())
        if (c.record && ItemStackMax(c.id) == 0 && std::find(ids.begin(), ids.end(), c.id) == ids.end()) ids.push_back(c.id);
    ApplyOnlineGunSteps(startup.firstEpoch, online_restock::StartAtSteps(*g->content, ids, rm::StartAtGunLevel(g->content->economy())));
}

// The launcher's further rockets of an arena, from its SHOP levels (weapons.json extra_every_levels; its shop card says
// "USES AN ARENA 1 -> 2"): each comes a moment after the last has left the bag, as solo's (mod.cpp DriveGunLevelPerks), into
// this PC's own bag, which the partner's PC takes as it is at the arena's end, like anything picked up in the fight. The
// levels are the newest view's (ApplyOnlineGunSteps, both PCs).
void DriveOnlineExtraRockets(OnlineExperimentalStartup& startup, double now) {
    static std::uint64_t epoch = 0;
    static std::map<std::uint32_t, online_restock::ExtraUses> uses;
    static double next = 0.0;
    if (epoch != startup.epoch) {
        epoch = startup.epoch;
        uses.clear();
        next = 0.0;
    }
    if (now < next || g_onlineGunLevels.run != startup.firstEpoch || !g->content) return;
    next = now + 0.5;
    const auto player = engine::LocalPlayer();
    if (!player || player != startup.owner || !engine::Caps().inventory) return;
    for (const auto& [id, steps] : g_onlineGunLevels.steps) {
        const rm::WeaponBaseDef* gun = start_items::WeaponFor(*g->content, id);
        if (gun == nullptr || !gun->restocks || gun->per_level.extra_every_levels <= 0) continue;
        const int perArena = 1 + steps / gun->per_level.extra_every_levels;
        bool held = false;
        for (int i = 0; i < re5::off::kInventorySlots; ++i) {
            const auto slot = player + re5::off::kPlayerInventory + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
            held |= ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) == 1 && SlotItemId(slot) == id;
        }
        auto& used = uses[id];
        if (!used.Due(held, perArena, now)) continue;
        const auto grid = ReadGrid();
        const auto free = std::find_if(grid.begin(), grid.end(), [](const GridCell& c) { return !c.record; });
        const auto make = MakeItemId(id);
        const int full = std::max(1, ReadOr<std::int32_t>(ItemRecord(make) + 8, 1));
        std::uintptr_t record = 0;
        if (free != grid.end() && WeaponModelLoaded(id) && OnlineRemoteCachesDisjoint(player)) {
            const auto made = OnlineCreateLocalRecord(player, make, 1);
            if (made && OnlineOwnsRecord(player, made) && SlotItemId(made) == id && ReadOr<int>(made + re5::off::kSlotEquipped, -1) == 0 &&
                OnlineForgetLocalBackGun(player, made) && SafeStore<int>(made + kSlotCell, static_cast<int>(free - grid.begin())) &&
                SafeStore<int>(made + re5::off::kSlotMax, full) && SafeStore<int>(made + re5::off::kSlotCount, full)) record = made;
        }
        RM_LOGI("online restock: %s %d of %d this arena %s", gun->id.c_str(), used.given, perArena,
                record ? "given" : free == grid.end() ? "had no room" : "could not be made");
        g->toasts.Push(gun->name + (record ? ": " + std::to_string(used.given) + " of " + std::to_string(perArena) + " this arena"
                                           : std::string(free == grid.end() ? ": no room for the next one" : ": the next one could not be made")));
    }
}

// The second death word left on a player who lives (online_survivors.h LeftoverDeath), on this PC's own player and on the
// partner's copy: the game would keep the match frozen for it (its check, 0x00719F10, sets the freeze once and leaves it), the
// host take a later fall for a kill, and the travel to the next arena drop its time-up (0x00792830 asks the same word).
void ClearOnlineLeftoverDeath(OnlineExperimentalStartup& startup, double now) {
    static std::array<online_survivors::LeftoverDeath, 4> watch;
    const auto& actors = startup.deathGroup.actors;
    for (std::size_t i = 0; i < actors.size(); ++i) {
        const auto unit = actors[i];
        const auto hp = unit && startup.deathGeneration == startup.generation ? engine::ReadHp(unit) : std::nullopt;
        if (!hp) {
            watch[i] = {};
            continue;
        }
        const auto signs = OnlineDeathSigns(unit, hp->hp);
        const bool own = signs.inDeath && online_survivors::OrdinaryAction(engine::CurrentActionName(unit));
        if (!watch[i].Due(signs, own, now)) continue;
        const auto word = ReadOr<std::uint32_t>(unit + re5::off::kPlayerDeathFlags2, 0);
        const bool done = SafeStore<std::uint32_t>(unit + re5::off::kPlayerDeathFlags2, word & ~re5::off::kPlayerDeathMark);
        if (done) ReleaseFallFreeze();
        RM_LOGI("co-op: online: %s lives (health %d, %s) and was still marked in death: %s", i == 0 ? "this player" : "the partner",
                hp->hp, engine::CurrentActionName(unit).c_str(), done ? "the mark cleared" : "the mark could not be cleared");
    }
}

// A boss that waits in its room for a player to come near (Uroboros Mkono) is looked for, on both screens, as solo's notice:
// until its bar is there.
void TellOnlineBossWaits(OnlineExperimentalStartup& startup, const std::optional<netprobe::ArenaHud>& hud, double now) {
    static double next = 0.0;
    if (!hud || hud->champion || now < next || !g->content) return;
    const auto* map = g->content->FindMapByStage(startup.stage);
    if (!map || !map->boss || !map->boss->spawn || (map->boss->trigger <= 0.0 && !map->boss->trigger_box)) return;
    next = now + 3.0;
    OnlinePickupNotice("FIND " + map->boss->name, now);
}

void ContinueOnlineArena(OnlineExperimentalStartup& startup, const netprobe::ArenaSnapshot& preparing, double now,
                         std::function<online_startup::Prepare()> restoreOwner = {}) {
    auto& wave = g->onlineWave;
    g_onlineStageUiHost.RequestClose();
    g_onlineStageIntermission.reset();
    g_onlineStageResults.reset();
    g_onlineStageRewardGrid.reset();
    g_onlineStageRewardGuard.reset();
    g_onlineStageCombat = {};
    g_onlineStageResultsFailureLogged = false;
    g_onlineStageNextTerminalSnapshot = 0;
    g_onlineStartupHoldDeadline = GetTickCount64() + 100000;
    startup.epoch = preparing.epoch;
    startup.budget = preparing.target;
    startup.sequence = preparing.sequence;
    startup.nextHeartbeat = now + 1.0;
    startup.routeChosenAt.reset();
    online_startup::Callbacks callbacks;
    SetOnlineStartingGridCallbacks(callbacks, startup.epoch, startup.generation, &OnlineExperimentalStartup::Guard, &startup, {});
    if (!startup.bridge->Continue(preparing.epoch, preparing.target, now, std::move(callbacks.readOwnGrid),
                                  preparing.stage, std::move(restoreOwner))) {
        // The stop is the new arena's, and its number is still the won one's: that one's save was made, reward and all after it.
        OnlineRunCardWonIsPast(startup.epoch);
        StopOnlineStage("The next arena could not bind to both players' inventories.");
        return;
    }
    // M11b B9: the next arena reached, so the host's save holds the newest part too: a guest's part before it goes.
    if (const auto& cp = g->run->profile().online_run; cp && cp->first_epoch == startup.firstEpoch && !cp->previous_own.empty()) {
        const std::string newest = cp->own;
        if (const auto kept = g->run->KeepOnlinePart(startup.firstEpoch, newest); !kept.ok())
            RM_LOGW("online resume: the newest part could not be kept alone: %s", kept.message.c_str());
    }
    startup.wonStart = false;
    wave.armedAt = now;
    wave.displayPhase = 0;
    wave.displayRemaining = static_cast<int>(preparing.target);
    wave.combatHud.reset();
    wave.hudSequence = 0;
    wave.pickupNoticeUntil = 0;
    // A "?" stop passed counts as its layer's arena (2026-12-09, online stops): the run's arena numbers stay the core's.
    wave.arenaNumber += 1 + std::exchange(g_onlineStopArenas, 0);
    wave.message = "Preparing Rogue arena " + std::to_string(wave.arenaNumber) + ".";
    g->toasts.Push(wave.message);
    RM_LOGI("online continuation: %s entered epoch=%llu budget=%u on %s",
            startup.host ? "host" : "guest", static_cast<unsigned long long>(startup.epoch), startup.budget,
            online_maps::Name(startup.stage));
}

// M11b B9 (2026-11-30, the user: "maybe a way to continue playing the same run together after someone dropped instead of
// playing alone"): at each map travel each player records where the run goes on from in its own profile: its own part (the
// gear it carries now, its character and skin, the next arena) and, the host, its session's save between arenas.
// This player's part of a save (OnlineProfileWrite::Continuation; the host's session part is put in by the caller): its bag and
// health, who plays, and where the run goes on: `arena`, before it or (`won`) at its reward.
OnlineProfileWrite::Continuation OnlineContinuationPart(const OnlineExperimentalStartup& startup, const OnlineMapGear& gear, int stage, int arena,
                                                        bool won) {
    OnlineProfileWrite::Continuation c;
    c.host = startup.host;
    const std::string peer = startup.bridge->PeerCharacter();
    const auto* peerDef = peer.empty() ? nullptr : g->content->FindCharacter(peer);
    c.partner = peerDef ? peerDef->name : peer;
    nlohmann::json cells = nlohmann::json::array();
    for (const auto& cell : gear.cells) cells.push_back({cell.item, cell.count, cell.levels0, cell.levels1, cell.equipped});
    nlohmann::json own = {{"stage", stage}, {"arena", arena}, {"character", startup.bridge->LocalCharacter()},
                          {"skin", startup.bridge->LocalSkin()}, {"partner_character", peer}, {"partner_skin", startup.bridge->PeerSkin()},
                          {"hp", gear.hp}, {"hp_max", gear.hpMax}, {"fallen", gear.fallen}, {"equipped", gear.equipped}, {"cells", std::move(cells)},
                          {"maxima", gear.maxima}, {"arenas", online_sessions::HostLobbyRunArenas().value_or(-1)}};
    if (startup.groupPlayers > 2) {
        own["players"] = startup.groupPlayers;
        std::array<std::string,4> kit{};
        const auto group = netprobe::CurrentGroup();
        if (group.players == startup.groupPlayers)
            for (int i=0; i<group.players; ++i) kit[i] = online_sessions::PartyWear(group.seats[i]);
        own["group_kit"] = kit;
        own["run_seat"] = startup.ownRunSeat;
    }
    if (won) own["won"] = true;
    // For its record on the boards, should it be given up instead (BankSavedOnlineRun).
    saved_board::Board board;
    board.arenas = (startup.host ? std::optional<int>(online_sessions::HostRunArenas()) : online_sessions::HostLobbyRunArenas()).value_or(-1);
    board.partner = g_season.partnerLookId;
    if (auto* session = startup.host ? startup.bridge->Session() : nullptr) board.perks = session->SeatPerks(0);
    board.developer = g_onlineDeveloperRun == startup.firstEpoch;
    saved_board::Put(own, board);
    c.own = own.dump();
    return c;
}

void SaveOnlineContinuation(OnlineExperimentalStartup& startup, const OnlineMapGear& gear, int stage) {
    if (!startup.bridge || !startup.firstEpoch || !g->run) return;
    if (startup.startAt > 1) {  // START AT: no CONTINUE ONLINE RUN for a run that posts nothing
        RM_LOGI("start at: the run's continuation before %s is not saved (a START AT run posts nothing)", online_maps::Name(stage));
        return;
    }
    const int arena = g->onlineWave.arenaNumber + 1 + g_onlineStopArenas;
    OnlineProfileWrite::Continuation c = OnlineContinuationPart(startup, gear, stage, arena, false);
    if (startup.host) {
        auto* session = startup.bridge->Session();
        const auto saved = session ? session->SaveResume() : std::nullopt;
        if (!saved) {
            RM_LOGW("online resume: the host's session could not save the run before %s", online_maps::Name(stage));
            return;
        }
        c.resume = *saved;
    }
    g_onlineProfileWrites.push_back({startup.firstEpoch, startup.bridge->LocalCharacter(), arena, {}, false, c});
    startup.continuationQueued = true;
    ServiceOnlineProfileWrites(Now());
}

void BeginOnlineMapRematch(OnlineExperimentalStartup& startup, int stage, double now) {
    if (!online_maps::Supported(stage)) return;
    const auto a = netprobe::GetArenaExchangeStatus();
    const auto live = netprobe::LiveSessionHandle();
    if (!startup.routeChosenAt) startup.routeChosenAt = now;
    OnlineMapGear gear;
    bool hostRole = false;
    std::vector<rm::PlayerSpot> players;
    // Each precondition says why it holds travel back (2026-11-29: two hosts never armed, and nothing said why).
    const char* why = nullptr;
    if (!live) why = "no live Duo session";
    else if (!a.armed || !a.localReady || !a.peerReady) why = "the arena exchange is not ready on both machines";
    else if (a.snapshotStale || !a.hasSnapshot) why = "no fresh arena heartbeat";
    else if (a.snapshot.epoch != startup.epoch) why = "the heartbeat is another arena's";
    else if (a.snapshot.phase != netprobe::ArenaPhase::Cleared) why = "the arena is not cleared";
    else if (engine::LocalPlayer() != startup.owner) why = "this machine's player changed";
    else if (!OnlineWaveConditions(now, hostRole, players, false, true, &why)) { if (!why) why = "the match conditions failed"; }
    else if (hostRole != startup.host) why = "the host's role changed";
    else if (!gear.Capture(startup.owner, (a.snapshot.fallenSeats & netprobe::LocalSeatBit(startup.host)) != 0, &why)) {
        if (!why) why = "this player's equipment could not be captured";
    }
    if (why) {
        static std::string told;
        static double toldAt = -1.0e9;
        if (told != why || now - toldAt > 3.0) {
            told = why;
            toldAt = now;
            RM_LOGW("online map: %s cannot capture for %s yet: %s (%.1f s since the vote)", startup.host ? "host" : "guest",
                    online_maps::Name(stage), why, now - *startup.routeChosenAt);
        }
        if (now - *startup.routeChosenAt > 15)
            StopOnlineStage((std::string("Could not capture both players for the selected map: ") + why + ".").c_str());
        return;
    }
    gear.Restock(OnlineRestockGuns(startup));
    if (startup.epoch == UINT64_MAX || !autopilot::ArmOnlineRematch(startup.host, stage, live)) {
        StopOnlineStage("The selected arena could not open in this Duo session."); return;
    }
    // M11b B9: the guest's part is saved before its ReadyForMap goes; the host's once that ready is in (TickOnlineMapRematch),
    // so a host's save is never ahead of its guest's (2026-11-30: the host could not capture, the guest had saved arena 3,
    // the host's save said arena 2, and CONTINUE ONLINE RUN could not go on). The guest keeps its part before too.
    if (!startup.host) SaveOnlineContinuation(startup, gear, stage);
    g_onlineMapRematch.emplace(OnlineRematch{{live, startup.generation, stage, now + 95, startup.stage, host::MatchSetups()},
        std::move(gear), startup.epoch, a.localSlot, a.peerSlot, now});
    g_onlineMapRematch->removals = steamword::Removals();
    g_onlineMapRematch->partnerEnds = PartnerMatchEndsPassed();
    g->onlineWave.message = std::string("Traveling to ") + online_maps::Name(stage) + ".";
    if (startup.host && g_onlineStageIntermission) g_onlineStageIntermission->HostTravelArmed();  // take each guest's readiness now
    RM_LOGI("online map: %s captured equipment and armed native replay %d -> %d (%s%s)", startup.host ? "host" : "guest", startup.stage, stage,
            online_maps::Name(stage), online_maps::IsCarried(stage) ? ", a campaign area on the Duo carrier row"
                                      : online_maps::IsFan(stage)   ? ", a fan map both PCs have, on its own stage's row"
                                                                    : "");
}

void TickOnlineMapRematch(double now) {
    auto& transfer = *g_onlineMapRematch;
    auto& startup = *g_onlineStageStartup;
    auto& wave = g->onlineWave;
    using online_maps::Transfer;
    const int destination = transfer.replay.destination;
    const auto state = transfer.replay.Observe(netprobe::LiveSessionHandle(), g->match.inMatch, g->matchGeneration,
                                               host::OnlineStageKey(), now);
    // The partner's game gone during the trip (2026-12-23, lobby 109775244189015183: the guest's game gave the match up and
    // left; the host loaded the arena with the guest frozen in it and stopped on "a different arena"). The stop waits while
    // RE5 is loading the next match (its lobby past the start): the match it loads is left by the stop's own return, also
    // when it is the voted arena (the partner frozen in it would hold the arena's start until the trip's time-out). Each
    // stop says which PC's game it was (online-work#11), this PC's own refusal of the match first.
    const char* const goneText = steamword::MatchRefusedWithin(20000)
        ? (startup.host ? "The host's game refused the match and left the session while the next arena loaded."
                        : "The guest's game refused the match and left the session while the next arena loaded.")
        : startup.host ? "The guest's game left the session while the next arena loaded."
                       : "The host's game left the session while the next arena loaded.";
    const int members = online_sessions::LobbyMembers();
    const std::uint32_t spoke = netprobe::PartnerWordAt();
    const bool talks = spoke && GetTickCount() - spoke < static_cast<std::uint32_t>(online_maps::PartnerGone::kAloneSeconds * 1000);
    const bool gone = transfer.partnerGone.Seen(members, steamword::Removals() != transfer.removals, talks, now);
    if (gone && !transfer.goneTold) {
        transfer.goneTold = true;
        RM_LOGW("online map: the partner's game left during the trip to %s (%.1f s in; the Steam lobby holds %d, RE5 removed the "
                "other member %u time(s) since the trip began)%s", online_maps::Name(destination), now - transfer.startedAt, members,
                static_cast<unsigned>(steamword::Removals() - transfer.removals),
                g->match.inMatch || autopilot::LobbyLeavableNow() ? "" : "; the stop waits for the match RE5 is loading");
    }
    if (gone && (g->match.inMatch || autopilot::LobbyLeavableNow())) {
        StopOnlineStage(goneText);
        return;
    }
    // The match being left coming back for a moment as it ends is not the next map (Replay::StaleOrigin).
    if (state == Transfer::WrongStage && transfer.replay.StaleOrigin(g->matchGeneration, host::OnlineStageKey())) {
        static int told = 0;
        if (told++ < 6) {
            RM_LOGI("online map: the match on %s came back as it ended; still waiting for %s", online_maps::Name(transfer.replay.origin),
                    online_maps::Name(destination));
        }
        return;
    }
    // Nor is a match no match setup came before (Replay::NoSetupSince; 2026-12-11 10:29:08 on the Deck).
    if (state == Transfer::WrongStage) {
        const int setups = host::MatchSetups();
        const int stage = host::OnlineStageKey();
        if (transfer.replay.NoSetupSince(g->matchGeneration, setups)) {
            static int told = 0;
            if (told++ < 6) {
                RM_LOGI("online map: a match came back (stage key %d, match %d) with no match setup since the travel began; "
                        "still waiting for %s", stage, g->matchGeneration, online_maps::Name(destination));
            }
            return;
        }
        RM_LOGW("online map: the match loaded is not %s (stage key %d, match %d after %d; match setups %d, %d at the travel's "
                "start)", online_maps::Name(destination), stage, g->matchGeneration, transfer.replay.previousGeneration, setups,
                transfer.replay.setups);
    }
    if (state == Transfer::WrongSession || state == Transfer::WrongStage || state == Transfer::TimedOut ||
        autopilot::OnlineEntryStatus() == autopilot::OnlineEntryPhase::Failed ||
        autopilot::OnlineEntryStatus() == autopilot::OnlineEntryPhase::Returning) {
        // Each says which PC's game it was (online-work#11: a stopped start names its side).
        const bool host = startup.host;
        StopOnlineStage(gone || steamword::MatchRefusedWithin(20000) ? goneText
                        : state == Transfer::TimedOut ? "Duo timed out loading the selected arena."
                        : state == Transfer::WrongStage
                            ? (host ? "The host's game loaded a different arena than the route vote."
                                    : "The guest's game loaded a different arena than the route vote.")
                            : (host ? "The host's game left the Duo session while the next arena loaded."
                                    : "The guest's game left the Duo session while the next arena loaded."));
        return;
    }
    if (state == Transfer::OldMatch) {
        // Once the match being left ended here, its coming back is only waited out: its intermission and readiness are
        // over (the guest's ends at the host's time-up, before its own fallback sets `ending`; online_maps::OldMatchOver).
        const std::uint32_t partnerEnds = PartnerMatchEndsPassed();
        if (online_maps::OldMatchOver(startup.host, transfer.ending, transfer.left, transfer.partnerEnds, partnerEnds)) {
            // The host's stop during the trip ends its match as well, its Aborted said first: the guest stops with it here, not
            // at the trip's time-out (its shop, which failed at once on such a stop before, is no longer ticked).
            if (!startup.host && !transfer.ending && !transfer.left &&
                netprobe::FreshGuestHostAbort(netprobe::GetArenaExchangeStatus(), startup.epoch)) {
                StopOnlineStage("The host stopped the Rogue run during the trip to the next arena.");
                return;
            }
            if (!startup.host && !transfer.ending && !transfer.left && !transfer.hostEndTold) {
                transfer.hostEndTold = true;
                RM_LOGI("online map: the host's end of the match came in for the trip to %s (%u end message(s), %.1f s since the "
                        "travel was armed, %s); this match's shop and readiness are over here", online_maps::Name(destination),
                        static_cast<unsigned>(partnerEnds - transfer.partnerEnds), now - transfer.startedAt,
                        transfer.readyAt >= 0 ? "both ready" : "before this PC saw both ready");
            }
            return;
        }
        if (!g_onlineStageIntermission || !g_onlineStageIntermission->Tick(now, {true, true, true, true})) {
            StopOnlineStage("The destination could not be confirmed by every player."); return;
        }
        if (now >= transfer.nextReady) {
            transfer.nextReady = now + 0.8;
            netprobe::PublishArenaReadiness(true);
            if (startup.host) g_onlineStageCombat.Publish(startup, netprobe::ArenaPhase::Cleared, 0);
        }
        // ReadyForMap also acknowledges that this guest's checkpoint reached its profile.
        if (!startup.host && startup.groupPlayers > 2 && startup.startAt <= 1) {
            const auto& cp = g->run->profile().online_run;
            if (!cp || cp->first_epoch != startup.firstEpoch || !g_onlineProfileWrites.empty() ||
                OnlineSaveMark(cp->own) != wave.arenaNumber + 1 + g_onlineStopArenas) {
                if (now - transfer.startedAt > 18) StopOnlineStage("Could not save your gear for the next arena.");
                return;
            }
        }
        if (!g_onlineStageIntermission->MapReady(destination, now)) {
            if (now - transfer.startedAt > 18) StopOnlineStage("The other player did not confirm travel.");
            return;
        }
        if (startup.host && !transfer.checkpointRequested) {
            // Every guest has saved its part before sending ReadyForMap. Queue the host's write once.
            transfer.checkpointRequested = true;
            SaveOnlineContinuation(startup, transfer.gear, destination);
        }
        if (startup.host && startup.groupPlayers > 2 && startup.startAt <= 1) {
            const auto& cp = g->run->profile().online_run;
            if (!cp || cp->first_epoch != startup.firstEpoch || !g_onlineProfileWrites.empty() ||
                OnlineSaveMark(cp->own) != wave.arenaNumber + 1 + g_onlineStopArenas) {
                if (now - transfer.startedAt > 18) StopOnlineStage("Could not save the group's gear for the next arena.");
                return;
            }
        }
        if (startup.host && startup.groupPlayers > 2) g_onlineStageIntermission->ReleaseTravelReceipts();
        if (transfer.readyAt < 0) transfer.readyAt = now;
        // Give the host's receipt time to arrive, then let its native time-up
        // lead. The guest can close a locally owned countdown on the fallback.
        if (now - transfer.readyAt < (startup.host ? 0.8 : 2.0)) return;
        transfer.ending = true;
        g_onlineStageUiHost.RequestClose();
        SetOnlineArenaSong(destination);
        music::NextArena(now);
        SetMercTimerFloor(-1.0f);
        RequestMercMatchEnd();
        RM_LOGI("online map: native Duo replay requested for %s", online_maps::Name(destination));
        return;
    }
    if (state == Transfer::Loading) {
        // A native time-up from the host can arrive before our receipt does.
        // The guest's local equipment and destination were captured before it
        // sent ReadyForMap. Only the host requires the acknowledged barrier.
        if (startup.host && !transfer.ending) { StopOnlineStage("The host left the arena before both players were ready."); return; }
        if (!transfer.left) {
            transfer.left = true;
            RM_LOGI("online map: %s's match left for %s (%s; %.1f s since the travel was armed)", startup.host ? "the host" : "the guest",
                    online_maps::Name(destination), transfer.ending ? "its own end" : "the host's end", now - transfer.startedAt);
        }
        if (g_onlineStageUiHost.SuppressNormalUi()) g_onlineStageUiHost.RequestClose();
        return;
    }
    if (!g->onlineHandshakeRunning || netprobe::GetHandshakeStatus().compatibility != netprobe::Compatibility::Compatible) return;
    if (OnlineStuckStep(now, startup.host)) return;  // the new match does not start (`transfer` is gone once it loads again)
    if (startup.host && OnlineTestStuckHolds()) return;
    bool hostRole = false;
    std::vector<rm::PlayerSpot> players;
    if (!OnlineWaveConditions(now, hostRole, players)) return;
    if (hostRole != startup.host) { StopOnlineStage("The Duo host changed during replay."); return; }
    if (!transfer.freshExchange) {
        if (!netprobe::ArmArenaExchange(hostRole)) return;
        transfer.freshExchange = true;
        transfer.nextReady = 0;
        wave.exchangeArmed = wave.ownsMatch = true;
        wave.generation = g->matchGeneration;
        director::BlockNativeSpawns(true);
        SetMercTimerFloor(60);
        host::CancelEarlyOnlineGate();
    }
    if (now >= transfer.nextReady) {
        transfer.nextReady = now + 0.7;
        netprobe::PublishArenaReadiness(!hostRole || startup.ExistingOpponentsCleared());
    }
    const auto a = netprobe::GetArenaExchangeStatus();
    if (!a.armed || !a.localReady || !a.peerReady) return;
    if (a.localSlot != transfer.localSlot || a.peerSlot != transfer.peerSlot || a.localIsHost != startup.host ||
        !online_roster::SavedSeatMatches(netprobe::CurrentGroup(), startup.host, startup.groupPlayers, startup.ownRunSeat)) {
        StopOnlineStage("The two party members changed during replay."); return;
    }
    netprobe::ArenaSnapshot next{};
    if (hostRole) {
        auto* session = startup.bridge->Session();
        if (session) ReadyOnlineBingoHost(*session);  // Project Bingo's part of it in memory here, or the arena goes plain
        if (!session || !session->BeginNextArena(destination, now).ok()) {
            StopOnlineStage("The Rogue run could not advance to the selected arena."); return;
        }
        const auto budget = static_cast<std::uint32_t>(session->remaining());
        next = {transfer.epoch + 1, 1, budget, budget, netprobe::ArenaPhase::Preparing, destination};
        next.look = session->ArenaLook();
        if (!netprobe::PublishArenaSnapshot(next)) { StopOnlineStage("Could not announce the new arena."); return; }
    } else {
        if (!a.hasSnapshot || a.snapshotStale) return;
        next = a.snapshot;
        if (next.epoch != transfer.epoch + 1 || next.stage != destination || next.phase != netprobe::ArenaPhase::Preparing) {
            StopOnlineStage("The host's new arena did not match the party's vote."); return;
        }
    }
    auto gear = std::make_shared<OnlineMapGear>(std::move(transfer.gear));
    startup.owner = engine::LocalPlayer();
    startup.generation = g->matchGeneration;
    startup.stage = next.stage;
    g_onlineStageUiLost = false;
    autopilot::EndOnlineRematch();
    g_onlineMapRematch.reset();
    ContinueOnlineArena(startup, next, now, [&startup, gear] { return gear->Restore(startup); });
}

// Both owners first arm the normal Duo results/lobby flow. Keep the last result
// and return notices live until the other owner echoes the same cleared epoch.
bool ServiceOnlineStageReturn(double now) {
    if (!g_onlineStageResults || !g_onlineStageStartup) return false;
    auto& startup = *g_onlineStageStartup;
    if (startup.generation != g->matchGeneration || !g->match.inMatch || g->onlineWave.displayPhase != 2) return false;
    const auto arena = netprobe::GetArenaExchangeStatus();
    const bool peerReturning = arena.peerReturnEpoch == startup.epoch && startup.epoch != 0;
    if (!g_onlineStageReturn) {
        const bool voted = g_onlineStageResults->leaveRequested();
        const bool atEnd = voted || g_onlineStageUiHost.ViewModel().AtSessionEnd();
        if (!atEnd) return false;
        bool chosen = voted && g_onlineStageResults->againRequested();
        if (startup.groupPlayers >= 3 && g_onlineStageResults->finished()) {
            // Poll before the local choice too. A single refusal ends the vote for everyone.
            // Only the host decides. Guests wait for its cleared-epoch return, even if Steam
            // has not yet given them a complete copy of the individual responses.
            if (!peerReturning && now < startup.rematchPoll) return voted;
            const bool publish = voted && now >= startup.rematchPublish;
            const auto responses = online_sessions::GroupResponses(false, startup.epoch, startup.groupPlayers, startup.ownRunSeat,
                                                                    chosen, publish);
            startup.rematchPoll = now + 0.2;
            if (publish) startup.rematchPublish = now + 1.0;
            if (startup.rematchStart < 0.0 && (voted || responses.yes || responses.no)) startup.rematchStart = now;
            const double elapsed = startup.rematchStart < 0.0 ? 0.0 : now - startup.rematchStart;
            const bool yes = startup.host ? chosen && responses.Unanimous(startup.groupPlayers)
                                          : chosen && peerReturning && arena.peerRematch;
            const bool end = startup.host ? (voted && !chosen) || responses.no || elapsed >= 30.0
                                          : peerReturning || elapsed >= 40.0;
            if (!yes && !end) {
                if (responses.Count() && startup.rematchYes != responses.Count()) {
                    startup.rematchYes = responses.Count();
                    g->toasts.Push("Again Together   " + std::to_string(startup.rematchYes) + " / " + std::to_string(startup.groupPlayers));
                }
                return voted;
            }
            chosen = yes;
            RM_LOGI("online again: %dP vote yes=%X no=%X, %s", startup.groupPlayers, responses.yes, responses.no,
                    chosen ? "unanimous" : "return to Online");
        } else {
            if (!voted && !peerReturning) return false;
            if (startup.groupPlayers >= 3) chosen = false;
        }
        auto& transfer = g_onlineStageReturn.emplace();
        transfer.rematch = startup.host && startup.groupPlayers >= 3 && chosen;
        transfer.startedAt = now;
        SettleOnlineProfile();
        if (!autopilot::BeginOnlineMatchReturn(startup.host))
            RM_LOGW("online return: automatic Duo menu navigation unavailable on this game build");
        // AGAIN TOGETHER (the Online view's q-again): this player's choice goes into the Steam lobby both are still in; either
        // way this PC looks for its partner's while the return runs (online_rejoin.inc).
        NoteOnlineReturn(startup.host, startup.firstEpoch, chosen, now, startup.groupPlayers);
        g_onlineStageUiHost.RequestClose();
        g->onlineWave.message = "Returning to Rogue Mercenaries.";
        RM_LOGI("online return: %s armed%s", startup.host ? "host" : "guest", peerReturning ? " after partner request" : "");
    }
    auto& transfer = *g_onlineStageReturn;
    if (peerReturning && !transfer.peerReadyAt) transfer.peerReadyAt = now;
    if (now >= transfer.nextSend) {
        transfer.nextSend = now + 0.35;
        netprobe::PublishArenaReadiness(!g_onlineStageResults->failed(), startup.epoch, transfer.rematch);
        if (startup.host) {
            g_onlineStageCombat.Publish(startup, netprobe::ArenaPhase::Cleared, 0);
            if (g_onlineStageIntermission) g_onlineStageIntermission->RepeatTerminal(now);
        }
    }
    // A disconnected peer cannot echo. Each machine still exits its own
    // native match, and only touches the countdown for this captured generation.
    if (!transfer.ending && ((transfer.peerReadyAt && now - *transfer.peerReadyAt >= (startup.host ? 1.0 : 2.0)) ||
                             now - transfer.startedAt >= 12.0 || !arena.armed)) {
        transfer.ending = true;
        SetMercTimerFloor(-1.0f);
        RequestMercMatchEnd();
        RM_LOGI("online return: native match end requested");
    }
    return true;
}

void DriveOnlineStage(double now) {
    auto& wave = g->onlineWave;
    if (wave.ownsMatch && matchui::PauseMenuOpen()) g_onlinePauseSeenAt = now;
    ServiceOnlineProfileWrites(now);
    if (DriveOnlineStuck(now)) return;  // an arena that does not start: loading again, or the host choosing
    if (g_onlineMapRematch) {
        // The match being left runs on until both PCs leave it (2026-12-21: the host's player was cut down 2.5 s after its
        // travel armed): what is left of its arena stays held.
        if (g->match.inMatch && wave.displayPhase == 2 && g_onlineStageStartup && g->matchGeneration == g_onlineStageStartup->generation)
            HoldOnlineLeftovers(g_onlineStageStartup->epoch, g_onlineStageStartup->stage, wave.isHost, now);
        if (g_onlineStageStopRequested.exchange(false)) StopOnlineStage("Travel cancelled.");
        else TickOnlineMapRematch(now);
        return;
    }
    if (!g->match.inMatch || (wave.generation != -1 && wave.generation != g->matchGeneration)) {
        if (g_onlineStageReturn) {
            ClearMercMatchEnd();
            g_onlineStageReturn.reset();
            g_onlineNextExtras.reset();  // the run is over: its next arena's new enemies are not the next run's
            g->onlineMenuMode = 0;
            host::ResetRogueOnlineHostMatch();
        }
        SettleOnlineProfile();
        OnlineStuckMatchOver();
        g_onlineStopReason.clear();
        g_onlineStopReturn.reset();
        if (g_onlineChests.state.epoch) g_onlineChests.Clear(false);
        if (g_onlineBonus.epoch) g_onlineBonus.Clear(false);
        if (OnlineSupplyActive()) ClearOnlineSupply(false);
        g_onlineStartupHoldDeadline = 0;
        g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
        if (g_onlineStageUiHost.SuppressNormalUi()) g_onlineStageUiHost.RequestClose();
        g_onlineStageIntermission.reset();
        g_onlineStageResults.reset();
        g_onlineStageRewardGrid.reset();
        g_onlineStageRewardGuard.reset();
        g_onlineStageCombat = {};
        NoteOnlineShopHealsLost("the online stage ended");
        g_onlineStageStartup.reset();
        NoteOnlineNightmareTravel(-1, 0);  // the next session's first arena knows no travel (its loads: everything it could bring)
        g_onlineStageUiLost = false;
        g_onlineStageStopRequested = false;
        g_onlineStageNextTerminalSnapshot = 0;
        g_onlineStageResultsFailureLogged = false;
        if (wave.exchangeArmed) netprobe::ResetArenaExchange();
        wave = ModState::OnlineArenaState{};
        return;
    }
    if (g_onlineStageReturn) {
        // Keep the actual final-run view/ready response available to a late peer.
        if (g_onlineStageResults->leaveRequested()) g_onlineStageResults->Tick(now);
        ServiceOnlineStageReturn(now);
        return;
    }
    if (g_onlineStageStopRequested.exchange(false) && OnlineArenaOwnsMatch()) {
        StopOnlineStage(kOnlineStoppedByHost);
        return;
    }
    if (wave.disabled) {
        // Remain latched for this match, but retry a failed terminal packet so
        // a single send failure does not leave the other peer waiting forever.
        if (wave.isHost && wave.exchangeArmed && g_onlineStageStartup &&
            g_onlineStageStartup->epoch && (!g_onlineStageStartup->abortAnnounced || g_onlineStageStartup->confirmedWipe) &&
            g_onlineStageStartup->abortAttempts < 3 && now >= g_onlineStageNextTerminalSnapshot) {
            g_onlineStageNextTerminalSnapshot = now + 1.0;
            if (g_onlineStageCombat.started) {
                ++g_onlineStageStartup->abortAttempts;
                g_onlineStageStartup->abortAnnounced = g_onlineStageCombat.Publish(
                    *g_onlineStageStartup, netprobe::ArenaPhase::Aborted, std::max(0, wave.displayRemaining));
            } else g_onlineStageStartup->AnnounceAbort(wave.message.c_str());
        }
        ServiceOnlineStopReturn(now);
        return;
    }
    if (g_onlineStageResults && g_onlineStageResults->failed()) {
        // Keep the failure screen and its return action alive. Readiness false
        // tells the peer to leave its results flow without pretending that a
        // reward or the stage completed successfully.
        if (!g_onlineStageResultsFailureLogged) {
            RM_LOGW("online results: %s", g_onlineStageResults->failure().c_str());
            g_onlineStageResultsFailureLogged = true;
        }
        if (now >= wave.nextReady) {
            wave.nextReady = now + 1.0;
            netprobe::PublishArenaReadiness(false);
        }
        if (wave.isHost && g_onlineStageStartup && now >= g_onlineStageNextTerminalSnapshot) {
            g_onlineStageNextTerminalSnapshot = now + 1.0;
            g_onlineStageCombat.Publish(*g_onlineStageStartup, netprobe::ArenaPhase::Cleared, 0);
        }
        g_onlineStageResults->Tick(now);
        ServiceOnlineStageReturn(now);
        return;
    }
    const bool compatible = g->onlineHandshakeRunning &&
        netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
    if (!compatible) {
        if (g_onlineStageResults) {
            g_onlineStageResults->Tick(now);
            ServiceOnlineStageReturn(now);
            return;
        }
        if (wave.ownsMatch) StopOnlineStage("Connection or mod compatibility was lost.");
        else if (StopOnReloadPartnerLost()) return;
        else if (wave.exchangeArmed) wave = {};
        return;
    }
    if (OnlineStuckStep(now, host::RogueOnlineHostMatch())) return;  // the host's 20 s
    bool localHost = false;
    std::vector<rm::PlayerSpot> spots;
    const bool active = g_onlineStageCombat.started ||
        (g_onlineStageStartup && !g_onlineStageStartup->host && wave.displayPhase == 1);
    const bool preparing = !active && wave.displayPhase != 2;
    int missing = -1;
    const bool ready = OnlineWaveConditions(now, localHost, spots, preparing, preparing, nullptr, &missing);
    const auto showLoading = [&](int seat) {
        const auto line = "Waiting for P" + std::to_string(seat + 1) + " to finish loading.";
        if (wave.message == line) return;
        wave.message = line;
        g->toasts.Push(line);
        RM_LOGI("online startup: %s", line.c_str());
    };
    // A native unit can be missing before the first readiness exchange is even possible.
    if (preparing && missing >= 0 && localHost && host::RogueOnlineHostMatch()) {
        if (wave.missingGeneration != g->matchGeneration || wave.missingSince < 0) {
            wave.missingGeneration = g->matchGeneration;
            wave.missingSince = now;
        }
        if (now - wave.missingSince >= 3.0) showLoading(missing);
    } else wave.missingSince = -1.0;
    if (!wave.exchangeArmed) {
        if (!ready || (localHost && !host::RogueOnlineHostMatch()) || !netprobe::ArmArenaExchange(localHost)) return;
        wave.exchangeArmed = true;
        wave.isHost = localHost;
        wave.generation = g->matchGeneration;
        wave.armedAt = now;
        wave.ownsMatch = localHost;
        if (localHost) {
            director::BlockNativeSpawns(true);
            SetMercTimerFloor(60.0f);
            host::CancelEarlyOnlineGate();
            wave.message = "Preparing online Rogue stage: clear any remaining enemies.";
            g->toasts.Push(wave.message);
        }
    }
    if (ready && localHost != wave.isHost) {
        if (wave.ownsMatch) StopOnlineStage("Online host changed.");
        else wave = {};
        return;
    }
    auto exchange = netprobe::GetArenaExchangeStatus();
    if (!exchange.armed) {
        if (wave.ownsMatch) StopOnlineStage("Online exchange ended.");
        else wave = {};
        return;
    }
    if (!wave.isHost && !wave.ownsMatch && exchange.peerReady) {
        wave.ownsMatch = true;
        wave.message = "Preparing online Rogue stage: clear any remaining enemies.";
        director::BlockNativeSpawns(true);
        SetMercTimerFloor(60.0f);
        wave.nextReady = 0;
    }
    // A guest may be in an ordinary Duo match with another installed mod.
    // Listen for an explicitly armed host without changing gameplay or showing
    // a startup timeout if that host never asks for a Rogue arena.
    if (!wave.ownsMatch) return;
    if (!wave.isHost && exchange.hasSnapshot && !exchange.snapshotStale &&
        host::OnlineStageKey() != exchange.snapshot.stage) {
        StopOnlineStage("The host and guest loaded different stages.");
        return;
    }
    if (now >= wave.nextReady) {
        wave.nextReady = now + 1.0;
        netprobe::PublishArenaReadiness(ready && OnlineArenaOwnsMatch());
        // The Active snapshot can overtake the final preparation ACK. Keep
        // retransmitting it until the guest can advance its snapshot stream.
        if (wave.displayPhase == 1 || wave.displayPhase == 2) {
            const int peers = wave.isHost ? netprobe::GroupSize() - 1 : 1;
            for (int p = 0; p < peers; ++p) {
                netprobe::PeerScope select(p);
                const auto inventory = netprobe::GetInventoryExchangeStatus();
                if (!inventory.armed) continue;
                if (wave.isHost && inventory.snapshotAcknowledged >= 2) netprobe::SendInventorySnapshotAcknowledgement();
                if (!wave.isHost && inventory.snapshotAcknowledged < 2 && inventory.snapshotPending) netprobe::SendInventorySnapshot();
            }
        }
    }
    exchange = netprobe::GetArenaExchangeStatus();
    if (!g_onlineStageStartup) g_onlineStageStartup = std::make_unique<OnlineExperimentalStartup>();
    auto& startup = *g_onlineStageStartup;
    if (wave.isHost && !startup.bridge && OnlineTestStuckHolds()) return;
    if (!startup.bridge && !startup.epoch) {
        if (now - wave.armedAt > 120.0) { StopOnlineStage("Preparation timed out; enemy list or both players were not ready."); return; }
        if (!ready || !exchange.localReady || !exchange.peerReady) {
            if (wave.isHost && exchange.loadPeers > 1 && missing < 0 && now - wave.armedAt >= 3.0) {
                if (ready && exchange.localReady && exchange.loadingGuest >= 0) showLoading(exchange.loadingGuest);
                else if (ready && !exchange.localReady) showLoading(0);
            }
            return;
        }
        if (!wave.isHost && (!exchange.hasSnapshot || exchange.snapshotStale ||
                            exchange.snapshot.phase != netprobe::ArenaPhase::Preparing)) return;
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        auto epoch = static_cast<std::uint64_t>(counter.QuadPart) ^ (static_cast<std::uint64_t>(GetCurrentProcessId()) << 32);
        if (!epoch) epoch = 1;
        if (startup.Begin(now, epoch, OnlineContinueRestore(startup))) {
            // A deadline in the input hook also releases controls if game ticks stop.
            g_onlineStartupHoldDeadline = GetTickCount64() + 100000;
            // Back before a "?" stop settled after the save (the won arena's reward, or that arena itself): the stop is played
            // again, with its Credits. Those on their way to the very arena that starts here stay.
            if (g_onlineStopCredits.arena != wave.arenaNumber) g_onlineStopCredits = {};
            wave.message = netprobe::GroupSize() > 2 ? "Preparing team inventories." : "Preparing both players' inventories. Please wait.";
            RM_LOGI("online stage: preparing epoch=%llu", static_cast<unsigned long long>(startup.epoch));
        } else if (startup.epoch || startup.refused) {
            StopOnlineStage(startup.message.c_str());
            return;
        } else if (startup.message == "Local character, outfit or capabilities are unsupported.") {
            StopOnlineStage(startup.message.c_str());
            return;
        } else if (!startup.message.empty()) wave.message = startup.message;
    }
    if (!startup.bridge) return;
    if (g_onlineStageUiLost.exchange(false)) { StopOnlineStage("The online results screen was closed unexpectedly."); return; }
    if (!wave.isHost && wave.displayPhase == 2 && g_onlineStageIntermission) {
        (void)OnlineRestockGuns(startup);  // read before the next arena clears the view
        if (const auto next = netprobe::AdoptNextArena(startup.epoch)) {
            (void)OnlineRunCardSaveBeforeNext(now);  // SAVE AND LEAVE's save for this arena, if not made yet (2026-12-09)
            ContinueOnlineArena(startup, *next, now, OnlineSameMapRestock(startup));
            return;
        }
    }
    if (!g_onlineStageCombat.started && wave.displayPhase != 1 && wave.displayPhase != 2) {
        const auto deadline = g_onlineStartupHoldDeadline.load(std::memory_order_relaxed);
        if (!deadline || GetTickCount64() >= deadline) { StopOnlineStage("Inventory preparation timed out."); return; }
        if (!wave.isHost && exchange.hasSnapshot && !exchange.snapshotStale &&
            exchange.snapshot.phase == netprobe::ArenaPhase::Active) {
            if (startup.bridge->phase() != online_startup::Phase::GuestWaiting) {
                StopOnlineStage("The host started before the guest inventory was ready."); return;
            }
            if (!OnlineGuestActiveGridMatches(startup)) {
                StopOnlineStage("The guest's inventory could not be read as the arena started; the session changed."); return;
            }
            g_onlineStartupHoldDeadline = 0;
            wave.displayPhase = 1;
            wave.message = startup.wonStart ? "Back to your arena's reward." : "Online Rogue arena in progress.";
            if (!startup.wonStart) SayArenaBegan(wave.arenaNumber);  // the announcer on the guest's PC
            startup.CountDailyTry();          // DAILY FOR TWO: the guest's try, its first arena active
        } else {
            startup.Tick(now);
            if (startup.bridge->phase() == online_startup::Phase::Aborted) { StopOnlineStage(startup.message.c_str()); return; }
            if (wave.isHost && startup.bridge->phase() == online_startup::Phase::HostPrepared) {
                const bool kept = startup.bridge->VerifyPreparedInventory();  // a difference is repaired (N4 "repair")
                startup.ReportRepairs();
                if (!kept || !g_onlineStageCombat.Begin(startup, now)) {
                    StopOnlineStage(startup.bridge->phase() == online_startup::Phase::Aborted
                                        ? startup.bridge->error().c_str()
                                        : "The prepared inventory or arena could not be verified.");
                    return;
                }
                g_onlineStartupHoldDeadline = 0;
                g->toasts.Push(startup.wonStart ? "Back to your arena's reward." : "Online Rogue arena started.");
                startup.CountDailyTry();  // DAILY FOR TWO: the host's try, its combat begun
            }
        }
    }
    if (wave.isHost && g_onlineStageCombat.started && !g_onlineStageCombat.cleared) {
        g_onlineStageCombat.Tick(startup, now);
        if (g_onlineStageCombat.aborted) { StopOnlineStage(g_onlineStageCombat.error.c_str()); return; }
    }
    exchange = netprobe::GetArenaExchangeStatus();
    if (!wave.isHost && wave.displayPhase == 1) {
        // The host publishes Aborted and withdraws readiness in the same tick.
        // Preserve the fresh terminal frame before interpreting readiness=false
        // as a lost connection; stale or wrong-epoch frames remain invalid.
        if (netprobe::FreshGuestHostAbort(exchange, startup.epoch)) {
            wave.displayRemaining = static_cast<int>(exchange.snapshot.remaining);
            std::string reason = exchange.snapshot.playerDied ? online_survivors::WipeReason(exchange.snapshot.players) :
                "The host ended the Rogue arena (" + std::to_string(wave.displayRemaining) + " enemies remaining).";
            if (const char* leaving = OnlineRunCardLeaving(); leaving && !exchange.snapshot.playerDied) reason = leaving;  // SAVE AND LEAVE agreed
            StopOnlineStage(reason.c_str());
            return;
        }
        if (!exchange.hasSnapshot || exchange.snapshotStale || exchange.snapshot.epoch != startup.epoch || !exchange.peerReady) {
            StopOnlineStage("Online arena connection was lost."); return;
        }
        wave.displayRemaining = static_cast<int>(exchange.snapshot.remaining);
        if (exchange.snapshot.hud) {  // achievements: this player's own kills so far (the clear's snapshot has no HUD block)
            startup.guestOwnKills = static_cast<int>(exchange.snapshot.hud->seats[1].creditedKills);
            startup.guestOwnKillsEpoch = exchange.snapshot.epoch;
        }
        if (exchange.snapshot.phase == netprobe::ArenaPhase::Cleared) {
            wave.displayPhase = 2;
            wave.message = "Online Rogue arena cleared.";
        } else if (exchange.snapshot.phase != netprobe::ArenaPhase::Active) {
            StopOnlineStage("The host stopped the online arena."); return;
        }
    }
    const auto currentHud = netprobe::ActiveHud(exchange, startup.epoch, startup.stage);
    if (wave.combatHud && currentHud && currentHud->keys > wave.combatHud->keys &&
        currentHud->seats[wave.isHost ? 0 : 1].keysNeeded)
        PushLoot(0, KeyFoundCard(currentHud->keys), now);  // the chest card (the QoL Ideas workshop)
    wave.combatHud = currentHud;
    if (currentHud && wave.displayPhase == 1) SayChain(currentHud->seats[wave.isHost ? 0 : 1].offense.chain);  // this player's combos
    if (!currentHud) wave.hudSequence = 0;
    else if (wave.hudSequence != exchange.snapshot.sequence) {
        wave.hudSequence = exchange.snapshot.sequence;
        wave.hudReceivedAt = now;
    }
    wave.fallenSeats = wave.combatHud ? exchange.snapshot.fallenSeats : 0;
    // The drone view's (drone_view_drive.inc): the heartbeat's own, the clear's too (a player down stays down until the next arena).
    wave.downSeats = exchange.hasSnapshot && exchange.snapshot.epoch == startup.epoch ? exchange.snapshot.fallenSeats : 0;
    // Each player's max health share (their outfit's and perks'; a stop's Uroboros Strain, 2026-12-20): this PC sets its own player's, and the partner's
    // copy's, from the host's heartbeat while the arena runs (no stop block: the game's own).
    if (wave.displayPhase == 1 && currentHud)
        ApplyOnlineMaxHealth(currentHud->stop ? currentHud->stop->maxHealth : netprobe::ArenaStop{}.maxHealth,
                             startup.bridge ? startup.bridge->Session() : nullptr);
    // A "?" stop's moments on the guest's screen too (2026-12-20; the host's combat shows its own): Hunted's big one breaking
    // in (the arena map's own heavyweight, named from this PC's content as the host's run chose it), a timed fight's end.
    if (!wave.isHost) {
        static struct {
            std::uint64_t epoch = 0;
            bool hunter = false, timed = false, timeUp = false, hold = false;
            int left = 0;  // the clock's last tenths (a hold ends on time only held to the end)
        } seen;
        if (seen.epoch != startup.epoch) seen = {startup.epoch};
        if (currentHud && currentHud->stop) {
            const auto& st = *currentHud->stop;
            seen.timed = st.timeLimit > 0;
            seen.hold = st.fight == netprobe::ArenaStop::kHold;
            seen.left = st.timeLeftTenths;
            // Its banner, with its own name, since 2026-12-23 from the heartbeat's units block (DriveGuestTraits): the hunter is
            // one of the run's big ones now (rm::RunController::PickHunter), from another map too.
            if (st.hunterIn && !seen.hunter) {
                seen.hunter = true;
                RM_LOGI("online stop: guest: the host's hunter broke in");
            }
        }
        if (wave.displayPhase == 2 && seen.timed && !seen.timeUp) {
            seen.timeUp = true;
            // The Signal Flare's hold (2026-12-22, card E) ends on time only once held: the host's own notice; ended otherwise, none.
            if (!seen.hold) OnlinePickupNotice("TIME UP   FIGHT SURVIVED", now);
            else if (seen.left <= 10) OnlinePickupNotice("RING HELD   THE CHOPPER IS HERE", now);
            RM_LOGI("online stop: guest: the %s ended %s", seen.hold ? "hold" : "timed fight",
                    !seen.hold || seen.left <= 10 ? "on the host's time" : Fmt("with %.1f s left to hold (ended early)", seen.left / 10.0).c_str());
        }
    }
    const bool fighting = wave.displayPhase == 1 && !startup.wonStart;  // a won arena's reward coming back: nothing placed
    if ((wave.displayPhase == 1 || wave.displayPhase == 2) &&
        !g_onlineChests.Tick(startup, fighting, now)) {
        StopOnlineStage("A chest inventory receipt could not be verified.");
        return;
    }
    if (wave.displayPhase == 1 || wave.displayPhase == 2) g_onlineBonus.Tick(startup, fighting, now);
    if (wave.displayPhase == 1 || wave.displayPhase == 2) {
        DriveOnlineSupply(startup, fighting, now);  // the supply crates; the guest hears what its guns cost it
        KeepOnlineAscensionCurse(startup);          // ... and each seat's curses: this player's Cursed start one, kept
        DriveOnlineNemesis(startup, fighting, now);  // Nemesis' fight: the host's message, the guest's PC playing it
        DriveOnlineGunWire(startup, now);  // both players' element guns, the host's blasts and clouds on the guest's PC (G)
        ClearOnlineLeftoverDeath(startup, now);  // the arena over too: a kill broken off by the boss's death ends it
        if (wave.displayPhase == 2) HoldOnlineLeftovers(startup.epoch, startup.stage, wave.isHost, now);  // nothing left fights on
        else ReleaseOnlineLeftovers("the next arena started");  // a next arena on this map: the held ones move again
        if (fighting) {
            DriveOnlineStartAtGuns(startup, now);
            DriveOnlineExtraRockets(startup, now);
            KeepOnlineFight(startup, now);  // CONTINUE after a drop mid-fight: this player's health and bag as the fight goes
            TellOnlineBossWaits(startup, currentHud, now);
        }
        DriveCurseBlood(now);                                     // ... and this PC's player pays (Frailty, curse_toll.h)
    }
    if (!ServiceOnlineHeals(startup, exchange)) {
        StopOnlineStage("Healing could not be verified on its owner.");
        return;
    }
    if (wave.isHost && g_onlineStageCombat.cleared && now >= g_onlineStageNextTerminalSnapshot) {
        g_onlineStageNextTerminalSnapshot = now + 1.0;
        if (!g_onlineStageCombat.Publish(startup, netprobe::ArenaPhase::Cleared, 0)) {
            StopOnlineStage("The arena result could not be sent."); return;
        }
    }
    if (wave.displayPhase == 2) {
        exchange = netprobe::GetArenaExchangeStatus();
        if (!exchange.armed || !exchange.localReady || !exchange.peerReady || !exchange.hasSnapshot ||
            exchange.snapshotStale || exchange.snapshot.epoch != startup.epoch ||
            exchange.snapshot.phase != netprobe::ArenaPhase::Cleared) {
            if (g_onlineStageResults) {
                g_onlineStageResults->Tick(now);
                ServiceOnlineStageReturn(now);
                return;
            }
            StopOnlineStage("The other player disconnected during the arena results."); return;
        }
        // Both votes prove both owners settled their final chest before travel (and a supply crate's rounds being given).
        if (g_onlineChests.AwaitingDelivery() || OnlineSupplyGiving()) return;
        // Only the first host clear heartbeat can precede FinishArena. Guests
        // wait for its verified result before acknowledging a reward or travel.
        if (!wave.isHost && startup.checkpointArena != wave.arenaNumber) {
            if (!exchange.snapshot.result) return;
            if (!ServiceOnlineHeals(startup, exchange)) {
                StopOnlineStage("The final healing receipt could not be verified.");
                return;
            }
            CheckpointOnlineArena(startup, exchange);
            if (startup.checkpointArena != wave.arenaNumber) {
                StopOnlineStage("The arena result did not match this party.");
                return;
            }
        }
        if (!g_onlineStageResults) {
            g_onlineStageRewardGuard = std::make_unique<OnlineRewardGridGuardContext>(
                OnlineRewardGridGuardContext{startup.epoch, startup.generation, exchange.localSlot, exchange.peerSlot, wave.isHost});
            g_onlineStageRewardGrid = std::make_unique<online_stage::RewardGridDelivery>(
                startup.epoch, wave.isHost, MakeOnlineRewardGridCallbacks(g_onlineStageRewardGuard.get()));
            g_onlineStageResults = std::make_unique<online_stage::ResultsRuntime>(g_onlineStageUiHost, g_onlineStageRewardGrid->Bind());
            const auto* character = g->content->FindCharacter(startup.bridge->LocalCharacter());
            const std::string role = online_roster::PlayerLabel(startup.ownRunSeat);
            const std::string objective = online_maps::Name(exchange.snapshot.stage);
            g_onlineStageUiHost.ViewModel().SetArenaContext(g->content, character ? role + "  " + character->name : role,
                                                          wave.arenaNumber, objective, exchange.snapshot.stage, MapLookFought(), startup.sittingEpoch);
            g_onlineStageUiHost.ViewModel().SetUpgradeLines(OnlineUpgradeSections);  // an upgrade's lines, now -> after
            g_onlineStageUiHost.ViewModel().SetNewMaps([](int key) { return g && g->run && g->run->MapIsNew(key); });  // the vote's NEW tags
            g_onlineStageUiHost.ViewModel().SetHealth(LocalHealth);  // this PC's health in the shop (the QoL Ideas workshop)
            g_onlineStageUiHost.ViewModel().SetShopGuns(OnlineShopGuns);  // the shop's strip: this PC's guns and rounds (Refine shop)
            g_onlineStageUiHost.ViewModel().SetShort([] { voiceout::Say(rm::voices::Moment::Broke); });  // the Merchant: "you're short"
            g_onlineStageUiHost.ViewModel().SetAgainOffered(OnlineDailyHere(wave.isHost).empty(), startup.groupPlayers);
            bool begun = false;
            if (wave.isHost) {
                auto* session = startup.bridge->Session();
                auto* coordinator = startup.bridge->Coordinator();
                if (session) OnlineNoteRoundsAtClear(*session, startup.epoch, now);  // the Bet's rounds as the clear pays them
                begun = session && coordinator && g_onlineStageResults->BeginHost(
                    startup.epoch, exchange.localSlot, exchange.peerSlot, *session, *coordinator, g_onlineStageCombat.clearedAt);
            } else begun = g_onlineStageResults->BeginGuest(startup.epoch, exchange.localSlot, exchange.peerSlot);
            if (!begun) { StopOnlineStage("The arena results could not be opened."); return; }
            if (startup.groupPlayers > 2) {
                std::array<int, 4> faces{-1, -1, -1, -1};
                const auto group = netprobe::CurrentGroup();
                for (int i = 0; i < group.players; ++i) {
                    if (i == group.localRunSeat) continue;
                    const auto pick = GroupPick(group.seats[i]);
                    if (!pick.character.empty()) faces[i] = OutfitPortrait(pick.character, pick.skin);
                }
                g_onlineStageUiHost.ViewModel().SetGroupFaces(faces);
            }
            if (!startup.wonStart) BeginClearPose(now, true);  // this PC's player taunts first; the results open as it ends (clear_pose.h)
            if (wave.isHost && g_onlineStageCombat.Publish(startup, netprobe::ArenaPhase::Cleared, 0))
                exchange = netprobe::GetArenaExchangeStatus();
        }
        if (startup.groupPlayers >= 3 && !startup.wonStart) {
            if (startup.poseEpoch != startup.epoch) {
                startup.poseEpoch = startup.epoch;
                g_groupPoseUntil = GetTickCount64() + 5500;
                startup.posePoll = startup.posePublish = 0.0;
            }
            if (!ClearPoseHolding() && GetTickCount64() < g_groupPoseUntil.load() && now >= startup.posePoll) {
                const auto replies = online_sessions::GroupResponses(true, startup.epoch, startup.groupPlayers, startup.ownRunSeat,
                                                                      true, now >= startup.posePublish);
                startup.posePoll = now + 0.15;
                if (now >= startup.posePublish) startup.posePublish = now + 1.0;
                if (replies.Unanimous(startup.groupPlayers)) {
                    g_groupPoseUntil = 0;
                    RM_LOGI("online pose: all %d players finished", startup.groupPlayers);
                }
            }
        } else g_groupPoseUntil = 0;
        CheckpointOnlineArena(startup, exchange);
        OnlineRunCardSaveWon(now);  // the run saved as the arena is won, each PC's bag before its reward (online_save_mark.h)
        if (exchange.snapshot.result && g_onlineStageUiHost.ViewModel().ShowClear(startup.epoch, netprobe::ClearFor(*exchange.snapshot.result, wave.isHost, exchange.snapshot.players))) {
            g_onlineStageUiHost.RequestRefresh();
            // The stage's end as solo's (2026-12-21): this PC's own achievements from recording the arena (just above), and the
            // host's numbers in the log once a clear.
            nativemenu::StageClear mine;
            if (const auto* got = g->run->OnlineArenaAchievements(startup.firstEpoch, wave.arenaNumber))
                AddAchievementLines(mine, *g->run, *got);  // none when this arena's record has not gone in (a retry, START AT)
            if (!mine.did.empty()) g_onlineStageUiHost.ViewModel().AddClearLines(startup.epoch, mine.did);
            if (const auto& d = exchange.snapshot.result->detail) {
                RM_LOGI("online stage clear: %s: arena %d, best chain %u, hits %u, deaths %u, contract %s%s, %zu achievement lines",
                        wave.isHost ? "host" : "guest", wave.arenaNumber, d->bestChain, d->hits, d->deaths,
                        d->contract == 1 ? "melee" : d->contract == 2 ? "no hit" : d->contract == netprobe::kBetDetail ? "none, the bet"
                        : d->contract == netprobe::kRuleDetail ? (d->contractTarget == 1 ? "none, the knife's rule" : "none, the handguns' rule")
                        : d->contract == netprobe::kFlareDetail ? (d->contractTarget == 1 ? "none, the flare's ring" : "none, the flare's crate") : "none",
                        d->contract == netprobe::kBetDetail ? Fmt(" (%u rounds kept, %u Naira)", d->contractTarget, d->contractNaira).c_str()
                        : d->contract == netprobe::kRuleDetail ? Fmt(" (%s, %u Naira)", d->contractDone ? "passed" : "failed", d->contractNaira).c_str()
                        : d->contract == netprobe::kFlareDetail
                            ? (d->contractTarget == 3 ? " (it never stood)" : d->contractDone ? (d->contractPick ? " (done, its pick next)" : " (done)") : " (missed)")
                        : d->contract ? (d->contractDone ? " (met)" : " (failed)") : "",
                        mine.did.size());
            } else {
                RM_LOGW("online stage clear: %s: arena %d: the host's clear has no details (an older build?)",
                        wave.isHost ? "host" : "guest", wave.arenaNumber);
            }
            // The announcer on both PCs, once a clear: its words, an S or S+ after them (the run's win comes with its end).
            const auto& r = *exchange.snapshot.result;
            if (!startup.wonStart) SayCleared(false, r.rating == rm::Rating::S, r.score && r.score->plus);
        }
        // Until the host confirms the reward save, a guest's previous part may be the only one
        // matching the host. Do not process reward choices or allow a second save to rotate it out.
        if (wave.isHost && !OnlineRewardCheckpointReady(now)) return;
        // Reward revisions 2/3 are per guest. Once an owner has been paid, its stream belongs to the shop.
        const int owners = wave.isHost ? netprobe::GroupSize() : 2;
        for (int seat = 1; seat < owners && !g_onlineStageResults->finished(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            if (!g_onlineStageResults->ShopReady(seat) && !g_onlineStageRewardGrid->Tick(now)) {
                g_onlineStageResults->Stop("REWARD INVENTORY COULD NOT BE VERIFIED");
                netprobe::PublishArenaReadiness(false);
                return;
            }
        }
        const bool pair = startup.groupPlayers == 2;
        const bool readyBefore[] = {pair && wave.isHost && g_onlineStageResults->ShopReady(0),
                                    pair && g_onlineStageResults->ShopReady(1)};
        g_onlineStageResults->Tick(now);
        // Compare the host's confirmed delivery with the guest's accepted choice once, never on a retry.
        for (int seat = wave.isHost ? 0 : 1; pair && seat < 2; ++seat) {
            if (readyBefore[seat] || !g_onlineStageResults->ShopReady(seat)) continue;
            RM_LOGI("online pair: epoch=%llu arena=%d %s P%d reward=%s", static_cast<unsigned long long>(startup.epoch),
                    wave.arenaNumber, wave.isHost ? "host" : "guest", seat + 1, g_onlineStageResults->PairSelection(seat).c_str());
        }
        {   // The run won (both players cleared the final arena): the announcer's line once, on both PCs.
            static std::uint64_t wonSaid = 0;
            if (g_onlineStageResults->finished() && wonSaid != startup.epoch) {
                wonSaid = startup.epoch;
                voiceout::Say(rm::voices::Moment::Won, 0, false, true);
            }
        }
        {   // A named gun among this machine's reward choices (2026-12-11): once an offer, on the machine that shows it. Which
            // named guns can come online, once a game (from this machine's content: the same on both).
            static bool toldPool = false;
            if (!toldPool && g->content) {
                toldPool = true;
                std::string in, hostOnly, solo;
                for (const rm::NamedWeaponDef& n : g->content->named_weapons()) {
                    if (n.custom) continue;  // a player's own gun: never offered online
                    std::string& to = rm::NamedWorksOnline(*g->content, n, 1) ? in : rm::NamedWorksOnline(*g->content, n, 0) ? hostOnly : solo;
                    to += (to.empty() ? "" : ", ") + n.id + (n.needs_mod ? " (pack)" : "");
                }
                // Since 2026-12-28 (desk next-things-for-online, G): pack guns to a player whose own PC has the pack.
                RM_LOGI("online reward: named guns online: %s; the host's player only: %s; solo only: %s; a pack's only to a player whose PC has it",
                        in.empty() ? "none" : in.c_str(), hostOnly.empty() ? "none" : hostOnly.c_str(), solo.empty() ? "none" : solo.c_str());
            }
            static std::uint64_t toldOffer = 0;
            const auto [offer, named] = g_onlineStageUiHost.ViewModel().NamedOffers();
            if (offer && offer != toldOffer && !named.empty()) {
                toldOffer = offer;
                RM_LOGI("online reward: a named gun among your choices: %s", named.c_str());
            }
        }
        {   // M11b A2: a reward whose items could not be written went to its owner's storage or the Naira; once each in the log.
            static std::uint64_t toldEpoch = 0;
            static std::array<bool, 4> told{};
            if (toldEpoch != startup.epoch) { toldEpoch = startup.epoch; told = {}; }
            for (int seat = 0; seat < owners; ++seat) {
                if (told[static_cast<std::size_t>(seat)] || !g_onlineStageResults->PaidAsNaira(seat)) continue;
                told[static_cast<std::size_t>(seat)] = true;
                RM_LOGW("online reward: seat %d's reward items could not be written; to its storage (Naira when that is full), the results go on", seat);
                if (seat == 0) g->toasts.Push("Your reward could not be placed: it goes to your storage, or is paid in Naira");
            }
        }
        if (g_onlineStageResults->finished() || g_onlineStageResults->leaveRequested()) SettleOnlineProfile();
        if (g_onlineStageResults->finished()) ServiceOnlineRunEnd();  // solo's run end once this PC has banked (2026-12-21)
        if (ServiceOnlineStageReturn(now)) return;
        std::array<bool, 4> shopReady{};
        for (int seat = 0; seat < owners; ++seat) shopReady[seat] = g_onlineStageResults->ShopReady(seat);
        if (std::any_of(shopReady.begin(), shopReady.end(), [](bool ready) { return ready; })) {
            if (!g_onlineStageIntermission) {
                auto* session = wave.isHost ? startup.bridge->Session() : nullptr;
                if (wave.isHost && !session) { StopOnlineStage("The Rogue run is unavailable."); return; }
                g_onlineStageIntermission = std::make_unique<OnlineStageIntermission>(
                    startup.epoch, startup.generation, exchange.localSlot, exchange.peerSlot, session, startup.stage,
                    startup.heals, startup.firstEpoch);
                RM_LOGI("online intermission: first shop owner ready (P1=%d P2=%d P3=%d P4=%d)", shopReady[0], shopReady[1], shopReady[2], shopReady[3]);
            }
            // The rocket launcher back in this PC's bag at the clear, as solo's (desk next-things-for-online, G, 2026-12-28).
            g_onlineStageIntermission->RestockAtClear(shopReady[wave.isHost ? 0 : 1], g_onlineChests.AwaitingDelivery(),
                                                      g_onlineStageResults->finished());
            if (!g_onlineStageIntermission->Tick(now, shopReady)) {
                g_onlineStageResults->Stop("THE ONLINE SHOP OR ROUTE VOTE COULD NOT CONTINUE");
                netprobe::PublishArenaReadiness(false);
                return;
            }
            auto* session = wave.isHost ? startup.bridge->Session() : nullptr;
            if (!wave.isHost) {
                const auto view = netprobe::LatestIntermissionView();
                const bool chosen = view && view->epoch == startup.epoch && view->phase == online_intermission::Phase::Chosen;
                // The next arena's new enemies (2026-12-23, desk new-enemies-online): loaded with it here as on the host; the same map
                // again loads again for them, as the host decides from the same view (online_new_enemies::NeedsLoad).
                if (chosen && view->extras && online_maps::Supported(view->destination)) SetOnlineNextExtras(startup.epoch, view->destination, *view->extras);
                const bool reload = chosen && view->extras && online_new_enemies::NeedsLoad(*g->content, *view->extras, view->destination);
                if (!g_onlineChests.AwaitingDelivery() && chosen && (view->destination != startup.stage || exchange.snapshot.NeedsPlayerReset() || reload)) {
                    if (reload && view->destination == startup.stage && !exchange.snapshot.fallenSeats) {
                        static std::uint64_t told = 0;
                        if (std::exchange(told, startup.epoch) != startup.epoch)
                            RM_LOGI("online new enemies: guest: %s again, loaded again for the next arena's new enemies", online_maps::Name(startup.stage));
                    }
                    // A Nightmare's traits with the stage (NIGHTMARE online, 2026-12-23): what loads with it (OnlineNightmareLoads).
                    NoteOnlineNightmareTravel(view->destination, view->destinationTraits);
                    BeginOnlineMapRematch(startup, view->destination, now);
                }
            }
            if (session && session->ResolvedRouteVote() && !g_onlineChests.AwaitingDelivery()) {
                const int stage = session->controller()->PlannedMapKey();
                // The next arena's new enemies (2026-12-23): its view's extras, loaded with it on both PCs; the same map again loads
                // again for them (the guest decides it from the same view).
                const online_new_enemies::Extras extras = online_new_enemies::Planned(*g->content, *session->controller());
                if (online_maps::Supported(stage)) SetOnlineNextExtras(startup.epoch, stage, extras);
                const bool reload = online_new_enemies::NeedsLoad(*g->content, extras, stage);
                if (reload && stage == startup.stage && !exchange.snapshot.fallenSeats) {
                    static std::uint64_t told = 0;
                    if (std::exchange(told, startup.epoch) != startup.epoch)
                        RM_LOGI("online new enemies: host: %s again, loaded again for the next arena's new enemies", online_maps::Name(stage));
                }
                // Keep the loaded arena, actors, HP, equipment and native Steam session.
                // The core advances its route, RNG, quota and director normally.
                bool hostRole = false;
                std::vector<rm::PlayerSpot> players;
                if (stage != startup.stage || exchange.snapshot.NeedsPlayerReset() || reload) {
                    NoteOnlineNightmareTravel(stage, online_nightmare::TraitMask(session->controller()->PlannedNightmareTraits()));
                    BeginOnlineMapRematch(startup, stage, now);
                    return;
                }
                if (startup.epoch == UINT64_MAX) {
                    StopOnlineStage("The next arena could not be identified.");
                    return;
                }
                if (!startup.routeChosenAt) startup.routeChosenAt = now;
                // Even START AT and a pair past the save grace period need an ordered choice on
                // every link. TickHost above retries any held view without changing epochs.
                if (!netprobe::CanPublishNextArena(startup.epoch, stage, session->Seats())) {
                    if (now - *startup.routeChosenAt > 20.0)
                        StopOnlineStage("The next arena choice could not reach every player.");
                    return;
                }
                auto actors = g_onlineStageCombat.context;
                if (!OnlineWaveConditions(now, hostRole, players) || !hostRole ||
                    !g_onlineStageCombat.Actors(exchange, actors) ||
                    actors.actors != g_onlineStageCombat.context.actors ||
                    engine::LocalPlayer() != startup.owner || !startup.ExistingOpponentsCleared()) {
                    if (now - *startup.routeChosenAt > 20.0)
                        StopOnlineStage("The previous arena or its living players did not settle after the vote.");
                    return;
                }
                // SAVE AND LEAVE (2026-12-09): the run kept for this next arena on both machines, the guest's part first.
                if (!OnlineRunCardSaveBeforeNext(now)) return;
                auto restock = OnlineSameMapRestock(startup);
                ReadyOnlineBingoHost(*session);  // Project Bingo's part of it in memory here, or the arena goes plain
                const auto advanced = session->BeginNextArena(stage, now);
                if (!advanced.ok()) {
                    StopOnlineStage(advanced.message.c_str());
                    return;
                }
                const auto budget = static_cast<std::uint32_t>(session->remaining());
                netprobe::ArenaSnapshot next{startup.epoch + 1, 1, budget, budget, netprobe::ArenaPhase::Preparing, startup.stage};
                next.look = session->ArenaLook();
                if (!netprobe::PublishNextArena(next)) {
                    StopOnlineStage("The next arena could not be announced to the other player.");
                    return;
                }
                ContinueOnlineArena(startup, next, now, std::move(restock));
            }
        }
    }
}
