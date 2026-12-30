// An online arena that does not start, the game's side (online_stuck.h: the rules, the words and the message; the Online: what
// broke workshop's A1, 2026-12-20: "After 20 seconds the arena loads again by itself. If it sticks again, the host chooses").
// The host tells every guest what it decides (RMQ1). Once each has answered that its game is ready, the party loads through
// the same replay as a map travel. The new match then starts the arena from
// the beginning: a new run, or the saved one as CONTINUE ONLINE RUN would. Included by online_stage_engine_runtime.inc after
// StopOnlineStage.

struct OnlineStuckDesk {
    online_stuck::Watch watch;       // the host's clock, kept through its own loads
    bool keepWatch = false;          // the match now beginning came from such a load
    int generation = -1;             // the match the rest belongs to (the message is its handshake's)
    std::uint16_t serial = 0;        // the host's decisions, never counted from the start again
    std::uint32_t sequence = 0;
    double nextSend = 0.0;
    std::optional<online_stuck::Note> note;  // the host's word now
    int stage = -1, another = -1;    // the card's arenas: the one that sticks, the one that can take its place
    bool keeps = false;              // ... and whether the run goes on later from here
    std::optional<double> stopAt;    // STOP chosen: when the host leaves (the guest hears it first)
    // The guest's.
    std::uint32_t heardSequence = 0;
    double heardAt = -1.0e9;
    std::optional<online_stuck::Note> heard;
    std::uint16_t done = 0;          // the host's decision it acted on
    double askedAt = -1.0;           // the host's card up since (the guest's card rises)
    online_stuck::Answer answer;
};
OnlineStuckDesk g_onlineStuck;
constexpr double kStuckSendSeconds = 0.35;
constexpr double kStuckHeardSeconds = 5.0;    // the host's word, at most this old

/// The run as it would go on after a load of the arena that sticks.
struct OnlineStuckRun {
    bool going = false;  // a saved run (its own part and, the host, its session's save); else a new run's first arena
    std::uint64_t id = 0;
    std::string partner, resume, own;
};
// None: the arena cannot be loaded again from here (no save of this run stands right before it, as a START AT run's later
// arenas).
std::optional<OnlineStuckRun> OnlineStuckRunHere() {
    if (!g->run) return std::nullopt;
    const auto& cp = g->run->profile().online_run;
    if (const auto& c = g->onlineContinue)  // CONTINUE ONLINE RUN's first arena, not begun yet
        return OnlineStuckRun{true, c->id, cp && cp->first_epoch == c->id ? cp->partner : std::string(), c->resume, c->own};
    const auto& wave = g->onlineWave;
    const bool began = g_onlineStageStartup && g_onlineStageStartup->bridge;
    const int arena = g_onlineMapRematch ? wave.arenaNumber + 1 + g_onlineStopArenas : wave.arenaNumber;
    const bool kept = began && cp && cp->first_epoch == g_onlineStageStartup->firstEpoch;
    if (!g_onlineMapRematch && !kept && (!began || arena == std::max(1, g_onlineStageStartup->startAt))) return OnlineStuckRun{};
    if (!kept || cp->own.empty()) return std::nullopt;
    // The save has to stand at this very start: a guest still on the won arena's rewards would go back to them.
    const int mark = OnlineSaveMark(cp->own);
    const bool rewards = !g_onlineMapRematch && g_onlineStageStartup->wonStart;
    if (savemark::Arena(mark) != arena || savemark::Won(mark) != rewards) return std::nullopt;
    return OnlineStuckRun{true, cp->first_epoch, cp->partner, cp->resume, cp->own};
}

// The arena that can take a stuck one's place, drawn from those that fit (-1: none can). A START AT run keeps its boss and a
// co-op daily its day's arenas.
int OnlineOtherArena(const OnlineStuckRun& run, int stage) {
    const auto& stuck = g_onlineStuck.watch.stuck();
    std::vector<int> others;
    if (run.going) {
        others = online_stuck::OtherArenas(*g->content, run.resume, OnlineRoutePool(), OnlineBossStages(), stuck);
    } else if (!(g->settings.TestBuild() && g->onlineStartAt > 1) && OnlineDailyHere(true).empty()) {
        others = online_stuck::OtherFirstArenas(*g->content, OnlineRoutePool(), stage, stuck);
    }
    if (others.empty()) return -1;
    static std::mt19937 random{std::random_device{}()};
    return others[std::uniform_int_distribution<std::size_t>(0, others.size() - 1)(random)];
}

// What the start waits for, for the log.
std::string OnlineStuckWhy(double now) {
    const auto& wave = g->onlineWave;
    bool localHost = false;
    std::vector<rm::PlayerSpot> spots;
    const char* why = nullptr;
    int missing = -1;
    if (!OnlineWaveConditions(now, localHost, spots, true, true, &why, &missing) && why) {
        if (missing >= 0) return "P" + std::to_string(missing + 1) + " is still loading";
        return why;
    }
    const auto a = netprobe::GetArenaExchangeStatus();
    if (!wave.exchangeArmed || !a.armed) return "the arena's exchange is not open";
    if (a.loadPeers > 1 && a.localReady && a.loadingGuest >= 0)
        return "P" + std::to_string(a.loadingGuest + 1) + " is still loading";
    if (!a.localReady || !a.peerReady) return a.localReady ? "the partner's game is not ready" : "this game is not ready";
    if (!g_onlineStageStartup) return "no start yet";
    std::string out = g_onlineStageStartup->message.empty() ? "the start has not begun" : g_onlineStageStartup->message;
    if (!g_onlineStageStartup->waitingFor.empty()) out += " Waiting for " + g_onlineStageStartup->waitingFor;
    return out;
}

// How far this match's start has come (online_stuck.h StartStep).
int OnlineStartStep(double now) {
    bool localHost = false;
    std::vector<rm::PlayerSpot> spots;
    const bool running = OnlineWaveConditions(now, localHost, spots);
    const auto a = netprobe::GetArenaExchangeStatus();
    const bool exchange = a.armed && a.localReady && a.peerReady;
    const auto& startup = g_onlineStageStartup;
    const bool bound = startup && startup->bridge && startup->generation == g->matchGeneration && !g_onlineMapRematch;
    return online_stuck::StartStep(running, exchange, bound, bound ? static_cast<int>(startup->bridge->phase()) : 0);
}

// This PC holds the match while it is sorted out: no enemies of the game's own, its countdown held.
void OwnStuckMatch(bool host, const std::string& message) {
    auto& wave = g->onlineWave;
    wave.exchangeArmed = wave.ownsMatch = true;
    wave.isHost = host;
    wave.generation = g->matchGeneration;
    wave.message = message;
    director::BlockNativeSpawns(true);
    SetMercTimerFloor(60.0f);
}

bool SaveStuckRun(const OnlineStuckRun& run, bool host, const std::string& resume, const std::string& own) {
    const auto saved = g->run->RecordOnlineResume(run.id, host, run.partner, resume, own);
    if (!saved.ok()) {
        RM_LOGW("online stuck: the run could not be saved on its new arena: %s", saved.message.c_str());
        return false;
    }
    return ArmOnlineContinue(*g->run, *g->run->profile().online_run, &own, true);
}

// Each guest saves the replacement here. The host writes last, once all guests answer (TickOnlineReload). Null when it is on its way, else why not.
const char* BeginOnlineReload(bool host, int stuck, int stage, double now) {
    const auto live = netprobe::LiveSessionHandle();
    if (!live) return "no live Duo session";
    if (!online_maps::Supported(stage) || !autopilot::CanChangeStage() || !autopilot::OnlineFlowAvailable())
        return "this game cannot load that arena by itself";
    const auto run = OnlineStuckRunHere();
    if (!run) return "no save of the run stands right before this arena";
    std::optional<std::string> resume, own;
    if (run->going && stage != stuck) {
        own = online_stuck::PartWithArena(run->own, stage);
        if (host) resume = online_stuck::WithArena(run->resume, stuck, stage);
        if (!own || (host && !resume)) return "the saved run cannot go on in another arena";
    }
    if (g_onlineMapRematch) autopilot::EndOnlineRematch();
    if (!autopilot::ArmOnlineRematch(host, stage, live)) return "RE5's Duo menus are busy";
    if (run->going && !(own ? host || SaveStuckRun(*run, false, {}, *own)
                            : g->onlineContinue || ArmOnlineContinue(*g->run, *g->run->profile().online_run, &run->own, true))) {
        autopilot::EndOnlineRematch();
        return "the saved run could not be made ready";
    }
    // Card E (2026-12-22, a second read): no lobby says here whether the host goes on from its fight, so neither PC does: both
    // start the arena again from their parts before it (the host's session gives its start again), as they agree.
    if (g->onlineContinue && !g->onlineContinue->fight.empty()) {
        g->onlineContinue->fight.clear();
        RM_LOGI("online stuck: %s: the arena loads again from this player's part before it (its fight kept is not gone on from)",
                host ? "host" : "guest");
    }
    g_onlineMapRematch.reset();
    SetOnlineReload(OnlineReload{{live, g->matchGeneration, stage, now + 95.0, host::OnlineStageKey(), host::MatchSetups()}, host, stuck, now, netprobe::GroupSize()});
    g_onlineReload->id = run->going ? run->id : 0;
    if (host && own) {
        g_onlineReload->resume = std::move(resume);
        g_onlineReload->own = std::move(own);
    }
    // The start that stuck goes, as the match's end would take it (DriveOnlineStage), its run kept.
    g_onlineChests.Clear(true);
    g_onlineBonus.Clear(true);
    ClearOnlineSupply(true);
    g_onlineStartupHoldDeadline = 0;
    g_onlineCombatBindsHits.store(false, std::memory_order_relaxed);
    if (g_onlineStageUiHost.SuppressNormalUi()) g_onlineStageUiHost.RequestClose();
    g_onlineStageIntermission.reset();
    g_onlineStageResults.reset();
    g_onlineStageRewardGrid.reset();
    g_onlineStageRewardGuard.reset();
    g_onlineStageCombat = {};
    NoteOnlineShopHealsLost("the stuck arena loads again");
    g_onlineStageStartup.reset();
    NoteOnlineNightmareTravel(-1, 0);  // as StopOnlineStage's
    g_onlineStageUiLost = false;
    g_onlineStageNextTerminalSnapshot = 0;
    g_onlineStageResultsFailureLogged = false;
    g_onlineStopArenas = 0;
    netprobe::ResetArenaExchange();
    const int arena = g->onlineWave.arenaNumber;
    g->onlineWave = ModState::OnlineArenaState{};
    g->onlineWave.arenaNumber = arena;
    OwnStuckMatch(host, online_stuck::LoadLine(online_maps::Name(stuck), online_maps::Name(stage), stage != stuck));
    g->toasts.Push(g->onlineWave.message);
    RM_LOGI("online stuck: %s loads %s%s (%s)", host ? "host" : "guest", online_maps::Name(stage),
            stage != stuck ? (std::string(" in ") + online_maps::Name(stuck) + "'s place").c_str() : " again",
            run->going ? ("the saved run goes on at " + savemark::Name(OnlineSaveMark(run->own))).c_str() : "a new run's first arena");
    return nullptr;
}

void SendStuckNote(double now) {
    auto& s = g_onlineStuck;
    if (!s.note || now < s.nextSend) return;
    s.nextSend = now + kStuckSendSeconds;
    online_stuck::Message m;
    m.sequence = ++s.sequence;
    m.fromHost = true;
    m.note = *s.note;
    online_stuck::TellGuests(netprobe::GroupSize(), m, [](int peer, const online_stuck::Message& note) {
        netprobe::PeerScope select(peer);
        (void)netprobe::SendStuck(note);
    });
}
void SendStuckAnswer(double now) {
    auto& s = g_onlineStuck;
    if (!s.answer.serial || now < s.nextSend) return;
    s.nextSend = now + kStuckSendSeconds;
    online_stuck::Message m;
    m.sequence = ++s.sequence;
    m.answer = s.answer;
    (void)netprobe::SendStuck(m);
}

// The host's decision goes out with its own number.
void SayStuckNote(online_stuck::Act act, int stuck, int stage, double now, double left = 0.0) {
    auto& s = g_onlineStuck;
    s.serial = static_cast<std::uint16_t>(s.serial == UINT16_MAX ? 1 : s.serial + 1);
    s.note = online_stuck::Note{s.serial, act, stuck, stage, static_cast<std::uint16_t>(std::lround(left * 10.0))};
    s.nextSend = 0.0;
    SendStuckNote(now);
}

// STOP (the host's choice, or its 20 s with nobody there): the match ends here, and nothing goes on by itself.
void StopStuckOnline(bool keeps, const std::string& why) {
    g_onlineStuckLeft = {g->matchGeneration, true, keeps};
    g->onlineWave.ownsMatch = true;
    g->onlineWave.generation = g->matchGeneration;
    StopOnlineStage(why.c_str());
}

// The host: one load of the arena, by itself or by its choice.
void HostStuckReload(int stuck, int stage, double now) {
    const std::string name = online_maps::Name(stuck);
    g_onlineStuck.keeps = OnlineStuckRunHere().value_or(OnlineStuckRun{}).going;
    if (const char* why = BeginOnlineReload(true, stuck, stage, now)) {
        RM_LOGW("online stuck: the host could not load %s: %s", online_maps::Name(stage), why);
        onlinetry::Note(name + " could not load again: " + why);
        SayStuckNote(online_stuck::Act::Stop, stuck, -1, now);
        g_onlineStuck.stopAt = now + 1.0;
        return;
    }
    SayStuckNote(online_stuck::Act::Reload, stuck, stage, now);
}

// The host, each tick its match has its partner in it and no arena runs (a map travel's new match too). True: the arena loads
// again or the card is up, and the caller is done.
bool OnlineStuckStep(double now, bool host) {
    auto& s = g_onlineStuck;
    const auto& wave = g->onlineWave;
    if (!host || wave.disabled || g_onlineStopReturn || !g->match.inMatch) return false;
    if (!g_onlineMapRematch && (g_onlineStageCombat.started || wave.displayPhase == 1 || wave.displayPhase == 2)) {
        if (!s.watch.Fresh()) s.watch.Started();
        return false;
    }
    if (!autopilot::CanChangeStage() || !autopilot::OnlineFlowAvailable()) return false;
    const int stage = host::OnlineStageKey();
    if (!online_maps::Supported(stage)) return false;
    const auto step = s.watch.Tick(stage, now, OnlineStartStep(now));
    if (step == online_stuck::Watch::Step::Wait) return false;
    const std::string name = online_maps::Name(stage), why = OnlineStuckWhy(now);
    const auto run = OnlineStuckRunHere();
    if (!run) {
        s.watch.Pause();
        RM_LOGW("online stuck: %s has not started in %.0f s (%s); it cannot load again: no save of the run stands right before it",
                name.c_str(), online_stuck::kStuckSeconds, why.c_str());
        return false;
    }
    const bool asks = step == online_stuck::Watch::Step::Ask;
    RM_LOGW("online stuck: %s has not started in %.0f s (%s): %s", name.c_str(), online_stuck::kStuckSeconds, why.c_str(),
            asks ? "again, so the host chooses" : "it loads again by itself");
    onlinetry::Note(name + " did not start in " + std::to_string(static_cast<int>(online_stuck::kStuckSeconds)) + " s (" + why +
                    (asks ? "): the host chooses" : "): loaded again"));
    if (!asks) {
        HostStuckReload(stage, stage, now);
        return true;
    }
    s.stage = stage;
    s.another = OnlineOtherArena(*run, stage);
    s.keeps = run->going;
    OwnStuckMatch(true, name + " won't start: choose what to do.");
    g_onlineStartupHoldDeadline = 0;  // the card's buttons
    if (g_onlineStageUiHost.SuppressNormalUi()) g_onlineStageUiHost.RequestClose();
    SayStuckNote(online_stuck::Act::Choosing, stage, -1, now, s.watch.Left(now));
    RM_LOGI("online stuck: the host's card: %s%s", s.another >= 0 ? online_maps::Name(s.another) : "no other arena fits",
            s.keeps ? "; the run can be kept" : "; a new run, nothing to keep");
    return true;
}

// The host's card is up: its seconds, its choice, what nobody's choice takes.
void TickOnlineStuckCard(double now) {
    auto& s = g_onlineStuck;
    const bool another = s.another >= 0;
    const double left = s.watch.Left(now);
    s.note->leftTenths = static_cast<std::uint16_t>(std::lround(left * 10.0));
    const int players = netprobe::GroupSize();
    g_onlineStuckMenu.Show(online_stuck::HostCard(online_maps::Name(s.stage), another ? online_maps::Name(s.another) : "", s.keeps,
                                                  s.watch.Unchosen(another), left, players),
                           s.stage, s.another);
    s.note->highlight = players == 4 ? g_onlineStuckMenu.Highlight() : online_stuck::Choice::None;
    s.note->timeout = players == 4 ? s.watch.Unchosen(another) : online_stuck::Choice::None;
    SendStuckNote(now);
    const online_stuck::Choice picked = g_onlineStuckMenu.Picked();
    const online_stuck::Choice choice = s.watch.Take(picked, another, now);
    if (choice == online_stuck::Choice::None) return;
    g_onlineStuckMenu.Hide();
    const char* word = choice == online_stuck::Choice::Another ? "ANOTHER ARENA" : choice == online_stuck::Choice::Again ? "TRY AGAIN" : "STOP";
    RM_LOGI("online stuck: %s%s", word, picked == choice ? " (the host's choice)" : " (no choice in 20 s)");
    onlinetry::Note(std::string(online_maps::Name(s.stage)) + " stuck again: " + word + (picked == choice ? "" : " by the clock"));
    if (choice == online_stuck::Choice::Stop) {
        SayStuckNote(online_stuck::Act::Stop, s.stage, -1, now);
        s.stopAt = now + 1.0;
        return;
    }
    HostStuckReload(s.stage, choice == online_stuck::Choice::Another ? s.another : s.stage, now);
}

// The guest: the host's word. True while it has the tick.
bool HearOnlineStuck(double now) {
    auto& s = g_onlineStuck;
    if (const auto m = netprobe::LatestStuck(); m && m->fromHost && m->sequence != s.heardSequence) {
        s.heardSequence = m->sequence;
        s.heard = m->note;
        s.heardAt = now;
    }
    if (!s.heard || now - s.heardAt > kStuckHeardSeconds || g->onlineWave.disabled || g_onlineStopReturn) {
        s.askedAt = -1.0;
        return false;
    }
    const online_stuck::Note note = *s.heard;
    const std::string name = online_maps::Name(note.stuck);
    if (note.act == online_stuck::Act::Choosing) {
        if (s.askedAt < 0.0) {
            s.askedAt = now;
            g_onlineStartupHoldDeadline = 0;
            OwnStuckMatch(false, name + " won't start: your host is choosing.");
            RM_LOGI("online stuck: %s stuck again: the host is choosing", name.c_str());
        }
        return true;
    }
    s.askedAt = -1.0;
    if (note.act == online_stuck::Act::Stop) {
        if (std::exchange(s.done, note.serial) != note.serial)
            StopStuckOnline(OnlineStuckRunHere().value_or(OnlineStuckRun{}).going, name + " would not start: your host stopped here.");
        return false;
    }
    if (std::exchange(s.done, note.serial) != note.serial) {
        const char* why = BeginOnlineReload(false, note.stuck, note.stage, now);
        if (why) RM_LOGW("online stuck: the guest could not load %s: %s", online_maps::Name(note.stage), why);
        s.answer = {note.serial, why == nullptr};
        s.nextSend = 0.0;
    }
    SendStuckAnswer(now);
    return true;
}

// The load on its way. False once the new match is here: the arena starts in it like any other.
bool TickOnlineReload(double now) {
    auto& r = *g_onlineReload;
    auto& s = g_onlineStuck;
    using online_maps::Transfer;
    const int stage = host::OnlineStageKey(), setups = host::MatchSetups();
    const char* who = r.host ? "host" : "guest";
    const char* name = online_maps::Name(r.replay.destination);
    const Transfer state = r.replay.Observe(netprobe::LiveSessionHandle(), g->match.inMatch, g->matchGeneration, stage, now);
    // The match being left can come back for a moment as it ends (Replay::StaleOrigin, NoSetupSince): the same arena's too.
    if ((state == Transfer::NewMatch || state == Transfer::WrongStage) &&
        (r.replay.StaleOrigin(g->matchGeneration, stage) || r.replay.NoSetupSince(g->matchGeneration, setups))) return true;
    const auto entry = autopilot::OnlineEntryStatus();
    const bool arrived = r.arrivedAt >= 0.0;
    if (g->match.inMatch) r.inMatchAt = now;
    const bool over = arrived && now - r.inMatchAt > 3.0;  // the new match ended before its arena began
    if (over || state == Transfer::WrongSession || state == Transfer::WrongStage || state == Transfer::TimedOut ||
        (!arrived && (entry == autopilot::OnlineEntryPhase::Failed || entry == autopilot::OnlineEntryPhase::Returning))) {
        StopOnlineStage(state == Transfer::TimedOut ? (arrived ? "The other player did not come back for the arena." : "Duo timed out loading the arena again.") :
                        state == Transfer::WrongStage ? "Duo loaded a different arena." : "Duo left the party while loading the arena again.");
        return true;
    }
    if (state == Transfer::NewMatch) {
        if (!arrived) {
            r.arrivedAt = now;
            r.replay.deadline = now + online_stuck::kPartnerSeconds;
            RM_LOGI("online stuck: %s: %s loaded (%.1f s)", who, name, now - r.armedAt);
            autopilot::EndOnlineRematch();
        }
        // The partner's game has to answer in the new match too, or this player would be left alone in it.
        if (!g->onlineHandshakeRunning || netprobe::GetHandshakeStatus().compatibility != netprobe::Compatibility::Compatible) return true;
        if (netprobe::GroupSize() != r.players) {
            StopOnlineStage("The party changed while loading the arena again.");
            return true;
        }
        RM_LOGI("online stuck: %s: all %d players are in %s again (%.1f s)", who, r.players, name, now - r.armedAt);
        g_onlineReloadBack = {g->matchGeneration, r.host, r.id};
        SetOnlineReload(std::nullopt);
        s.keepWatch = true;
        return false;
    }
    if (state == Transfer::Loading) {
        if (arrived) return true;
        if (r.host && !r.ending) {
            StopOnlineStage("The match ended before both players were ready to load the arena again.");
            return true;
        }
        if (!r.left) {
            r.left = true;
            RM_LOGI("online stuck: %s left the match that stuck (%s; %.1f s)", who, r.ending ? "its own end" : "the host's end", now - r.armedAt);
        }
        return true;
    }
    if (r.ending || r.left) return true;
    if (r.host) {
        SendStuckNote(now);
        if (r.readyAt < 0.0) {
            using online_stuck::Replies;
            const auto replies = online_stuck::CheckReplies(r.players, s.note ? s.note->serial : std::uint16_t{}, now - r.armedAt, [](int peer) {
                netprobe::PeerScope select(peer);
                return netprobe::LatestStuck();
            });
            if (replies == Replies::Waiting) return true;
            if (replies != Replies::Ready || netprobe::GroupSize() != r.players) {
                RM_LOGW("online stuck: %s loading %s", replies == Replies::TimedOut ? "missing answer" : "party cannot proceed", name);
                SayStuckNote(online_stuck::Act::Stop, r.stuck, -1, now);
                s.stopAt = now + 1.0;
                return true;
            }
            if (r.own) {  // all guests saved their parts first
                const auto& cp = g->run->profile().online_run;
                OnlineStuckRun run{true, r.id, cp ? cp->partner : std::string(), {}, {}};
                if (!SaveStuckRun(run, true, *r.resume, *r.own)) {
                    SayStuckNote(online_stuck::Act::Stop, r.stuck, -1, now);
                    s.stopAt = now + 1.0;
                    return true;
                }
            }
            r.readyAt = now;
            if (r.players > 2) {
                s.note->committed = true;
                s.nextSend = 0.0;
                SendStuckNote(now);
            }
        }
        if (now - r.readyAt < 0.8) return true;
    } else {
        const auto m = netprobe::LatestStuck();
        if (m && m->fromHost && m->note.act == online_stuck::Act::Stop) {
            s.done = m->note.serial;
            StopStuckOnline(r.id != 0, std::string(online_maps::Name(r.stuck)) + " would not start: your host stopped here.");
            return true;
        }
        SendStuckAnswer(now);
        if (!online_stuck::CanEnd(r.players, s.answer.serial, m)) return true;
        if (r.readyAt < 0.0) r.readyAt = r.players == 2 ? r.armedAt : now;
        if (now - r.readyAt < 3.0) return true;  // close a countdown left running after the host's end
    }
    r.ending = true;
    if (g_onlineStageUiHost.SuppressNormalUi()) g_onlineStageUiHost.RequestClose();
    SetOnlineArenaSong(r.replay.destination);
    music::NextArena(now);
    SetMercTimerFloor(-1.0f);
    RequestMercMatchEnd();
    RM_LOGI("online stuck: %s: native Duo replay requested for %s", who, name);
    return true;
}

// The partner's game went in the match an arena loaded again in, before its start began (RE5's intro runs up to 12 s of it):
// nobody owns that match yet, so without this the player would stay alone in it. True: the match is stopped.
bool StopOnReloadPartnerLost() {
    if (g_onlineReloadBack.generation != g->matchGeneration) return false;
    g->onlineWave.ownsMatch = true;
    g->onlineWave.isHost = g_onlineReloadBack.host;
    g->onlineWave.generation = g->matchGeneration;
    StopOnlineStage("The other player did not come back for the arena.");
    return true;
}

// First in the online stage's tick. True while the tick is spent here: the arena loading again, the host choosing (on both
// PCs), a STOP on its way to the guest.
bool DriveOnlineStuck(double now) {
    auto& s = g_onlineStuck;
    if (s.generation != g->matchGeneration) {
        s.generation = g->matchGeneration;
        s.note.reset();
        s.stopAt.reset();
        s.heard.reset();
        s.heardSequence = 0;
        s.heardAt = -1.0e9;
        s.done = 0;
        s.askedAt = -1.0;
        s.answer = {};
        s.nextSend = 0.0;
        g_onlineStuckMenu.Hide();
        if (s.watch.asking()) s.watch.Pause();
    }
    if (s.stopAt) {
        SendStuckNote(now);
        if (now < *s.stopAt && g->match.inMatch) return true;
        s.stopAt.reset();
        StopStuckOnline(s.keeps, std::string(online_maps::Name(s.note ? s.note->stuck : host::OnlineStageKey())) + " would not start: stopped here.");
        return true;
    }
    if (g_onlineReload) {
        if (g_onlineStageStopRequested.exchange(false)) {
            StopOnlineStage(kOnlineStoppedByHost);
            return true;
        }
        return TickOnlineReload(now);
    }
    const bool paired = g->match.inMatch && g->onlineHandshakeRunning &&
                        netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
    if (s.watch.asking()) {
        if (paired && !g->onlineWave.disabled && s.note) {
            TickOnlineStuckCard(now);
            return true;
        }
        s.watch.Pause();  // the link went meanwhile: the stage's own stop says so
        s.note.reset();
        g_onlineStuckMenu.Hide();
        return false;
    }
    if (!g->match.inMatch) return false;
    return paired && HearOnlineStuck(now);
}

// The online stage's match is over or another one is here (DriveOnlineStage's clean-up).
void OnlineStuckMatchOver() {
    if (std::exchange(g_onlineStuck.keepWatch, false)) g_onlineStuck.watch.Pause();
    else if (!g_onlineStuck.watch.Fresh()) g_onlineStuck.watch.Started();
}

std::string KeptRunStopLine();  // online_rejoin.inc

// The stopped match's card, after a STOP or a load that failed: what happened to the run ("": another stop).
std::string OnlineStuckStopLine() {
    if (g_onlineReloadStop.generation == g->matchGeneration && !g_onlineStuckLeft.Here(g->matchGeneration))  // its load failed
        return g_onlineReloadStop.keeps ? KeptRunStopLine() : "The run had not begun. ";
    if (!g_onlineStuckLeft.Here(g->matchGeneration)) return {};
    return g_onlineStuckLeft.keeps ? "The run is saved: CONTINUE ONLINE RUN picks it up. " : "The run had not begun. ";
}

// A developer's check (adapter.json "online_test_stuck"): this host's first so many loads of an arena never start.
bool OnlineTestStuckHolds() {
    if (g->settings.devOnlineTestStuck <= 0) return false;
    static int count = 0, generation = -1;
    static bool holds = false;
    if (generation != g->matchGeneration) {
        generation = g->matchGeneration;
        holds = count < g->settings.devOnlineTestStuck;
        if (holds) {
            ++count;
            RM_LOGW("online stuck: online_test_stuck: this load never starts (%d of %d)", count, g->settings.devOnlineTestStuck);
        }
    }
    return holds;
}

// The guest's card while its host chooses. g->mutex held.
void DrawOnlineStuckCard(double now) {
    const auto& s = g_onlineStuck;
    if (s.askedAt < 0.0 || !s.heard || s.heard->act != online_stuck::Act::Choosing || !g->match.inMatch) return;
    const double left = std::max(0.0, s.heard->leftTenths / 10.0 - (now - s.heardAt));
    matchui::StuckCard card;
    card.title = online_stuck::GuestTitle(online_maps::Name(s.heard->stuck));
    card.line = online_stuck::GuestLine(left, netprobe::GroupSize(), *s.heard);
    card.left = static_cast<float>(left / online_stuck::kChooseSeconds);
    card.age = static_cast<float>(now - s.askedAt);
    matchui::DrawStuckCard(card);
}
