// One-press rejoin after a stop or a drop (the Online: The Next Level workshop, N5 "press", 2026-12-10: "After a stop or a
// drop, both games go back to ONLINE CO-OP on their own. The host's game hosts the same run again, privately, and invites
// the partner, whose screen shows REJOIN <HOST>'S RUN (A). If the host's game is the one that closed, the partner waits on
// "waiting for <host>" for up to 5 minutes. The stopped arena starts again."). The decisions and the card's words are
// online_rejoin.h's; this is the game's side. Included in mod.cpp after OnlineLobbyContinue: the run goes on through CONTINUE
// ONLINE RUN's own startup (M11b B9), which arms the run, names it in the host's lobby and checks it in the partner's.
//
// The host's game opens a lobby of the saved run whose build value is the run's own (online_rejoin::RejoinTag), and the
// partner's game runs Browse Hosts asking for that value alone, so RE5's list holds that one lobby and A on it is RE5's own
// join. Both lobbies then go READY by themselves (the saved run's character and perks are locked anyway): the partner's A is
// the one press. CONTINUE ONLINE RUN starts the same entry by hand, so a game that closed and came back meets the other.

struct OnlineRejoin {
    online_rejoin::Stop stop;   // the last stop that kept the run (SettleOnlineProfile), until the landing in ONLINE CO-OP
    std::string steamName;      // the partner's Steam name as last read at that stop (test builds' lobbies carry it)
    double menuSince = -1.0;    // ONLINE CO-OP up, at input and with no entry under way since
    bool hosting = false;       // this game hosts the saved run again for its partner
    bool searching = false;     // this game looks for its host's lobby of the saved run
    bool inLobby = false;       // ... and is in that lobby now (either player)
    bool readied = false;       // its READY was pressed for the player once (not again after an UNREADY)
    online_rejoin::Wait wait;   // the partner's five minutes
    std::uint64_t run = 0;
    int partArenas = -1;        // the saved run's length (-1: the menu's), held while the host's lobby opens
    online_rejoin::Card card;
};
OnlineRejoin g_rejoin;

// SettleOnlineProfile's kept branch: the run stopped before its end and goes on from its checkpoint. `leftByChoice`: SAVE AND
// LEAVE, which both players chose, so nothing goes on by itself.
void NoteOnlineRunKept(bool host, std::uint64_t run, bool leftByChoice) {
    g_rejoin.stop = online_rejoin::Stop{true, Now(), run, host, leftByChoice};
    g_rejoin.steamName = sendlogs::DecodeName(online_sessions::PartnerName());
    RM_LOGI("online rejoin: the saved run %llu stopped; %s", static_cast<unsigned long long>(run),
            leftByChoice ? "SAVE AND LEAVE was chosen, so nothing goes on by itself"
            : host       ? "back in ONLINE CO-OP this game hosts it again for the partner"
                         : "back in ONLINE CO-OP this game looks for its host's lobby");
}

// The stopped run goes on by itself, or is about to (the landing in ONLINE CO-OP, the host's lobby, the partner's search):
// YOUR ONLINE RUN waits for that (send_logs_drive.inc), as a card above ONLINE CO-OP would keep the landing from starting it.
bool OnlineRunGoesOn() {
    return (g_rejoin.stop.noted && !g_rejoin.stop.leftByChoice) || g_rejoin.hosting || g_rejoin.searching || g_rejoin.inLobby;
}

// The card's facts from the saved run: the other player's name, the arena it goes on at, and the team (the host's first).
void FillRejoinCard(const rm::OnlineRunCheckpoint& saved) {
    auto& card = g_rejoin.card;
    card = online_rejoin::Card{};
    card.host = saved.host;
    std::string mine, theirs;
    try {
        const nlohmann::json own = nlohmann::json::parse(saved.own, nullptr, false);
        if (own.is_object()) {
            mine = own.value("character", std::string());
            theirs = own.value("partner_character", std::string());
        }
    } catch (const std::exception&) {
    }
    const auto nameOf = [](const std::string& id) {
        const rm::CharacterDef* c = id.empty() || !g->content ? nullptr : g->content->FindCharacter(id);
        return c ? Upper(Plain(c->name)) : std::string();
    };
    const std::string a = nameOf(saved.host ? mine : theirs), b = nameOf(saved.host ? theirs : mine);
    card.team = a.empty() || b.empty() ? a + b : a + " + " + b;
    const auto part = ReadSavedOnlineRun(saved.own);
    const auto before = part && !saved.host && !saved.previous_own.empty() ? ReadSavedOnlineRun(saved.previous_own) : std::nullopt;
    if (before && before->Mark() != part->Mark()) card.arena = savemark::Either(before->Mark(), part->Mark());
    else if (part) card.arena = savemark::Label(part->Mark());
    card.name = online_rejoin::ShownName(g_rejoin.steamName, Plain(saved.partner), !saved.host);
}

// Starts the rejoin's online entry: the host's lobby of the saved run for its partner alone, or the partner's search for it.
// The run is armed already (ArmOnlineContinue). Null when it started, else the ONLINE CO-OP status card's message.
// `automatic`: the landing after a stop started it, not CONTINUE ONLINE RUN; `restart`: the partner's search again after a
// failed one, its five minutes going on.
const char* BeginOnlineRejoin(const rm::OnlineRunCheckpoint& saved, const SavedOnlineRun& part, bool automatic, bool restart = false) {
    const auto id = static_cast<unsigned long long>(saved.first_epoch);
    if (saved.host) {
        // A public seat with the run's own build value: RE5's search lists no invite-only lobby (online_rejoin.h).
        g->onlineMenuMode = 3;
        if (!autopilot::OnlineFlowAvailable() || !online_sessions::RogueDiscoveryAvailable()) return "PUBLIC LOBBY UNAVAILABLE";
        online_sessions::ClearPrivateHostIntent();
        online_sessions::SetRejoinSearch(0);
        autopilot::SetOnlineHostStage(part.stage);
        if (part.arenas >= 0) online_sessions::SetHostRunArenas(part.arenas);
        // Its partner goes on from this same point, from its fight there too when this host's goes on from its own (card E).
        online_sessions::SetHostContinue(saved.first_epoch, part.Mark(), g->onlineContinue && !g->onlineContinue->fight.empty());
        online_sessions::SetHostRunAscension(saved.ascension);  // the saved run's level, not the menu's (OnlineHostedAscension)
        online_sessions::SetHostRunUnranked(saved.unranked);    // ... and its own kind (UNRANKED stays UNRANKED)
        online_sessions::SetHostRejoin(saved.first_epoch);
        host::ArmEarlyOnlineGate(part.stage);
        autopilot::SetOnlineMercenariesRole(0);
        g_rejoin.hosting = true;
        g_rejoin.searching = false;
        RM_LOGI("online rejoin: %s hosts the saved run %llu again at %s on %s, for the partner's rejoin search only",
                automatic ? "back in ONLINE CO-OP, this game" : "CONTINUE ONLINE RUN", id, savemark::Name(part.Mark()).c_str(),
                online_maps::Name(part.stage));
    } else {
        host::CancelEarlyOnlineGate();
        if (!autopilot::OnlineFlowAvailable() || !online_sessions::RogueWorldwideSearchAvailable()) {
            g->onlineMenuMode = 0;
            return "PUBLIC SEARCH UNAVAILABLE";
        }
        g->onlineMenuMode = 2;
        g->onlineMenuMessage.clear();
        online_sessions::ResetSearchStatus();
        online_sessions::ClearPrivateHostIntent();
        online_sessions::SetHostContinue(0);
        online_sessions::SetHostRejoin(0);
        online_sessions::SetRejoinSearch(saved.first_epoch);
        autopilot::SetOnlineMercenariesRole(1);
        autopilot::SetOnlineGuestMode(false, false);
        if (!restart) g_rejoin.wait.Start(Now());
        g_rejoin.searching = true;
        g_rejoin.hosting = false;
        RM_LOGI("online rejoin: %s looks for the host's lobby of the saved run %llu (%d s left of its %.0f)",
                restart ? "the search starts again and" : automatic ? "back in ONLINE CO-OP, this game" : "CONTINUE ONLINE RUN", id,
                g_rejoin.wait.SecondsLeft(Now()), online_rejoin::kWaitSeconds);
    }
    g_rejoin.run = saved.first_epoch;
    g_rejoin.inLobby = false;
    g_rejoin.readied = false;
    g_rejoin.partArenas = part.arenas;
    g_rejoin.stop = {};
    FillRejoinCard(saved);
    return nullptr;
}

// The partner's search over: nothing goes on by itself any more, CONTINUE ONLINE RUN stays in ONLINE CO-OP.
void EndOnlineRejoinSearch() {
    g_rejoin.searching = false;
    online_sessions::SetRejoinSearch(0);
    DropOnlineContinue();
}

// Game thread, each tick with g->mutex held (TickLocked): the landing after a stop, the host's lobby and the partner's wait.
void DriveOnlineRejoin(double now) {
    using Phase = autopilot::OnlineEntryPhase;
    using online_rejoin::Seen;
    using online_rejoin::Step;
    if (!g->run) return;
    const Phase phase = autopilot::OnlineEntryStatus();
    const bool atMenu = nativemenu::IsShowing(nativemenu::ScreenId::OnlineCoop) && nativemenu::MenuAtInput() && phase == Phase::Idle &&
                        !g->match.inMatch;
    if (!atMenu) g_rejoin.menuSince = -1.0;
    else if (g_rejoin.menuSince < 0.0) g_rejoin.menuSince = now;

    // The landing in ONLINE CO-OP after a stop that kept the run.
    if (g_rejoin.stop.noted && !g_rejoin.hosting && !g_rejoin.searching) {
        const auto* saved = g->run->OnlineContinue();
        const auto part = saved ? ReadSavedOnlineRun(*saved) : std::nullopt;
        online_rejoin::LandingView view;
        view.menuShown = atMenu;
        view.shownFor = atMenu ? now - g_rejoin.menuSince : 0.0;
        view.entryIdle = phase == Phase::Idle;
        view.keptRun = saved != nullptr && part.has_value();
        view.keptId = saved ? saved->first_epoch : 0;
        view.keptHost = saved && saved->host;
        view.flowAvailable = autopilot::OnlineFlowAvailable() && (view.keptHost ? online_sessions::RogueDiscoveryAvailable()
                                                                               : online_sessions::RogueWorldwideSearchAvailable());
        switch (online_rejoin::OnLanding(g_rejoin.stop, view, now)) {
            case online_rejoin::Landing::Wait: break;
            case online_rejoin::Landing::Forget:
                if (!g_rejoin.stop.leftByChoice)
                    RM_LOGI("online rejoin: nothing goes on by itself (%s)",
                            now - g_rejoin.stop.at > online_rejoin::kLandingWindowSeconds ? "ONLINE CO-OP did not come back in time"
                            : !view.keptRun || view.keptId != g_rejoin.stop.run       ? "the saved run is not there to go on with"
                                                                                      : "the online flow is not available");
                g_rejoin.stop = {};
                break;
            case online_rejoin::Landing::Host:
            case online_rejoin::Landing::Search: {
                g_rejoin.stop = {};
                const char* why = ArmOnlineContinue(*g->run, *saved) ? BeginOnlineRejoin(*saved, *part, true) : "SAVED RUN UNREADABLE";
                if (why) {
                    DropOnlineContinue();
                    g->toasts.Push(std::string("Rejoin not started: ") + why + ". CONTINUE ONLINE RUN stays in ONLINE CO-OP.");
                    RM_LOGW("online rejoin: not started: %s", why);
                    break;
                }
                nativemenu::RequestStartNativeMercenaries();
                return;  // the entry began after `phase` was read: the next tick sees it
            }
        }
    }

    // The handoff to RE5's flow is the menu's next frame; it is asked again while ONLINE CO-OP is still up with the entry
    // begun, so a frame that missed it does not leave the entry waiting behind the menu.
    if ((g_rejoin.hosting || g_rejoin.searching) && phase == Phase::Connecting && nativemenu::IsShowing(nativemenu::ScreenId::OnlineCoop) &&
        nativemenu::MenuAtInput())
        nativemenu::RequestStartNativeMercenaries();

    // The host's lobby of the saved run: the run's length held while it opens; over once the entry is (the arena began, or
    // the host left).
    if (g_rejoin.hosting) {
        if (phase == Phase::Connecting && g_rejoin.partArenas >= 0) online_sessions::SetHostRunArenas(g_rejoin.partArenas);
        if (phase == Phase::WaitingForPartner && !g_rejoin.inLobby) {
            g_rejoin.inLobby = true;
            RM_LOGI("online rejoin: the saved run's lobby is open; the partner's game finds it and rejoins with one press");
        }
        if (phase == Phase::Idle) {
            g_rejoin.hosting = false;
            online_sessions::SetHostRejoin(0);
            RM_LOGI("online rejoin: the host's lobby of the saved run is over (%s)", g->match.inMatch ? "the arena began" : "left");
        }
    }
    if (g_rejoin.inLobby && !g_rejoin.hosting && !g_rejoin.searching && phase == Phase::Idle) {
        g_rejoin.inLobby = false;
        g_rejoin.readied = false;
    }

    // The partner's wait: search again while the list is empty, start again after a failed search or join, give up after
    // five minutes; B (NOT NOW) leaves it.
    if (g_rejoin.searching) {
        const auto browser = autopilot::GetOnlineBrowser();
        Seen seen = Seen::Searching;
        switch (phase) {
            case Phase::Idle: seen = atMenu ? Seen::AtMenu : Seen::Away; break;
            case Phase::Returning: seen = Seen::Away; break;
            case Phase::Failed: seen = Seen::Failed; break;
            case Phase::Connecting:
                seen = browser.state == online_lobby::State::Joining   ? Seen::Joining
                       : browser.state == online_lobby::State::Browsing ? (browser.count > 0 ? Seen::Found : Seen::Empty)
                                                                       : Seen::Searching;
                break;
            case Phase::ChoosingStage:
            case Phase::WaitingForPartner:
            case Phase::Starting: seen = Seen::Lobby; break;
        }
        static Seen told = Seen::Searching;
        if (seen != told && (seen == Seen::Found || seen == Seen::Joining)) {
            RM_LOGI("online rejoin: %s", seen == Seen::Found ? "the host's lobby of the saved run is listed: REJOIN (A)" : "joining the host's lobby");
        }
        told = seen;
        switch (g_rejoin.wait.Next(seen, now)) {
            case Step::Wait: break;
            case Step::Refresh: autopilot::SubmitBrowserPointer({browser.revision, online_lobby::PointerAction::Refresh}); break;
            case Step::Cancel:
                RM_LOGI("online rejoin: the search or join failed; it starts again from ONLINE CO-OP (%d s left)", g_rejoin.wait.SecondsLeft(now));
                autopilot::CancelOnlineEntry();
                break;
            case Step::Restart: {
                const auto* saved = g->run->OnlineContinue();
                const auto part = saved ? ReadSavedOnlineRun(*saved) : std::nullopt;
                const char* why = !saved || !part || saved->first_epoch != g_rejoin.run || saved->host ? "the saved run is gone"
                                  : !ArmOnlineContinue(*g->run, *saved)                                 ? "SAVED RUN UNREADABLE"
                                                                                                        : BeginOnlineRejoin(*saved, *part, true, true);
                if (why) {
                    RM_LOGW("online rejoin: the search could not start again: %s", why);
                    EndOnlineRejoinSearch();
                    break;
                }
                nativemenu::RequestStartNativeMercenaries();
                break;
            }
            case Step::GiveUp:
                RM_LOGW("online rejoin: %.0f s without the host's lobby; CONTINUE ONLINE RUN stays in ONLINE CO-OP", online_rejoin::kWaitSeconds);
                g->toasts.Push("Your host did not come back in 5 minutes. CONTINUE ONLINE RUN in ONLINE CO-OP picks the run up later.");
                if (phase != Phase::Idle) autopilot::CancelOnlineEntry();
                EndOnlineRejoinSearch();
                break;
            case Step::Done:
                g_rejoin.searching = false;
                g_rejoin.inLobby = true;
                online_sessions::SetRejoinSearch(0);
                RM_LOGI("online rejoin: in the host's lobby of the saved run %llu", static_cast<unsigned long long>(g_rejoin.run));
                break;
            case Step::NotNow:
                RM_LOGI("online rejoin: NOT NOW: the search was left; CONTINUE ONLINE RUN stays in ONLINE CO-OP");
                EndOnlineRejoinSearch();
                break;
        }
    }
}

// The Rogue lobby's driver (game thread, g->mutex not held): true once, when a rejoin's lobby should go READY for the player
// (online_rejoin::AutoReady): the saved run is this lobby's and the player is not READY yet.
bool RejoinReadyDue() {
    std::lock_guard lock(g->mutex);
    if (!g->run || !g_rejoin.inLobby || g_rejoin.readied) return false;
    const bool continuing = OnlineLobbyContinue(*g->run, autopilot::OnlineEntryIsHost()) == LobbyContinue::Continuing;
    if (!online_rejoin::AutoReady(true, continuing, autopilot::RogueLobbyReady(), g_rejoin.readied)) return false;
    g_rejoin.readied = true;
    RM_LOGI("online rejoin: READY by itself in the saved run's lobby (%s)", autopilot::OnlineEntryIsHost() ? "host" : "partner");
    return true;
}

// The rejoin's card while its entry runs (the search, or the host's lobby opening), with the partner's time left; none else.
// g->mutex held.
std::optional<online_rejoin::Card> RejoinCardNow(double now) {
    if (!g_rejoin.hosting && !g_rejoin.searching) return std::nullopt;
    online_rejoin::Card card = g_rejoin.card;
    card.secondsLeft = g_rejoin.searching ? g_rejoin.wait.SecondsLeft(now) : 0;
    return card;
}

// The stopped arena's card: what happens to a kept run once ONLINE CO-OP opens. g->mutex held.
std::string KeptRunStopLine() {
    if (g_rejoin.stop.noted && !g_rejoin.stop.leftByChoice) return online_rejoin::StopLine(g_rejoin.stop.host);
    return "The run is saved: CONTINUE ONLINE RUN picks it up. ";
}
