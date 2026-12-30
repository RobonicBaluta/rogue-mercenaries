// The RUN card and the STUCK? card online (the user's picks in the Online: What's Next workshop, 2026-12-09: q-wayout "next",
// N2 "agree": "MOVE ME works for each player alone, since it only moves you. END THIS ARENA and SAVE AND LEAVE ask the
// partner with a card on their screen: HOLD A TO AGREE. STUCK? shows on both screens."). Included in mod.cpp after
// online_stage_engine_runtime.inc. The rules and the wire are online_run_card.h's; here the game's side: the card's rows, each
// machine's message about three times a second, the host carrying out what both agreed on (END THIS ARENA the cut way, SAVE
// AND LEAVE through the stopped arena's way back with the run kept), the STUCK? watch of the team on the host, the cards on
// both screens and their holds. Each step says so in adapter.log on both machines ("online run card:", "online stuck:").

namespace orc = online_runcard;

std::uintptr_t OnlinePartnerUnit();  // below (the partner's player on this machine)

struct OnlineRunCard {
    std::uint64_t epoch = 0;  // the arena these are of: a new one starts them over
    int generation = -1;
    bool host = false;
    std::uint32_t sequence = 0;
    double nextSend = 0.0;
    double refreshAt = 0.0;
    struct Link {
        std::optional<orc::Message> peer;
        double heardAt = -1.0;
    };
    std::array<Link, 3> links{};
    int peers = 1;
    double Oldest() const {
        double at = links[0].heardAt;
        for (int p = 1; p < peers; ++p) at = std::min(at, links[p].heardAt);
        return at;
    }
    int CommonMark() const {
        std::array<int, 3> marks{};
        for (int p = 0; p < peers; ++p)
            if (links[p].peer) marks[p] = links[p].peer->kept;
        return orc::CommonSaveMark(marks, peers);
    }
    double viewAt = -1.0;  // the guest's: when the host's view last changed (its seconds count down from there)
    orc::HostDesk hostDesk;
    orc::GuestDesk guestDesk;
    orc::AskView seen;                 // the question as this machine last saw it
    std::uint32_t toldAsk = 0;         // the guest's: its own ask whose fate was last said
    bool endAgreed = false, endTold = false;
    // The partner's agree card (A held agrees, B says no) and the asker's waiting card.
    std::uint16_t cardSerial = 0;
    std::uint16_t answered = 0;
    orc::ButtonHold agree;
    orc::ButtonPress refuse;
    float agreeHeld = 0.0f;
    bool cardShowing = false;
    double cardLeft = 0.0;
    // The STUCK? watch (the host's) and each machine's card.
    runcard::StuckWatch watch;
    double stuckRead = 0.0;
    std::uint8_t stuckKind = 0, stuckSerial = 0;
    double stuckAt = -1.0;  // the host's: when its newest card came
    orc::StuckSeen stuckSeen;
    std::uint8_t stuckCard = 0;  // the card shown here (its serial; 0 none)
    double stuckCardAt = 0.0;
    std::uint8_t stuckCardKind = 0;
    bool stuckShowing = false;
    orc::ButtonHold stuckY, stuckX;
    std::array<float, 2> stuckHeld{};
    // MOVE ME: this player's move checked here after 1.5 s, the partner's seen here after 2 s.
    std::uint8_t moveSerial = 0;
    std::array<float, 3> movedTo{};
    double movedAt = -1.0;
    std::uint8_t peerMove = 0;
    std::array<float, 3> peerMoveTo{};
    double peerMoveAt = -1.0;
    // SAVE AND LEAVE agreed: when this machine leaves.
    std::uint16_t leaveSerial = 0;
    double leaveAt = -1.0;
    bool pad = true;
};
OnlineRunCard g_orc;
constexpr double kOrcSendSeconds = 0.33;
constexpr double kOrcStaleSeconds = 3.0;  // the partner's machine not heard this long: gone, for the question
constexpr int kOrcMySeatHost = 0, kOrcMySeatGuest = 1;
constexpr const char* kOrcLeaveReason = "SAVE AND LEAVE: everyone agreed. The run is saved for CONTINUE ONLINE RUN.";
std::uint64_t g_orcSavedEpoch = 0;       // the arena this machine's save for the next arena on this map was made after
std::uint64_t g_orcSaveFailEpoch = 0;    // ... or failed after (said once)
double g_orcSaveWaitSince = -1.0;        // the host's wait for the guest's save
int g_orcLeavingGeneration = -1;         // SAVE AND LEAVE agreed in this match (both machines stop with its reason)

int OrcMySeat() { return g_orc.host ? kOrcMySeatHost : kOrcMySeatGuest; }

// The message runs while an online arena runs or its results show, on this match's stage.
bool OnlineRunCardChannel() {
    const auto& wave = g->onlineWave;
    return g_onlineStageStartup && g_onlineStageStartup->bridge && g_onlineStageStartup->epoch && !g_onlineMapRematch &&
           OnlineArenaOwnsMatch() && g_onlineStageStartup->generation == g->matchGeneration &&
           (wave.displayPhase == 1 || wave.displayPhase == 2);
}

// The card's rows work: an online arena runs (the host's combat on), nothing agreed to leave.
bool OnlineRunCardOn() {
    if (!g || !OnlineRunCardChannel() || g->onlineWave.displayPhase != 1 || g_orcLeavingGeneration == g->matchGeneration) return false;
    if (g->onlineWave.isHost) return g_onlineStageCombat.started && !g_onlineStageCombat.cleared && !g_onlineStageCombat.aborted;
    return true;
}

const char* OnlineRunCardLeaving() {
    return g && g_orcLeavingGeneration == g->matchGeneration ? kOrcLeaveReason : nullptr;
}

std::string OrcPartnerName() {
    if (g_onlineStageStartup && g_onlineStageStartup->groupPlayers > 2) return "Your team";
    const std::string id = g_onlineStageStartup && g_onlineStageStartup->bridge ? g_onlineStageStartup->bridge->PeerCharacter()
                                                                                  : std::string();
    const rm::CharacterDef* def = id.empty() ? nullptr : g->content->FindCharacter(id);
    return orc::ShortName(def ? def->name : std::string());
}

// Where CONTINUE ONLINE RUN goes on from on this machine's save of the run, as its mark (online_save_mark.h; 0: none, or not
// this run's).
int OrcKeptMark() {
    if (!g_onlineStageStartup || !g->run) return 0;
    const auto& startup = *g_onlineStageStartup;
    if (!startup.continuationQueued || startup.confirmedWipe || !startup.firstEpoch ||
        (startup.groupPlayers > 2 && !g_onlineProfileWrites.empty())) return 0;
    const auto& cp = g->run->profile().online_run;
    if (!cp || cp->first_epoch != startup.firstEpoch || cp->own.empty()) return 0;
    return OnlineSaveMark(cp->own);
}

bool OrcPeerFresh(double now) { return g_orc.Oldest() >= 0.0 && now - g_orc.Oldest() <= kOrcStaleSeconds; }

// Seconds until END THIS ARENA opens: a minute with no kill by either player (the host's run), as offline; in the Signal Flare's
// hold also a minute with nobody in its ring (its enemies keep coming: ended, it gives no crate), as solo's EndArenaWait.
int OrcEndWait(double now) {
    if (!g_orc.host) return g_orc.guestDesk.Seen() ? g_orc.guestDesk.View().endWait : static_cast<int>(runcard::kEndArenaSeconds);
    auto* session = g_onlineStageStartup && g_onlineStageStartup->bridge ? g_onlineStageStartup->bridge->Session() : nullptr;
    const auto* run = session ? session->controller() : nullptr;
    if (run == nullptr || run->state().arenas.empty()) return static_cast<int>(runcard::kEndArenaSeconds);
    const auto& a = run->state().arenas.back();
    const int noKill = runcard::EndArenaWait(now, std::max(a.start_time, a.last_kill_time));
    const double ringIdle = OnlineFlareRingIdleSince();
    if (ringIdle < 0.0) return noKill;
    return std::min(noKill, runcard::EndArenaWait(now, std::max(a.start_time, ringIdle)));
}

// What the card and the rows read now.
struct OrcCard {
    bool fresh = false;
    int endWait = 60;
    int mine = 0, theirs = 0;
    bool saveOpen = false;
    orc::AskView q;
    bool waiting = false, myAsk = false;
    double left = 0.0;
};
OrcCard OrcRead(double now) {
    OrcCard s;
    s.fresh = OrcPeerFresh(now);
    s.endWait = OrcEndWait(now);
    s.mine = OrcKeptMark();
    s.theirs = g_orc.CommonMark();
    s.saveOpen = s.mine > 0 && s.mine == s.theirs;
    s.q = g_orc.seen;
    s.waiting = s.q.status == orc::Status::Waiting;
    s.myAsk = g_orc.host ? g_orc.hostDesk.WaitingForTeam() : g_orc.guestDesk.WaitingForTeam();
    if (g_orc.host) s.left = g_orc.hostDesk.Left(now);
    else if (s.waiting) s.left = std::max(0.0, g_orc.guestDesk.View().leftTenths / 10.0 - (now - g_orc.viewAt));
    else if (s.myAsk) s.left = orc::kAnswerSeconds;  // the guest's ask on its way to the host
    return s;
}

// ---- Asking ---------------------------------------------------------------------------------------------------------------

// This player asks for `kind` (the RUN card, or the STUCK? card's X with `viaStuck`). True when it was asked (or agreed: the
// partner had asked the same); the toast says why not.
bool OrcAsk(orc::Kind kind, bool viaStuck, double now, const char* from) {
    const OrcCard s = OrcRead(now);
    const std::string partner = OrcPartnerName();
    const int arena = g->onlineWave.arenaNumber;
    if (!s.fresh) {
        g->toasts.Push(partner + "'s machine is not answering");
        RM_LOGW("online run card: %s from %s not asked (arena %d): the partner's machine is not heard", orc::KindName(kind), from, arena);
        return false;
    }
    const bool joins = s.waiting && !s.myAsk && g_orc.answered != s.q.serial && s.q.kind == kind;
    bool allowed = kind == orc::Kind::EndArena ? s.endWait == 0 || viaStuck : s.saveOpen;
    if (!joins) {
        if (s.waiting || s.myAsk) {
            g->toasts.Push(s.myAsk ? "Asked already: waiting for " + partner : partner + " asked first: answer their card");
            return false;
        }
        if (!allowed) return false;
    } else {
        allowed = true;
    }
    if (g_orc.host) {
        const orc::Taken taken = g_orc.hostDesk.AskLocal(kind, now, allowed);
        RM_LOGI("online run card: %s asked from %s (arena %d, %d enemies left): %s", orc::KindName(kind), from, arena,
                g->onlineWave.displayRemaining, orc::TakenName(taken));
        g_orc.nextSend = 0.0;
        if (g_orc.hostDesk.WaitingForTeam()) g_orc.cardShowing = false;
        return taken == orc::Taken::Opened || taken == orc::Taken::Joined || taken == orc::Taken::Already;
    }
    g_orc.guestDesk.Ask(kind, viaStuck);
    if (joins) g_orc.cardShowing = false;
    g_orc.nextSend = 0.0;
    RM_LOGI("online run card: %s asked from %s (arena %d, %d enemies left): sent to the host%s", orc::KindName(kind), from, arena,
            g->onlineWave.displayRemaining, joins ? " (joined the same request)" : "");
    return true;
}

// This player answers the partner's question.
void OrcAnswer(std::uint16_t serial, bool agree, double now) {
    g_orc.answered = serial;
    if (g_orc.host) (void)g_orc.hostDesk.AnswerLocal(serial, agree, now);
    else g_orc.guestDesk.Answer(serial, agree);
    g_orc.nextSend = 0.0;
    RM_LOGI("online run card: answered %s's %s: %s", OrcPartnerName().c_str(), orc::KindName(g_orc.seen.kind),
            agree ? "agreed (A held)" : "no (B)");
}

// MOVE ME online: only this player, on this machine, to the map's nearest clear spawn point (as offline); its partner's copy
// follows over the network, and the partner's machine checks that it did.
bool OrcMoveMe(const char* from, double now) {
    const rm::MapDef* map = g_onlineStageStartup ? g->content->FindMapByStage(g_onlineStageStartup->stage) : nullptr;
    float to[3] = {};
    if (map == nullptr || !MoveMe(-1, from, map, to)) {
        g->toasts.Push("No clear spot found: try END THIS ARENA");
        RM_LOGW("online run card: MOVE ME (%s): %s", from, map == nullptr ? "no map for this online stage" : "no move");
        return false;
    }
    g_orc.moveSerial = static_cast<std::uint8_t>(g_orc.moveSerial == 255 ? 1 : g_orc.moveSerial + 1);
    g_orc.movedTo = {to[0], to[1], to[2]};
    g_orc.movedAt = now;
    g_orc.nextSend = 0.0;
    RM_LOGI("online run card: MOVE ME (%s): this player to %.0f %.0f %.0f on %s (move %u); the partner's machine checks it there", from,
            to[0], to[1], to[2], online_maps::Name(g_onlineStageStartup->stage), static_cast<unsigned>(g_orc.moveSerial));
    return true;
}

// ---- The host carries out what both agreed on ----------------------------------------------------------------------------

// END THIS ARENA agreed: the arena ends the cut way (HostSession::CutArena: the kills pay, no clear bonus, a C, a boss left
// standing not beaten), as CountDeath's clear goes on from there (the Cleared frame, the results on both machines); the
// enemies left standing go down by the game's own death, counting for nothing, so the next arena on this map can start.
bool CutOnlineArena(OnlineExperimentalStartup& startup, double now) {
    auto& combat = g_onlineStageCombat;
    auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
    const int arena = g->onlineWave.arenaNumber;
    if (!combat.started || combat.aborted || combat.cleared || !combat.tracker || session == nullptr || !session->active()) {
        RM_LOGW("online run card: END THIS ARENA agreed, but arena %d is not running here", arena);
        return false;
    }
    combat.ObserveFalls(*session, now);
    if (combat.falls.Wiped()) {
        RM_LOGW("online run card: END THIS ARENA agreed, but all players are down: the arena goes its own way");
        return false;
    }
    const int standing = session->remaining();
    if (!session->CutArena()) return false;
    std::uint8_t incapacitated = 0;  // as CountDeath's clear: a player at zero health goes into the next arena's recovery
    for (int seat = 0; seat < combat.context.players; ++seat) {
        const auto hp = engine::ReadHp(combat.context.actors[static_cast<std::size_t>(seat)].object);
        if (hp && hp->max > 0 && hp->hp <= 0) incapacitated |= static_cast<std::uint8_t>(1u << seat);
    }
    combat.clearRecovery = incapacitated;
    if (!combat.Publish(startup, netprobe::ArenaPhase::Cleared, 0)) {
        combat.Stop(startup, "The arena's end could not be confirmed.");
        return false;
    }
    combat.cleared = true;
    combat.clearedAt = now;
    g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
    g->onlineWave.displayPhase = 2;
    g->onlineWave.displayRemaining = 0;
    g->onlineWave.message = "Online Rogue arena ended (END THIS ARENA).";
    int downed = 0;
    for (const auto& [unit, enemy] : combat.tracker->live()) {
        (void)enemy;
        if (const auto hp = engine::ReadHp(unit); hp && hp->hp > 0 && director::Kill(unit)) ++downed;
    }
    OnlinePickupNotice("ARENA ENDED   NO CLEAR BONUS", now);
    RM_LOGI("online run card: END THIS ARENA agreed: arena %d ended (the kills pay, no clear bonus, a C), %d enemies left standing, "
            "%d put down",
            arena, standing, downed);
    return true;
}

// ---- SAVE AND LEAVE's save between arenas on one map ---------------------------------------------------------------------

// Each machine's part of the run for the next arena on this map (SaveOnlineContinuation, as a map travel saves it), so SAVE
// AND LEAVE in that arena keeps the run for CONTINUE ONLINE RUN to start it again (M11b B9). The guest's first, as a map
// travel's (a host's save ahead of its guest's could not go on, 2026-11-30).
void OrcSaveSameMap(OnlineExperimentalStartup& startup, const char* who) {
    OnlineMapGear gear;
    const char* why = nullptr;
    const int next = g->onlineWave.arenaNumber + 1;
    if (!gear.Capture(startup.owner, false, &why)) {
        if (g_orcSaveFailEpoch != startup.epoch) {
            g_orcSaveFailEpoch = startup.epoch;
            RM_LOGW("online run card: this player's save for arena %d (%s) could not be made yet: %s", next, who, why ? why : "no capture");
        }
        return;
    }
    gear.Restock(OnlineRestockGuns(startup));  // the next arena's bag, as a map travel saves it
    SaveOnlineContinuation(startup, gear, startup.stage);
    g_orcSavedEpoch = startup.epoch;
    RM_LOGI("online run card: SAVE AND LEAVE's save: %s, arena %d on %s next", who, next, online_maps::Name(startup.stage));
}

// On the same map the host writes last. Groups wait for all durable marks before NextArena.
// Pairs retain the original four-second fallback.
bool OnlineRunCardSaveBeforeNext(double now) {
    if (!g_onlineStageStartup || !g->run) return true;
    auto& startup = *g_onlineStageStartup;
    if (!startup.bridge || !startup.firstEpoch || startup.confirmedWipe || startup.startAt > 1) return true;
    const int next = g->onlineWave.arenaNumber + 1 + g_onlineStopArenas;  // as SaveOnlineContinuation numbers it
    const int guests = g_orc.epoch == startup.epoch && g_orc.host && g_orc.peers == startup.groupPlayers - 1 ? g_orc.CommonMark() : 0;
    if (startup.host && startup.groupPlayers > 2) {
        if (g_orcSaveWaitSince < 0.0) g_orcSaveWaitSince = now;
        const auto step = orc::GroupSaveStep(next, guests, OrcKeptMark(), g_orcSavedEpoch == startup.epoch, now - g_orcSaveWaitSince);
        if (step == orc::SaveStep::WriteHost) OrcSaveSameMap(startup, "the host's, after every guest's");
        if (step == orc::SaveStep::Stop) {
            RM_LOGW("online run card: group saves did not reach arena %d (host %d, guests %d)", next, OrcKeptMark(), guests);
            StopOnlineStage("Could not confirm every player's save for the next arena.");
            return false;
        }
        return step == orc::SaveStep::Ready;
    }
    if (g_orcSavedEpoch == startup.epoch) return true;
    const auto& cp = g->run->profile().online_run;
    if (!cp || cp->first_epoch != startup.firstEpoch) return true;
    if (startup.host) {
        const bool guestSaved = guests == next;
        if (!guestSaved) {
            if (g_orcSaveWaitSince < 0.0) {
                g_orcSaveWaitSince = now;
                RM_LOGI("online run card: arena %d waits for the guest's save before the host's", next);
            }
            if (now - g_orcSaveWaitSince < 4.0) return false;
            RM_LOGW("online run card: the guest's save for arena %d was not heard of in 4 s; the host saves its own anyway", next);
        }
        OrcSaveSameMap(startup, guestSaved ? "the host's, after the guest's" : "the host's, the guest's not heard of");
        g_orcSavedEpoch = startup.epoch;  // once (a failed capture is said, and the arena goes on)
        return true;
    }
    OrcSaveSameMap(startup, "the guest's, as the next arena comes");
    return true;
}

// ---- The run saved as each arena is won (the Online: what broke workshop, 2026-12-20) --------------------------------------

// Until then only the next arena's start saved the run, so a drop on the results lost it (20 Dec 16:47: the session closed 4 s
// after arena 1's clear, the run was banked at one arena). Now both PCs save at the clear, where a rejoin comes back to the
// same reward cards: the host takes its session as it stands before either reward is taken, each PC its own bag before its own
// reward, the guest writes first, and the host once the guest's message says it has the same save (a host ahead of its guest
// could not go on; a guest ahead keeps the part before, 2026-11-30).
struct OrcWonSave {
    std::uint64_t epoch = 0;
    double since = 0.0;
    std::string session;  // the host's run (HostSession::SaveCleared)
    std::optional<OnlineProfileWrite::Continuation> part;
    bool done = false;    // written, or nothing to save here
    bool released = false;  // once the shared reward checkpoint is durable, the shop may advance
    bool waits = false;   // the host's wait for the guest's was said
    std::string why;      // why the bag could not be read, last time
};
OrcWonSave g_orcWon;

void OrcWriteWon(OnlineExperimentalStartup& startup, const char* how) {
    const int arena = g->onlineWave.arenaNumber;
    g_onlineProfileWrites.push_back({startup.firstEpoch, startup.bridge->LocalCharacter(), arena, {}, false, *g_orcWon.part});
    startup.continuationQueued = true;
    g_orcWon.done = true;
    ServiceOnlineProfileWrites(Now());
    g_orc.nextSend = 0.0;  // the partner hears of it at once
    RM_LOGI("online resume: the run is saved as arena %d is won (%s)", arena, how);
}

// The next arena's epoch is here and its number is not: a stop now finds nothing of the won arena to save.
void OnlineRunCardWonIsPast(std::uint64_t epoch) {
    g_orcWon = OrcWonSave{};
    g_orcWon.epoch = epoch;
    g_orcWon.done = true;
}

// The arena just won: whether there is anything to save, and the host's run as it stands.
void OrcBeginWon(OnlineExperimentalStartup& startup, double now) {
    OrcWonSave& s = g_orcWon;
    const int arena = g->onlineWave.arenaNumber;
    s = OrcWonSave{};
    s.epoch = startup.epoch;
    s.since = now;
    bool last = false;
    if (startup.groupPlayers <= 2) {
        const auto length = online_sessions::HostLobbyRunArenas();
        last = length && *length > 0 && arena >= *length;
    } else if (startup.host) {
        const auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        const auto* run = session ? session->controller() : nullptr;
        last = run && run->state().arena_index >= run->state().arena_count;
    } else {
        // A Marathon finale can add an arena at this very clear. Follow the live host result.
        const auto exchange = netprobe::GetArenaExchangeStatus();
        if (!exchange.hasSnapshot || exchange.snapshot.epoch != startup.epoch || !exchange.snapshot.result) {
            s.epoch = 0;  // retry when the clear with its verified result arrives
            return;
        }
        last = !exchange.snapshot.result->groupContinues;
    }
    // A START AT run keeps nothing, a run that came back to this reward is saved here already, and after the last arena
    // there is nothing to come back to.
    if (startup.startAt > 1 || startup.confirmedWipe || startup.wonStart || !startup.firstEpoch || last) {
        s.done = true;
        return;
    }
    if (!startup.host) return;
    auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
    auto saved = session ? session->SaveCleared(startup.budget) : std::nullopt;
    if (!saved) {
        s.done = true;
        RM_LOGI("online resume: no save at arena %d's clear: the run's last arena, or its results were left already", arena);
        return;
    }
    s.session = std::move(*saved);
}

// Each tick of the results, after the arena's earnings are kept and before this PC's reward can be in its bag.
void OnlineRunCardSaveWon(double now) {
    if (!g_onlineStageStartup || !g->run) return;
    auto& startup = *g_onlineStageStartup;
    OrcWonSave& s = g_orcWon;
    const int arena = g->onlineWave.arenaNumber;
    if (s.epoch != startup.epoch) OrcBeginWon(startup, now);
    if (s.epoch != startup.epoch || s.done || startup.checkpointArena != arena) return;
    const auto& cp = g->run->profile().online_run;
    if (!cp || cp->first_epoch != startup.firstEpoch) return;  // the earnings wait for the disk: so does the save
    if (!s.part) {
        if (g_onlineStageResults && g_onlineStageResults->OwnRewardTaken()) {
            s.done = true;
            RM_LOGW("online resume: no save at arena %d's clear here: this player's items could not be read before the reward (%s)", arena,
                    s.why.empty() ? "not asked in time" : s.why.c_str());
            return;
        }
        OnlineMapGear gear;
        const char* why = nullptr;
        const auto exchange = netprobe::GetArenaExchangeStatus();
        if (!gear.Capture(startup.owner, (exchange.snapshot.fallenSeats & netprobe::LocalSeatBit(startup.host)) != 0, &why)) {
            s.why = why ? why : "no capture";
            return;
        }
        s.part = OnlineContinuationPart(startup, gear, startup.stage, arena, true);
        s.part->resume = s.session;
    }
    if (!startup.host) {
        OrcWriteWon(startup, "this player's part; the host's follows");
        return;
    }
    const int mark = savemark::Of(arena, true);
    if (g_orc.epoch == startup.epoch && g_orc.host && g_orc.peers == startup.groupPlayers - 1 && g_orc.CommonMark() == mark) {
        OrcWriteWon(startup, "the host's, after the guest's");
    } else if (!s.waits && now - s.since > 5.0) {
        s.waits = true;
        RM_LOGW("online resume: arena %d's save waits for the guest's, not heard of in 5 s", arena);
    }
}

// Gate the first reward action, while every PC can still capture its pre-reward bag. Both a map
// replay and an in-place advance can replace the guest's previous part after this point.
bool OnlineRewardCheckpointReady(double now) {
    auto& startup = *g_onlineStageStartup;
    auto& save = g_orcWon;
    if (startup.groupPlayers <= 2 || startup.startAt > 1 || startup.wonStart || startup.confirmedWipe ||
        !startup.firstEpoch || save.released) return true;
    const auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
    const auto* run = session ? session->controller() : nullptr;
    if (run && run->state().arena_index >= run->state().arena_count) return true;  // last arena banks instead
    const int mark = savemark::Of(g->onlineWave.arenaNumber, true);
    const int guests = g_orc.epoch == startup.epoch && g_orc.host && g_orc.peers == startup.groupPlayers - 1 ? g_orc.CommonMark() : 0;
    const auto step = orc::GroupSaveStep(mark, guests, OrcKeptMark(), save.done, now - save.since);
    if (step == orc::SaveStep::Ready) {
        save.released = true;  // later guest marks belong to the next arena
        return true;
    }
    if (step == orc::SaveStep::Stop) {
        RM_LOGW("online run card: reward checkpoint %d unavailable (host %d, guests %d)", mark, OrcKeptMark(), guests);
        StopOnlineStage("Could not confirm every player's reward save.");
    }
    return false;
}

// The match stops while the host's save of a won arena still waits for the guest's: with nothing older to go on from it is
// written anyway (the guest has most likely made its own, and without it the run is only banked); else the older one stays,
// which the guest has too.
void OnlineRunCardSaveAtStop(const char* why) {
    if (!g_onlineStageStartup || !g->run) return;
    auto& startup = *g_onlineStageStartup;
    OrcWonSave& s = g_orcWon;
    if (startup.confirmedWipe || !startup.bridge) return;
    // The match can stop between the clear and the results' first tick (the guest's; the host's results are not finished until
    // its own chests and supplies are delivered, and before that there is nothing to save).
    if (s.epoch != startup.epoch && startup.checkpointArena == g->onlineWave.arenaNumber) OrcBeginWon(startup, Now());
    if (s.epoch != startup.epoch || s.done) return;
    // The bag not read yet (a gun changing hands): once more, while this player is still in the match.
    if (OnlineMapGear gear; !s.part && startup.checkpointArena == g->onlineWave.arenaNumber && engine::LocalPlayer() == startup.owner &&
                            !(g_onlineStageResults && g_onlineStageResults->OwnRewardTaken()) && gear.Capture(startup.owner, false)) {
        s.part = OnlineContinuationPart(startup, gear, startup.stage, g->onlineWave.arenaNumber, true);
        s.part->resume = s.session;
    }
    if (!s.part) return;
    if (!startup.host) {
        OrcWriteWon(startup, "as the match stops");
        return;
    }
    if (startup.continuationQueued || startup.groupPlayers > 2) {
        RM_LOGI("online resume: the match stops (%s) before the guest's save of arena %d's win was heard of: the run goes on from %s", why ? why : "",
                g->onlineWave.arenaNumber, savemark::Name(OrcKeptMark()).c_str());
        s.done = true;
        return;
    }
    OrcWriteWon(startup, "as the match stops; the guest's not heard of");
}

// ---- The STUCK? watch of the team (the host's) ---------------------------------------------------------------------------

// Smaller Improvements S2 online: 90 s with enemies left and no kill, no enemy come or gone and no damage either way on
// either machine (the host sees every enemy and both players), or a boss untouched for 2 minutes: the STUCK? card on both
// screens for 10 s, gone as soon as anything moves again. It never acts by itself.
void OrcWatchStuck(OnlineExperimentalStartup& startup, double now) {
    auto& combat = g_onlineStageCombat;
    auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
    const bool on = session != nullptr && session->active() && combat.started && !combat.cleared && !combat.aborted;
    if (!on) {
        if (g_orc.stuckKind) RM_LOGI("online stuck: the STUCK? card went (the arena is over)");
        g_orc.stuckKind = 0;
        return;
    }
    if (now < g_orc.stuckRead) return;
    g_orc.stuckRead = now + 0.5;
    runcard::Progress p;
    if (const auto* run = session->controller(); run != nullptr && !run->state().arenas.empty()) {
        const auto& a = run->state().arenas.back();
        p.kills = a.player_kills + a.non_player_kills;
    }
    // Either player's health moving (a hit taken, a heal) is the fight going on.
    for (const auto& actor : combat.context.actors) {
        if (const auto hp = engine::ReadHp(actor.object)) p.damageTaken += hp->hp;
    }
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0) continue;
        ++p.spawned;
        p.damageDealt += e.hp;
    }
    p.remaining = session->remaining();
    if (session->Champion() != nullptr) {
        if (const int hp = session->ChampionHp(); hp > 0) {
            p.boss = true;
            p.bossDamage = hp;
        }
    }
    const bool show = g_orc.watch.Update(p, now);
    const std::uint8_t kind = !show ? 0 : g_orc.watch.why() == runcard::StuckWatch::Why::BossUntouched ? 2 : 1;
    if (kind && !g_orc.stuckKind) {
        g_orc.stuckSerial = static_cast<std::uint8_t>(g_orc.stuckSerial == 255 ? 1 : g_orc.stuckSerial + 1);
        g_orc.stuckAt = now;
        RM_LOGI("online stuck: the STUCK? card on both screens (%s; %d enemies left, %d standing, %d kills)",
                kind == 2 ? "the boss untouched 2 minutes" : "90 s with nothing happening on either machine", p.remaining, p.spawned,
                p.kills);
        g_orc.nextSend = 0.0;
    } else if (!kind && g_orc.stuckKind) {
        RM_LOGI("online stuck: the STUCK? card went (its 10 s, or the arena moved again)");
        g_orc.nextSend = 0.0;
    }
    g_orc.stuckKind = kind;
}

// ---- The tick -----------------------------------------------------------------------------------------------------------

unsigned OrcPadButtons() {
    unsigned b = 0;
    g_orc.pad = false;
    for (int u = 0; u < 4; ++u) {
        g_orc.pad = g_orc.pad || XInputConnected(u);
        b |= RawXInputButtonsOf(u);
    }
    return b;
}

constexpr unsigned kOrcPadA = 0x1000u, kOrcPadB = 0x2000u, kOrcPadX = 0x4000u, kOrcPadY = 0x8000u;
constexpr int kOrcKeyAgree = 0x15;  // DIK_Y: the keyboard's A on the agree card ("Y")
constexpr int kOrcKeyNo = 0x31;     // DIK_N: its B ("N")

// What changed in the team's question since this machine last looked: the log, the notices, the partner's card.
void OrcObserve(const orc::AskView& before, const orc::AskView& now_, double now) {
    const std::string partner = OrcPartnerName();
    const int arena = g->onlineWave.arenaNumber;
    const bool mine = now_.asker == OrcMySeat();
    if (orc::Opened(before, now_) && mine)
        RM_LOGI("online run card: %s asked (arena %d): waiting for %s", orc::KindName(now_.kind), arena, partner.c_str());
    if (!orc::Settled(before, now_)) return;
    RM_LOGI("online run card: %s %s (arena %d, %s asked)", orc::KindName(now_.kind), orc::StatusName(now_.status), arena,
            mine ? "this player" : partner.c_str());
    if (const std::string text = orc::Outcome(now_.kind, now_.status, mine, partner, now_.refusedBy); !text.empty()) OnlinePickupNotice(text, now);
    if (g_orc.cardSerial == now_.serial) g_orc.cardSerial = 0;
    if (now_.status != orc::Status::Agreed) return;
    if (now_.kind == orc::Kind::EndArena) {
        g_orc.endAgreed = true;
    } else if (now_.kind == orc::Kind::SaveAndLeave) {
        g_orcLeavingGeneration = g->matchGeneration;
        g_orc.leaveSerial = now_.serial;
        // The host leaves once the guest has seen it (or after a moment); the guest goes with the host's stop, or after 3 s.
        g_orc.leaveAt = now + (g_orc.host ? orc::kLeaveGraceSeconds : 3.0);
        g_orc.nextSend = 0.0;
        g_onlineFightKeep.Soon();  // a fight left: kept as it is now, before both leave (CONTINUE plays it again with it)
        RM_LOGI("online run card: SAVE AND LEAVE agreed (arena %d): everyone leaves; CONTINUE ONLINE RUN %s", arena,
                savemark::GoesOn(OrcKeptMark()).c_str());
        if (g->runCardOpen && matchui::IsOpen()) {
            matchui::Close();
            g->runCardOpen = false;
        }
    }
}

void OrcCheckMoves(double now) {
    if (g_orc.movedAt >= 0.0 && now - g_orc.movedAt >= 1.5) {
        g_orc.movedAt = -1.0;
        if (const auto unit = engine::LocalPlayer()) {
            float at[3];
            UnitPosition(unit, at);
            const float d = std::sqrt((at[0] - g_orc.movedTo[0]) * (at[0] - g_orc.movedTo[0]) + (at[1] - g_orc.movedTo[1]) * (at[1] - g_orc.movedTo[1]) +
                                      (at[2] - g_orc.movedTo[2]) * (at[2] - g_orc.movedTo[2]));
            if (d <= 300.0f) RM_LOGI("online run card: MOVE ME held here: this player %.1f m from the spot after 1.5 s", d / 100.0f);
            else RM_LOGW("online run card: MOVE ME did not hold here: this player %.1f m from the spot after 1.5 s (at %.0f %.0f %.0f)",
                         d / 100.0f, at[0], at[1], at[2]);
        }
    }
    if (g_orc.links[0].peer && g_orc.links[0].peer->move.serial && g_orc.links[0].peer->move.serial != g_orc.peerMove) {
        g_orc.peerMove = g_orc.links[0].peer->move.serial;
        g_orc.peerMoveTo = g_orc.links[0].peer->move.at;
        g_orc.peerMoveAt = now;
    }
    if (g_orc.peerMoveAt >= 0.0 && now - g_orc.peerMoveAt >= 2.0) {
        g_orc.peerMoveAt = -1.0;
        const auto unit = OnlinePartnerUnit();
        if (!unit) {
            RM_LOGW("online run card: the partner's MOVE ME (move %u) could not be checked here: no partner player", static_cast<unsigned>(g_orc.peerMove));
            return;
        }
        float at[3];
        UnitPosition(unit, at);
        const auto& to = g_orc.peerMoveTo;
        const float d = std::sqrt((at[0] - to[0]) * (at[0] - to[0]) + (at[1] - to[1]) * (at[1] - to[1]) + (at[2] - to[2]) * (at[2] - to[2]));
        if (d <= 300.0f) RM_LOGI("online run card: the partner's MOVE ME seen here: their player %.1f m from the spot", d / 100.0f);
        else RM_LOGW("online run card: the partner's MOVE ME not seen here: their player %.1f m from the spot 2 s after (at %.0f %.0f %.0f)",
                     d / 100.0f, at[0], at[1], at[2]);
        // The test guide's proof for online-work#5 (the Online: The Next Level workshop, T6 "desk").
        testproof::Prove("move_me_seen", d <= 300.0f, Fmt("the partner's MOVE ME %s on the %s's screen: their player %.1f m from the spot",
                                                          d <= 300.0f ? "seen" : "not seen", g_orc.host ? "host" : "guest", d / 100.0f));
    }
}

void TickOnlineRunCard(double now) {
    if (!OnlineRunCardChannel()) {
        if (g_orc.epoch) {
            if (g_orc.seen.status == orc::Status::Waiting)
                RM_LOGI("online run card: the %s question went with the arena's stage", orc::KindName(g_orc.seen.kind));
            if (g_orc.stuckShowing) RM_LOGI("online stuck: the STUCK? card went (the stage is over)");
            g_orc = {};
        }
        if (!g_onlineStageStartup) g_orcSaveWaitSince = -1.0;
        return;
    }
    auto& startup = *g_onlineStageStartup;
    auto& wave = g->onlineWave;
    if (g_orc.epoch != startup.epoch || g_orc.generation != g->matchGeneration) {
        g_orc = {};
        g_orc.epoch = startup.epoch;
        g_orc.generation = g->matchGeneration;
        g_orc.host = wave.isHost;
        g_orc.peers = wave.isHost ? startup.groupPlayers - 1 : 1;
        if (wave.isHost) g_orc.hostDesk.SetPlayers(startup.groupPlayers);
        g_orc.watch.Reset(now);
        g_orcSaveWaitSince = -1.0;
    }
    const bool active = wave.displayPhase == 1;
    for (int p = 0; p < g_orc.peers; ++p) {
        netprobe::PeerScope select(p);
        auto& link = g_orc.links[p];
        const auto m = netprobe::LatestRunCard(startup.epoch);
        if (!m || m->fromHost == g_orc.host || (link.peer && m->sequence == link.peer->sequence)) continue;
        link.heardAt = now;
        link.peer = *m;
        if (!g_orc.host && g_orc.guestDesk.Observe(m->host)) g_orc.viewAt = now;
    }
    const bool fresh = OrcPeerFresh(now);
    const int mineKept = OrcKeptMark();
    const bool saveOpen = mineKept > 0 && g_orc.CommonMark() == mineKept;
    orc::AskView view;
    if (g_orc.host) {
        OrcWatchStuck(startup, now);  // off (and said so) once the arena is over
        if (active && fresh) {
            const bool stuckRecent = g_orc.stuckAt >= 0.0 && now - g_orc.stuckAt <= runcard::kOfferSeconds + 5.0;
            for (int p = 0; p < g_orc.peers; ++p)
                g_orc.hostDesk.Take(g_orc.links[p].peer->guest, now, OrcEndWait(now) == 0, stuckRecent, saveOpen, p + 1);
        }
        (void)g_orc.hostDesk.Tick(now);
        const bool asked = g_orc.hostDesk.ask().status == orc::Status::Waiting;
        if (asked && !active) (void)g_orc.hostDesk.End(orc::Status::ArenaOver);
        else if (asked && now - std::max(g_orc.Oldest(), g_orc.hostDesk.ask().askedAt) > kOrcStaleSeconds)
            (void)g_orc.hostDesk.End(orc::Status::PartnerLeft);
        view = orc::ViewOf(g_orc.hostDesk.ask());
    } else {
        view = orc::ViewOf(g_orc.guestDesk.View());
        // The guest's own ask the host could not open: said once.
        if (const orc::Taken taken = g_orc.guestDesk.AskTaken();
            taken != orc::Taken::None && g_orc.toldAsk != g_orc.guestDesk.Request().ask) {
            g_orc.toldAsk = g_orc.guestDesk.Request().ask;
            RM_LOGI("online run card: the host took this player's %s: %s", orc::KindName(g_orc.guestDesk.Request().askKind), orc::TakenName(taken));
            if (const std::string text = orc::TakenNotice(taken, OrcPartnerName()); !text.empty()) OnlinePickupNotice(text, now);
        }
    }
    const orc::AskView before = g_orc.seen;
    g_orc.seen = view;
    if (!(view == before)) OrcObserve(before, view, now);
    // The host carries out what both agreed on.
    if (g_orc.host && g_orc.hostDesk.TakeAgreed() == orc::Kind::EndArena) {
        (void)CutOnlineArena(startup, now);
        g_orc.nextSend = 0.0;
    }
    // The guest: the host's arena ended as both agreed.
    if (!g_orc.host && g_orc.endAgreed && !g_orc.endTold && wave.displayPhase == 2) {
        g_orc.endTold = true;
        OnlinePickupNotice("ARENA ENDED   NO CLEAR BONUS", now);
        RM_LOGI("online run card: END THIS ARENA agreed: the host ended arena %d (the kills pay, no clear bonus, a C)", wave.arenaNumber);
    }
    // SAVE AND LEAVE agreed: the host once the guest has seen it, the guest with the host's stop (or after 3 s).
    if (g_orc.leaveSerial) {
        const bool go = g_orc.host ? g_orc.hostDesk.GuestSaw(g_orc.leaveSerial) || now >= g_orc.leaveAt : now >= g_orc.leaveAt;
        if (go) {
            RM_LOGI("online run card: SAVE AND LEAVE: this player leaves the match (%s); the run kept for %s", g_orc.host ? "the host" : "the guest",
                    savemark::Name(mineKept).c_str());
            g_orc.leaveSerial = 0;
            StopOnlineStage(kOrcLeaveReason);
            return;
        }
    }
    // Same map next (the guest): its save first, as soon as the vote chose this map again.
    if (!g_orc.host && wave.displayPhase == 2 && g_orcSavedEpoch != startup.epoch && !g_onlineChests.AwaitingDelivery()) {
        const auto chosen = netprobe::LatestIntermissionView();
        const auto exchange = netprobe::GetArenaExchangeStatus();
        if (chosen && chosen->epoch == startup.epoch && chosen->phase == online_intermission::Phase::Chosen &&
            chosen->destination == startup.stage && !exchange.snapshot.fallenSeats &&
            !(chosen->extras && online_new_enemies::NeedsLoad(*g->content, *chosen->extras, chosen->destination)) &&
            (startup.groupPlayers > 2 || g_orcSaveFailEpoch != startup.epoch)) {
            const auto& cp = g->run->profile().online_run;
            if (startup.firstEpoch && !startup.confirmedWipe && cp && cp->first_epoch == startup.firstEpoch) {
                OrcSaveSameMap(startup, "the guest's, the vote chose this map again");
                g_orc.nextSend = 0.0;
            }
        }
    }
    // The partner's agree card here: A held agrees, B says no.
    const OrcCard s = OrcRead(now);
    // A matching local ask already counts as a yes, even when both asks crossed in flight.
    // Arm only when a vote is still needed, including after an unrelated ask was refused.
    const bool canAnswer = g_orc.host ? s.waiting && !s.myAsk : g_orc.guestDesk.CanAnswer();
    g_orc.cardShowing = active && canAnswer && g_orc.answered != view.serial && s.left > 0.0 && fresh;
    if (g_orc.cardShowing && g_orc.cardSerial != view.serial) {
        RM_LOGI("online run card: %s asks %s (arena %d): the agree card shows here (A held agrees, B says no, %.0f s)",
                OrcPartnerName().c_str(), orc::KindName(view.kind), wave.arenaNumber, s.left);
        g_orc.cardSerial = view.serial;
        g_orc.agree.Arm();
        g_orc.refuse.Arm();
        // The card owns A and B. Close the RUN menu so A cannot also choose a row.
        if (g->runCardOpen && matchui::IsOpen()) {
            matchui::Close();
            g->runCardOpen = false;
        }
    }
    g_orc.cardLeft = s.left;
    const bool keyboard = GetForegroundWindow() == overlay::WindowHandle();
    const unsigned pad = OrcPadButtons();
    if (g_orc.cardShowing) {
        const bool aDown = (pad & kOrcPadA) != 0 || (keyboard && RawKeyDown(kOrcKeyAgree));
        const bool bDown = (pad & kOrcPadB) != 0 || (keyboard && RawKeyDown(kOrcKeyNo));
        if (g_orc.agree.Update(aDown, now, orc::kAgreeHoldSeconds)) OrcAnswer(view.serial, true, now);
        else if (g_orc.refuse.Update(bDown)) OrcAnswer(view.serial, false, now);
        g_orc.agreeHeld = g_orc.agree.Progress(now, orc::kAgreeHoldSeconds);
        if (g_orc.answered == view.serial) g_orc.cardShowing = false;
    }
    // The STUCK? card here (the host's watch): hold Y moves only this player, hold X asks the partner to end the arena.
    const std::uint8_t stuckKind = g_orc.host ? g_orc.stuckKind : g_orc.guestDesk.View().stuck;
    const std::uint8_t stuckSerial = g_orc.host ? g_orc.stuckSerial : g_orc.guestDesk.View().stuckSerial;
    const bool stuck = active && (g_orc.host || fresh) && g_orc.stuckSeen.Show(stuckKind, stuckSerial);
    if (stuck && g_orc.stuckCard != stuckSerial) {
        g_orc.stuckCard = stuckSerial;
        g_orc.stuckCardAt = now;
        g_orc.stuckY.Arm();
        g_orc.stuckX.Arm();
        if (!g_orc.host)
            RM_LOGI("online stuck: the STUCK? card here too (%s)", stuckKind == 2 ? "the boss untouched 2 minutes" : "90 s with nothing happening");
    }
    if (g_orc.stuckShowing && !stuck && !g_orc.host) RM_LOGI("online stuck: the STUCK? card went here");
    g_orc.stuckShowing = stuck && !g_orc.cardShowing;
    g_orc.stuckCardKind = stuckKind;
    if (g_orc.stuckShowing) {
        const bool yDown = (pad & kOrcPadY) != 0 || (keyboard && (GetAsyncKeyState('F') & 0x8000));
        const bool xDown = (pad & kOrcPadX) != 0 || (keyboard && (GetAsyncKeyState('R') & 0x8000));
        constexpr double kHold = 1.0;
        if (g_orc.stuckY.Update(yDown, now, kHold)) {
            g_orc.stuckSeen.Acted(stuckSerial);
            RM_LOGI("online stuck: MOVE ME held (arena %d)", wave.arenaNumber);
            (void)OrcMoveMe("the STUCK? card online", now);
        } else if (g_orc.stuckX.Update(xDown, now, kHold)) {
            g_orc.stuckSeen.Acted(stuckSerial);
            RM_LOGI("online stuck: END THIS ARENA held (arena %d): asks %s", wave.arenaNumber, OrcPartnerName().c_str());
            (void)OrcAsk(orc::Kind::EndArena, true, now, "the STUCK? card");
        }
        g_orc.stuckHeld = {g_orc.stuckY.Progress(now, kHold), g_orc.stuckX.Progress(now, kHold)};
        if (!g_orc.stuckSeen.Show(stuckKind, stuckSerial)) g_orc.stuckShowing = false;
    }
    OrcCheckMoves(now);
    // The RUN card open here: its rows each second (END THIS ARENA's seconds, the question's).
    if (g->runCardOpen && matchui::IsOpen() && now >= g_orc.refreshAt) {
        g_orc.refreshAt = now + 1.0;
        matchui::RequestRefresh();
    }
    if (now >= g_orc.nextSend) {
        g_orc.nextSend = now + kOrcSendSeconds;
        orc::Message m;
        m.epoch = startup.epoch;
        m.sequence = ++g_orc.sequence;
        m.fromHost = g_orc.host;
        m.kept = static_cast<std::uint16_t>(mineKept);
        if (g_orc.moveSerial) {
            m.move.serial = g_orc.moveSerial;
            m.move.at = g_orc.movedTo;
        }
        for (int p = 0; p < g_orc.peers; ++p) {
            netprobe::PeerScope select(p);
            if (g_orc.host) {
                m.host = g_orc.hostDesk.View(now, active ? OrcEndWait(now) : 0, active ? g_orc.stuckKind : 0, g_orc.stuckSerial, p + 1);
                // Offer SAVE AND LEAVE only once every guest has confirmed the host's checkpoint.
                if (g_orc.peers > 1 && !saveOpen) m.kept = 0;
            } else m.guest = g_orc.guestDesk.Request();
            (void)netprobe::SendRunCard(m);
        }
    }
}

// The partner's agree card holds A and B away from the game while it shows (its seconds at most); nothing else is taken.
void AddOnlineRunCardInputs(std::vector<OwnedInput>& owned) {
    if (!g_orc.cardShowing || !OnlineRunCardOn()) return;
    owned.push_back(OwnedInput{kOrcKeyAgree, static_cast<unsigned short>(kOrcPadA), 0});
    owned.push_back(OwnedInput{kOrcKeyNo, static_cast<unsigned short>(kOrcPadB), 0});
}

// ---- The cards ----------------------------------------------------------------------------------------------------------

void DrawOnlineRunCards(double now) {
    if (!OnlineRunCardOn()) return;
    const std::string partner = OrcPartnerName();
    if (g_orc.cardShowing) {
        const std::string asker = g_orc.seen.initiator ? "P" + std::to_string(g_orc.seen.initiator) : partner;
        matchui::StuckCard card;
        card.title = orc::Wants(g_orc.seen.kind, asker);
        card.line = orc::AnswerLine(g_orc.seen.kind, g_orc.cardLeft, OrcKeptMark(), g_onlineStageStartup->groupPlayers);
        matchui::StuckCard::Choice yes{'A', "Y", "TO AGREE", g_orc.agreeHeld};
        matchui::StuckCard::Choice no{'B', "N", "NO", 0.0f};
        no.hold = false;
        card.choices = {yes, no};
        card.pad = g_orc.pad;
        card.left = static_cast<float>(g_orc.cardLeft / orc::kAnswerSeconds);
        card.age = static_cast<float>(orc::kAnswerSeconds - g_orc.cardLeft);
        matchui::DrawStuckCard(card);
        return;
    }
    if (g_orc.stuckShowing) {
        matchui::StuckCard card;
        card.title = "STUCK?";
        card.line = std::string(g_orc.stuckCardKind == 2 ? "The boss has taken no damage for two minutes."
                                                         : "Nothing has happened for a minute and a half.") +
                    " Ending asks " + partner + ".";
        card.choices = {{'Y', prompts::kKeyForY, "MOVE ME", g_orc.stuckHeld[0]}, {'X', prompts::kKeyForX, "END THIS ARENA", g_orc.stuckHeld[1]}};
        card.pad = g_orc.pad;
        const double shown = now - (g_orc.host ? g_orc.stuckAt : g_orc.stuckCardAt);
        card.left = static_cast<float>(1.0 - std::clamp(shown / runcard::kOfferSeconds, 0.0, 1.0));
        card.age = static_cast<float>(now - g_orc.stuckCardAt);
        matchui::DrawStuckCard(card);
        return;
    }
    // This player's question waiting, the RUN card closed: "ASKED · WAITING FOR SHEVA".
    const OrcCard s = OrcRead(now);
    if (s.myAsk && !(g->runCardOpen && matchui::IsOpen())) {
        matchui::StuckCard card;
        card.title = s.q.initiator ? s.q.Answers(g_onlineStageStartup->groupPlayers) : orc::WaitingFor(partner);
        const orc::Kind kind = s.waiting ? s.q.kind : g_orc.guestDesk.Request().askKind;
        card.line = std::string(orc::KindName(kind)) + ": " + std::to_string(static_cast<int>(std::ceil(s.left))) +
                    " s for them to hold A. No answer: nothing changes.";
        card.left = static_cast<float>(s.left / orc::kAnswerSeconds);
        card.age = static_cast<float>(orc::kAnswerSeconds - s.left);
        matchui::DrawStuckCard(card);
    }
}

// ---- The RUN card's rows online ------------------------------------------------------------------------------------------

enum OnlineRunCardRow { kOrcMove, kOrcEnd, kOrcSave, kOrcAbandon, kOrcBug, kOrcArena, kOrcBuild, kOrcSound, kOrcBack };

nativemenu::Screen OnlineRunCardScreen() {
    using Item = nativemenu::Item;
    nativemenu::Screen screen;
    const double now = Now();
    const bool on = OnlineRunCardOn();
    const std::string partner = OrcPartnerName();
    const OrcCard s = OrcRead(now);
    screen.header = "RUN   ARENA " + std::to_string(g->onlineWave.arenaNumber) + "   ONLINE";
    const std::string waitingFor = orc::WaitingFor(partner);
    const int left = static_cast<int>(std::ceil(s.left));
    Item move{"MOVE ME", "Takes you to a clear spot nearby, away from the enemies: for when\nyou are stuck, or they can't reach you. Only you move.",
              !on, 0, "boot"};
    move.key = "move";
    const auto party = netprobe::CurrentGroup();
    if (!party.Pair() && party.localRunSeat >= 0) {
        move.detail = "P" + std::to_string(party.localRunSeat + 1) + " ONLY";
        nativemenu::StatSection squad{"SQUAD", {}, {}};
        const auto units = OnlineGroupUnits(party, engine::LocalPlayer());
        for (int i = 0; i < party.players; ++i) {
            const bool local = i == party.localRunSeat;
            const auto peer = online_sessions::PartySeat(party.seats[i]);
            const auto hp = units[i] ? engine::ReadHp(units[i]) : std::nullopt;
            const std::string health = (g->onlineWave.fallenSeats & (1u << i)) ? "DOWN / DRONE" : !hp ? "RESERVED" :
                hp->hp <= 2 ? "DOWN" : std::to_string(hp->hp) + " / " + std::to_string(hp->max);
            const std::string ping = local ? "YOU" : peer.ping < 0 ? "-- ms" : "~" + std::to_string(peer.ping) + " ms";
            const std::string name = online_lobby::ShowableName(sendlogs::DecodeName(peer.name), local ? "YOU" : "");
            squad.rows.push_back({"P" + std::to_string(i + 1) + "  " + name, health + "   " + ping, {}});
        }
        move.sections.push_back(std::move(squad));
        move.sections.push_back({"MOVE ME", {}, move.help});
    }
    screen.items.push_back(std::move(move));
    // END THIS ARENA: asks the partner (N2 "agree").
    Item end{"END THIS ARENA", "", !on, 0, "flag"};
    end.key = "end";
    const bool endMine = s.myAsk && (s.waiting ? s.q.kind : g_orc.guestDesk.Request().askKind) == orc::Kind::EndArena;
    const bool endTheirs = s.waiting && !s.myAsk && s.q.kind == orc::Kind::EndArena;
    if (endMine) {
        end.label = waitingFor;
        end.locked = true;
        end.help = "END THIS ARENA asked: " + partner + " has " + std::to_string(left) + " s to hold A on their card.\nNo answer: nothing changes.";
    } else if (endTheirs) {
        end.help = partner + " asked to end the arena: choose it to agree (or hold A on\ntheir card). The kills pay, no clear bonus, a C.";
    } else if (s.waiting || s.myAsk) {
        end.locked = true;
        end.help = "Another question waits: " + std::string(orc::KindName(s.q.kind)) + ".";
    } else if (!s.fresh) {
        end.locked = true;
        end.help = partner + "'s machine is not answering.";
    } else if (s.endWait > 0) {
        end.locked = true;
        end.detail = "IN " + std::to_string(s.endWait) + " S";
        end.help = OnlineFlareHolding()
                       ? "Opens after a minute with no kill or nobody in the ring (in " + std::to_string(s.endWait) + " s):\nends it with no crate. It asks " + partner + " first."
                       : "Opens after a minute with no kills by the team (in " + std::to_string(s.endWait) + " s): for an\narena that can't be finished. It asks " + partner + " first.";
    } else {
        end.help = "Asks " + partner + " to end the arena now: the kills pay as they did, no clear\nbonus, no clear supplies and a C. Everyone must agree.";
    }
    if (!on) end.locked = true;
    if (s.waiting && s.q.initiator && s.q.kind == orc::Kind::EndArena) end.detail = s.q.Answers(party.players);
    screen.items.push_back(std::move(end));
    // SAVE AND LEAVE: asks the partner; both leave with the run kept.
    Item save{"SAVE AND LEAVE", "", !on, 0, "badge"};
    save.key = "save";
    const bool saveMine = s.myAsk && (s.waiting ? s.q.kind : g_orc.guestDesk.Request().askKind) == orc::Kind::SaveAndLeave;
    const bool saveTheirs = s.waiting && !s.myAsk && s.q.kind == orc::Kind::SaveAndLeave;
    if (saveMine) {
        save.label = waitingFor;
        save.locked = true;
        save.help = "SAVE AND LEAVE asked: " + partner + " has " + std::to_string(left) + " s to hold A on their card.\nNo answer: nothing changes.";
    } else if (saveTheirs) {
        save.help = partner + " asked to save and leave: choose it to agree (or hold A\non their card). CONTINUE ONLINE RUN " +
                    savemark::GoesOn(s.mine) + ".";
    } else if (s.waiting || s.myAsk) {
        save.locked = true;
        save.help = "Another question waits: " + std::string(orc::KindName(s.q.kind)) + ".";
    } else if (!s.fresh) {
        save.locked = true;
        save.help = partner + "'s machine is not answering.";
    } else if (s.mine == 0) {
        save.locked = true;
        save.help = "Opens from the run's second arena: the run is saved as each arena is won,\nand there is no save before the first is over.";
    } else if (!s.saveOpen) {
        save.locked = true;
        save.help = "Your saves differ (" + savemark::Name(s.mine) + " here, " + savemark::Name(s.theirs) + " on " + partner +
                    "'s):\nit opens after this arena.";
    } else {
        save.help = "Asks " + partner + " to leave together with the run saved: CONTINUE ONLINE\nRUN in ONLINE CO-OP " +
                    savemark::GoesOn(s.mine) + ".";
    }
    if (!on) save.locked = true;
    if (s.waiting && s.q.initiator && s.q.kind == orc::Kind::SaveAndLeave) save.detail = s.q.Answers(party.players);
    screen.items.push_back(std::move(save));
    Item abandon{"ABANDON RUN", "Online: SAVE AND LEAVE first, then ABANDON SAVED RUN in\nONLINE CO-OP banks what the run earned.", true, 0, "skull"};
    abandon.key = "abandon";
    screen.items.push_back(std::move(abandon));
    Item bug{"MAKE A BUG REPORT", "Puts the logs and your settings in one ZIP: the toast says\nwhere. Send it with what happened.", false, 0, "flag"};
    bug.key = "bug";
    screen.items.push_back(std::move(bug));
    screen.items.push_back(ThisArenaItem(now, 0));
    // This player's guns and bonuses: the host's from its session; the guest's guns from its own grid (its bonuses are the
    // host's machine's to keep).
    Item build{"YOUR GUNS AND BONUSES", "", false, 0, "star"};
    build.key = "build";
    nativemenu::StatSection guns{"GUNS", {}, {}};
    nativemenu::StatSection perks{"BONUSES", {}, {}};
    std::size_t gunCount = 0, perkCount = 0;
    auto* session = g_orc.host && g_onlineStageStartup && g_onlineStageStartup->bridge ? g_onlineStageStartup->bridge->Session() : nullptr;
    if (const auto snap = session ? session->SnapshotForSeat(0, now) : std::nullopt) {
        for (const auto& w : snap->weapons) {
            nativemenu::StatRow row{Upper(Plain(w.name)), "LV " + std::to_string(w.level), {}};
            row.nowArgb = RarityColour(w.rarity);
            guns.rows.push_back(std::move(row));
        }
        for (const auto& p : snap->perks) {
            if (p.category == "curse") continue;  // in their own sections (CurseSections, below)
            nativemenu::StatRow row{Upper(Plain(p.name)), p.stacks > 1 ? "x" + std::to_string(p.stacks) : std::string(), {}};
            row.nowArgb = RarityColour(p.rarity);
            perks.rows.push_back(std::move(row));
        }
        gunCount = snap->weapons.size();
        perkCount = perks.rows.size();
        if (perks.rows.empty()) perks.text = "None yet.";
    } else {
        OnlineInventoryLocalView local;
        if (const auto player = engine::LocalPlayer(); player && ReadOnlineInventoryLocal(player, local)) {
            for (const auto& cell : local.cells) {
                if (const rm::WeaponBaseDef* w = cell.item ? WeaponForItem(cell.item) : nullptr) {
                    guns.rows.push_back(nativemenu::StatRow{Upper(Plain(w->name)), {}, {}});
                    ++gunCount;
                }
            }
        }
        perks.text = "The host's machine keeps your bonuses: they are not listed here.";
    }
    if (guns.rows.empty()) guns.text = "None.";
    build.sections = {std::move(guns), std::move(perks)};
    // Both players' curses as the host's run has them (the guest's PC: its supply message; the Curse HUD Notification workshop).
    std::size_t curseCount = 0;
    if (std::array<std::uint32_t, 2> wire{}; OnlineSeatCurses(wire)) {
        const std::size_t mine = g->onlineWave.isHost ? 0 : 1;
        const auto& list = g->content->stops().curses;
        const auto own = cursecard::FromWire(cursecard::Unpack(wire[mine]), list, *g->content);
        const auto theirs = cursecard::FromWire(cursecard::Unpack(wire[1 - mine]), list, *g->content);
        curseCount = own.size();
        for (auto& section : CurseSections(own, theirs, online_sessions::HostLobbyAscension())) build.sections.push_back(std::move(section));
    }
    build.help = std::to_string(gunCount) + " guns" + (session ? ", " + std::to_string(perkCount) + " bonuses" : std::string()) +
                 (curseCount ? ", " + std::to_string(curseCount) + (curseCount == 1 ? " curse." : " curses.") : std::string("."));
    screen.items.push_back(std::move(build));
    if (auto moves = OnlineMovesCardRow()) screen.items.push_back(std::move(*moves));  // the Skills Upgrade workshop (2026-12-27)
    screen.items.push_back(SoundCardRow());  // this PC's own sound (sound_keys.inc): nothing goes to the partner
    Item back{"BACK", "Back to the fight (it never stopped: online has no pause).", false, 0, ""};
    back.key = "back";
    screen.items.push_back(std::move(back));
    return screen;
}

nativemenu::Decision OnlineRunCardDecide(int index) {
    nativemenu::Decision d;
    using Outcome = nativemenu::Outcome;
    // YOUR MOVES after YOUR GUNS AND BONUSES, when there are moves (OnlineMovesCardRow): it only shows, the rows after it one on.
    if (index > kOrcBuild && OnlineMovesCardRow()) {
        if (index == kOrcBuild + 1) return d;
        --index;
    }
    if (index < 0 || index == kOrcBack) {
        d.outcome = Outcome::Back;
        return d;
    }
    if (index == kOrcBuild || index == kOrcArena) return d;  // they only show
    if (index == kOrcSound) {
        d.outcome = Outcome::Push;
        d.next = nativemenu::ScreenId::SoundSettings;
        return d;
    }
    if (index == kOrcBug) {
        g->toasts.Push(ExportBugReport(false));
        return d;
    }
    if (!OnlineRunCardOn() || !g_onlineStageStartup) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const double now = Now();
    switch (index) {
        case kOrcMove:
            if (!OrcMoveMe("the RUN card online", now)) {
                d.outcome = Outcome::Denied;
                return d;
            }
            g->toasts.Push("Moved to a clear spot");
            d.outcome = Outcome::Close;
            return d;
        case kOrcEnd:
        case kOrcSave: {
            const orc::Kind kind = index == kOrcEnd ? orc::Kind::EndArena : orc::Kind::SaveAndLeave;
            if (!OrcAsk(kind, false, now, "the RUN card")) {
                d.outcome = Outcome::Denied;
                return d;
            }
            // The row now reads "ASKED · WAITING FOR <partner>" (or the card goes, both having agreed).
            d.outcome = Outcome::Refresh;
            d.focus = index == kOrcEnd ? "end" : "save";
            return d;
        }
        case kOrcAbandon:
            g->toasts.Push("Online: SAVE AND LEAVE, then ABANDON SAVED RUN in ONLINE CO-OP");
            d.outcome = Outcome::Denied;
            return d;
        default: break;
    }
    return d;
}
