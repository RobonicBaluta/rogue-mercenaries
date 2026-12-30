// The Rogue lobby's hello and the host's check of its partner (online_lobby_gate.h; 2026-12-10, from the 9 Dec tester logs:
// a player without the mod took SUPER HOT's public seat and the host's READY started the match with them). Included by
// mod.cpp after DriveOnlineWear; every line it logs begins "online lobby:".

namespace {
online_lobby_gate::Gate g_lobbyGate;
online_lobby_gate::Verdict g_lobbyGateVerdict = online_lobby_gate::Verdict::NoPartner;
online_costume::Hold g_lobbySeatHold = online_costume::Hold::None;
double g_lobbyPickAt = -1.0e9;  // the host's own last pick worn (online_costume::kPickSettles)
}  // namespace

// The host's start waits for a seat to hold the costume its player readied (online_costume_watch.h); for the lobby's note.
online_costume::Hold OnlineLobbySeatHold() { return g_lobbySeatHold; }

// The two seats' costumes against what the two players readied (2026-12-20: the daily's host loaded as Chris, not the day's
// Jill, and both were sent back to ONLINE CO-OP): while one differs the host's start waits here, in the lobby, where the
// costume goes out again, instead of a match whose start is refused. Every tick of the Rogue lobby, both roles (the partner's
// published costume is also what the match's setup corrects its seat with).
online_costume::Hold CheckLobbySeats(bool host, double now) {
    static std::string wear;
    static int wearCostume = -1;
    static double bothReadySince = -1.0;
    if (const std::string published = online_sessions::PartnerWear(); published != wear) {
        wear = published;
        const auto pick = ParseWear(wear);
        wearCostume = pick && g->content ? static_cast<int>(SkinCostume(*g->content, pick->skin)) : -1;
    }
    // A Steam partner card names one member, not necessarily native seat one.
    autopilot::SetPartnerPickCostume(host && autopilot::LobbyGroup() ? -1 : wearCostume);  // each tick: a new lobby forgets it (SetEntryPhase)
    static int worn = -1;
    if (const int now_ = autopilot::WornLobbyCostume(); std::exchange(worn, now_) != now_) g_lobbyPickAt = now;
    if (!host) return online_costume::Hold::None;
    const bool bothReady = autopilot::RogueLobbyReady() && autopilot::RogueLobbyPartnerState() == 2;
    if (!bothReady) bothReadySince = -1.0;
    else if (bothReadySince < 0.0) bothReadySince = now;
    if (autopilot::RogueLobbyPartnerState() < 0) return online_costume::Hold::None;  // nobody to start with
    return online_costume::StartHold(autopilot::WornLobbyCostume(), autopilot::LobbySeatCostume(), autopilot::PartnerPickCostume(),
                                     autopilot::RogueLobbyPartnerCostume(), !OnlineDailyHere(true).empty(),
                                     bothReady ? now - bothReadySince : 0.0);
}

// What the host's lobby shows of its partner (the partner card and the lobby's note); NoPartner outside the host's lobby.
online_lobby_gate::Verdict OnlineLobbyGateVerdict() { return g_lobbyGateVerdict; }

// Each tick: while this machine's Rogue lobby is up (both roles) its hello goes about once a second; the host steps its
// check of the partner, holds RE5's start while the partner has said none and, past the grace, says on its screen that the
// partner is refused. The check stands aside (no hold) when this machine cannot send on the session at all, and when
// adapter.json "online_lobby_check" is false.
void DriveOnlineLobbyGate(double now) {
    using namespace online_lobby_gate;
    static double nextHello = 0.0, lastSent = -1.0, heardAt = -1.0;
    static std::uint32_t heardTick = 0;
    static bool toldOff = false, toldNoSession = false, toldHostHeard = false;
    const bool lobby = autopilot::RogueLobbyActive() && g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6;
    if (!lobby) {
        g_lobbyCountdownSince = -1.0;
        online_sessions::SetHostCountdown(0);
        if (g_lobbyGateVerdict != Verdict::NoPartner || lastSent >= 0.0 || heardAt >= 0.0 || g_lobbySeatHold != online_costume::Hold::None) {
            autopilot::HoldHostStart(false);
            netprobe::ForgetLobbyHello();
        }
        g_lobbySeatHold = online_costume::Hold::None;
        g_lobbyGate = {};
        g_lobbyGateVerdict = Verdict::NoPartner;
        nextHello = 0.0;
        lastSent = heardAt = -1.0;
        heardTick = 0;
        toldOff = toldNoSession = toldHostHeard = false;
        return;
    }
    const bool host = autopilot::OnlineEntryIsHost();
    const bool partnerHere = !host || autopilot::RogueLobbyPartnerState() >= 0;
    const online_costume::Hold seats = CheckLobbySeats(host, now);
    if (seats != g_lobbySeatHold) {
        const auto was = std::exchange(g_lobbySeatHold, seats);
        if (seats == online_costume::Hold::None)
            RM_LOGI("online lobby: both seats hold what their players chose (this seat's slot %d, the partner's %d)%s", autopilot::LobbySeatCostume(),
                    autopilot::RogueLobbyPartnerCostume(), was == online_costume::Hold::None ? "" : "; the start can go on");
        else
            RM_LOGW("online lobby: the %s seat holds costume slot %d, not the chosen %d: the start waits for it",
                    seats == online_costume::Hold::Own ? "host's" : "partner's",
                    seats == online_costume::Hold::Own ? autopilot::LobbySeatCostume() : autopilot::RogueLobbyPartnerCostume(),
                    seats == online_costume::Hold::Own ? autopilot::WornLobbyCostume() : autopilot::PartnerPickCostume());
    }
    // STARTING IN 5 (the Online view's quick pick, 2026-12-24): once both are READY the host's start waits five seconds, the
    // count on both PCs (the guest reads it from the lobby's data); a READY taken back stops it.
    // REMOVE: the host's start waits while the removed partner leaves (their game reads it from the lobby's data).
    bool counting = false;
    const bool removing = host && online_sessions::RemovingPartner();
    const int players = autopilot::LobbyPlayers();
    const bool trial = online_sessions::TrialHost() || autopilot::LobbyGroup();
    const bool mismatch = host && trial && players >= 3 &&
        online_sessions::lobby_roster::Mismatch(online_sessions::LobbyRoster(), online_sessions::DiscoveryBuild(), autopilot::LobbyParty().present) >= 0;
    const bool waiting = host && (mismatch || !autopilot::entry::SavedPartyReady(online_sessions::SavedPartySize(), players) ||
                                 (trial && players >= 2 && !netprobe::AllLobbyGuestsHeard(players, g->onlineIdentity.modVersion)));
    if (host) {
        static int countingPlayers = 0;
        if (std::exchange(countingPlayers, players) != players)
            g_lobbyCountdownSince = -1.0;
        const bool bothReady = !removing && !waiting && autopilot::RogueLobbyReady() && autopilot::RogueLobbyPartnerState() == 2;
        if (!bothReady && g_lobbyCountdownSince >= 0.0) {
            if (lobbyrun::CountdownHolds(g_lobbyCountdownSince, now))
                RM_LOGI("online view: STARTING IN stopped: %s", removing ? "the host removes its partner" : "a READY was taken back");
            g_lobbyCountdownSince = -1.0;
        } else if (bothReady && g_lobbyCountdownSince < 0.0) {
            g_lobbyCountdownSince = now;
            RM_LOGI("online view: both READY: STARTING IN %d", static_cast<int>(lobbyrun::kCountdownSeconds));
        }
        online_sessions::SetHostCountdown(bothReady ? lobbyrun::CountdownLeft(g_lobbyCountdownSince, now) : 0, bothReady);
        counting = bothReady && lobbyrun::CountdownHolds(g_lobbyCountdownSince, now);
    }
    const auto holdStart = [&](bool gate) {
        // The partner's game sets this seat by the pick this PC published, which reaches it up to a second after RE5's own word.
        const bool settling = now - g_lobbyPickAt < online_costume::kPickSettles;
        autopilot::HoldHostStart(gate || waiting || settling || counting || removing || seats != online_costume::Hold::None,
                                 waiting    ? "every guest answers on this build"
                                 : gate       ? "the partner's Rogue hello is heard"
                                 : removing ? "the removed partner leaves"
                                 : counting ? "STARTING IN 5 runs out"
                                 : settling && seats == online_costume::Hold::None ? "the partner's game has this seat's last pick"
                                                                                   : "both seats hold what their players chose");
    };
    if (partnerHere && now >= nextHello && g->onlineIdentity.valid()) {
        nextHello = now + 1.0;
        if (netprobe::SendLobbyHello(g->onlineIdentity.modVersion)) lastSent = now;
    }
    const netprobe::LobbyHelloHeard heard = netprobe::LatestLobbyHello();
    if (heard.at && heard.at != heardTick) {
        heardTick = heard.at;
        heardAt = now;
    }
    if (!host) {
        if (heardAt >= 0.0 && !toldHostHeard) {
            toldHostHeard = true;
            RM_LOGI("online lobby: the host's Rogue hello heard (Rogue Mercenaries %s, this PC %s)", heard.modVersion.c_str(),
                    g->onlineIdentity.modVersion.c_str());
            onlinetry::Note("the host has Rogue Mercenaries " + heard.modVersion);
            // o-why: two versions can't play together; the player sees which one updates.
            if (const std::string why = joinreason::VersionsApart("The host", heard.modVersion, g->onlineIdentity.modVersion); !why.empty()) {
                g->toasts.Push(why);
            } else if (const std::string files = joinreason::BuildsApart("The host", online_sessions::HostLobbyBuild(),
                                                                          online_sessions::DiscoveryBuild(), true);
                       !files.empty()) {
                RM_LOGW("online lobby: the host's lobby is another build of the same version (%.80s)",
                        online_sessions::HostLobbyBuild().c_str());
                g->toasts.Push(files);
            }
        }
        return;
    }
    if (!g->settings.onlineLobbyCheck) {
        if (!toldOff) {
            toldOff = true;
            RM_LOGI("online lobby: the partner check is off (adapter.json online_lobby_check false); the start does not wait for it");
        }
        holdStart(false);
        g_lobbyGateVerdict = Verdict::NoPartner;
        return;
    }
    Verdict verdict = g_lobbyGate.Step(partnerHere, heardAt, now);
    // No hello of this machine's has gone out lately: the session cannot carry the check, so it stands aside.
    const bool canCheck = lastSent >= 0.0 && now - lastSent <= 3.0;
    if (partnerHere && !canCheck && verdict != Verdict::Rogue) {
        if (!toldNoSession) {
            toldNoSession = true;
            RM_LOGW("online lobby: the partner check stands aside: this PC could not send its Rogue hello (no live session yet)");
            onlinetry::Note("the partner check stood aside (no session to send the hello on)");
        }
        verdict = Verdict::Checking;
        holdStart(false);
    } else {
        holdStart(HoldsStart(verdict));
    }
    if (verdict == g_lobbyGateVerdict) return;
    const Verdict was = std::exchange(g_lobbyGateVerdict, verdict);
    switch (verdict) {
        case Verdict::NoPartner:
            RM_LOGI("online lobby: the partner left (they were %s); the seat is open again", Name(was));
            onlinetry::Note(std::string("the partner left (") + Name(was) + ")");
            break;
        case Verdict::Checking:
            RM_LOGI("online lobby: a partner joined; waiting up to %.0f s for their Rogue hello before the arena can start", kGraceSeconds);
            onlinetry::Note("a partner joined");
            break;
        case Verdict::Rogue:
            RM_LOGI("online lobby: the partner has Rogue Mercenaries %s (this PC %s)%s", heard.modVersion.c_str(),
                    g->onlineIdentity.modVersion.c_str(), was == Verdict::Refused ? "; no longer refused" : "");
            onlinetry::Note("the partner has Rogue Mercenaries " + heard.modVersion);
            if (was == Verdict::Refused) g->toasts.Push("Your partner's Rogue Mercenaries answered: the arena can start.");
            // o-why: two versions can't play together; the host sees which one updates.
            if (const std::string why = joinreason::VersionsApart("Your partner", heard.modVersion, g->onlineIdentity.modVersion);
                !why.empty())
                g->toasts.Push(why);
            break;
        case Verdict::Refused:
            RM_LOGW("online lobby: the partner said no Rogue hello in %.0f s (partner state %d): refused, the arena will not start with them",
                    kGraceSeconds, autopilot::RogueLobbyPartnerState());
            onlinetry::Note("no Rogue hello from the partner in " + std::to_string(static_cast<int>(kGraceSeconds)) + " s: refused (no mod?)");
            g->toasts.Push(joinreason::kPartnerNoMod);
            break;
    }
}
