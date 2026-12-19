// The Rogue lobby's hello and the host's check of its partner (online_lobby_gate.h; 2026-12-10, from the 9 Dec tester logs:
// a player without the mod took SUPER HOT's public seat and the host's READY started the match with them). Included by
// mod.cpp after DriveOnlineWear; every line it logs begins "online lobby:".

namespace {
online_lobby_gate::Gate g_lobbyGate;
online_lobby_gate::Verdict g_lobbyGateVerdict = online_lobby_gate::Verdict::NoPartner;
}  // namespace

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
        if (g_lobbyGateVerdict != Verdict::NoPartner || lastSent >= 0.0 || heardAt >= 0.0) {
            autopilot::HoldHostStart(false);
            netprobe::ForgetLobbyHello();
        }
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
        autopilot::HoldHostStart(false);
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
        autopilot::HoldHostStart(false);
    } else {
        autopilot::HoldHostStart(HoldsStart(verdict));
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
