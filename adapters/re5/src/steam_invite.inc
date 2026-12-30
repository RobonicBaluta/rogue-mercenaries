// Better join, its Steam half (desk better-join; the user's answers on the Better join workshop, 2026-12-24,
// https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD; the rules in online_invite.h). Included by mod.cpp after
// online_rejoin.inc.
//
//   invite "card": a friend's Steam invite on any screen. In the menus the box above the Rogue menu's main screen or ONLINE
//     CO-OP: who, their bust, their lobby, A JOIN, B NOT NOW. In a solo run a note at the top and the RUN card's JOIN (it leaves
//     with SAVE AND LEAVE, then joins at the menus). An online run or lobby is never left for it: its note says when it opens.
//     NOT NOW keeps it on ONLINE CO-OP: its A FRIEND'S INVITE door reads JOIN <NAME>'S GAME for the rest of its 5 minutes.
//   steamjoin "any": JOIN GAME on a friend's name (Steam's GameLobbyJoinRequested_t, the same as an invite accepted in Steam's
//     own UI): the box goes on by itself after its count, B stays. Steam's start of RE5 for a lobby (+connect_lobby): the same
//     once the Rogue menu opens; RE5's Launcher.exe drops the lobby's id, so the friend playing RE5 in a lobby is found in
//     Steam's friends list (several: a list).
//   A lobby that is not a Rogue lobby is left to RE5's own invite prompt, as before (online_sessions::HandInviteToRe5).
//
// Local to the player who is invited: the host's game sees a guest join as from A FRIEND'S INVITE (the invite's native
// join, online_sessions::ReplayQueuedInvite). Each step is logged as "invite box: ...".

struct SteamInviteState {
    onlineinvite::Kept kept;
    std::string name;                     // the friend's Steam name ("" not known)
    online_sessions::InvitedLobby lobby;  // the lobby as last read
    double askedAt = -1.0;                // Steam first asked for its data
    double lastAskAt = -1.0;              // ... and last (again every 3 s until it answers)
    double readAt = -1.0;                 // last read
    bool known = false;                   // its first answer logged
    bool shown = false;                   // the box was built on screen
    bool seen = false;                    // ... and the menu showed it
    double shownAt = -1.0;
    std::uint64_t shownTick = 0;
    int lastCount = -1;                   // the count's second last drawn
    bool dismissed = false;               // NOT NOW (B): no box again for it, ONLINE CO-OP's invite door keeps it
    bool menuOpened = false;              // the Rogue menu asked to open by itself (OpenOnPlayMenu) once
    bool ownOpen = false;                 // ... and that ask is this invite's (taken back when it goes)
    onlineinvite::Where noted = onlineinvite::Where::Menus;  // where its note was last said (Menus: none)
    bool joinAfterLeave = false;          // the RUN card's JOIN: SAVE AND LEAVE, then the join at the menus
    // Steam's start (+connect_lobby).
    bool startRead = false;
    double startLookUntil = -1.0;         // the friends' lobbies looked for until then (the lobby's id dropped)
    double startLookAt = -1.0;
    double clickWaitUntil = -1.0;         // ... after the server's "clicked" answers (a JOIN link's lobby first), or this time
    std::vector<online_sessions::FriendLobby> choices;  // several friends in a lobby: the box lists them
    std::vector<std::string> choiceNames;
    double choicesAt = -1.0;              // when they were listed (5 minutes, as an invite)
};
SteamInviteState g_invite;
// The invite rows the RUN card shows (0 or 2): set by the tick alone (DriveSteamInvite), which redraws the card when it
// changes, so the card as drawn, its builds in a press (the test build's rows, TestBuildDecide) and RunCardDecide's map all
// read the same rows (the second read, 2026-12-24: an invite coming while the card was open moved every row by two).
int g_runCardInviteRows = 0;
double g_inviteHandoffUntil = -1.0;   // a JOIN from the tick: RE5's flow asked for again until it starts (or this time)

void ForgetInvite(const char* why) {
    auto& s = g_invite;
    if (!s.kept.Any() && s.choices.empty()) return;
    if (why) RM_LOGI("invite box: %s's invite (lobby %llu) is gone: %s", s.name.empty() ? "a friend" : s.name.c_str(),
                     static_cast<unsigned long long>(s.kept.lobby), why);
    nativemenu::CancelOpenAbove(nativemenu::ScreenId::InviteCard);
    if (s.ownOpen) nativemenu::CancelOpenOnPlayMenuOf(nativemenu::ScreenId::Main);  // not opening the Rogue menu for nothing
    const bool startRead = s.startRead;
    s = SteamInviteState{};
    s.startRead = startRead;
}

// The Rogue menu opens by itself at the next Play menu, for the box: only while nothing else waits to open there (a run's
// results, ONLINE CO-OP after an online run); the box then opens above Main or ONLINE CO-OP when the player is there.
void OpenRogueMenuForInvite(const char* why) {
    auto& s = g_invite;
    if (s.menuOpened) return;
    s.menuOpened = true;
    s.ownOpen = nativemenu::OpenOnPlayMenuIfFree(nativemenu::ScreenId::Main);
    RM_LOGI("invite box: %s: %s", why, s.ownOpen ? "the Rogue menu opens with it when the Play menu comes up"
                                                 : "another Rogue screen opens first at the Play menu; the box follows at the main screen");
}

onlineinvite::Facts InviteFacts() {
    const auto& l = g_invite.lobby;
    onlineinvite::Facts f;
    f.known = l.known;
    f.rogue = l.rogue;
    f.otherVersion = l.listing.fit == online_lobby::Fit::OtherVersion;
    f.otherFiles = l.listing.fit == online_lobby::Fit::OtherFiles;
    f.version = l.listing.version;
    f.members = l.members;
    f.trial = l.trial;
    f.starting = l.starting;
    f.stage = l.listing.stage;
    if (f.stage >= 0) f.arena = online_maps::Name(f.stage);
    f.arenas = l.listing.arenas;
    f.ascension = l.listing.ascension;
    f.unranked = l.listing.unranked;
    f.savedArena = l.listing.savedArena;
    f.daily = l.daily;
    if (l.known && !l.listing.wear.empty()) {
        const online_lobby::HostLook look = HostLookOf(l.listing.wear, l.listing.perks);
        f.character = look.character;
        f.skin = look.skin;
    }
    return f;
}

int InviteBust() {
    const auto& l = g_invite.lobby;
    return l.known && !l.listing.wear.empty() ? HostLookOf(l.listing.wear, l.listing.perks).portrait : -1;
}

std::string InviteName() {
    auto& s = g_invite;
    if (!s.name.empty()) return s.name;
    if (s.kept.from) s.name = online_sessions::FriendName(s.kept.from);
    if (s.name.empty() && s.lobby.owner) s.name = online_sessions::FriendName(s.lobby.owner);
    return s.name;
}

// The invite's JOIN, as ONLINE CO-OP's A FRIEND'S INVITE starts it, with the kept invite going in as Steam's accept in
// place of Steam's overlay (autopilot's invite wait, online_sessions::ReplayQueuedInvite).
nativemenu::Decision StartInviteJoin(const char* by) {
    using nativemenu::Outcome;
    using nativemenu::ScreenId;
    nativemenu::Decision d;
    auto& s = g_invite;
    const std::uint64_t lobby = s.kept.lobby, from = s.kept.from;
    if (!lobby || !autopilot::OnlineInviteFlowAvailable()) {
        g->onlineMenuMode = 0;
        g->onlineMenuMessage = "STEAM INVITES UNAVAILABLE";
        onlinetry::Note("a Steam invite (the invite box): invites unavailable");
        RM_LOGW("invite box: %s: the online invite flow is not available", by);
        d.outcome = Outcome::Push;
        d.next = ScreenId::OnlineStatus;
        return d;
    }
    DropOnlineContinue();  // a new run, not the saved one (as A FRIEND'S INVITE)
    host::CancelEarlyOnlineGate();
    g->onlineMenuMode = 6;
    g->onlineMenuMessage = "STEAM INVITE";
    online_sessions::ClearPrivateHostIntent();
    autopilot::SetOnlineMercenariesRole(1);
    autopilot::SetOnlineGuestMode(false, true);
    online_sessions::QueueInviteReplay(lobby, from);
    RM_LOGI("invite box: JOIN (%s): %s's lobby %llu goes to RE5's invite join (%s)", by, InviteName().empty() ? "a friend" : s.name.c_str(),
            static_cast<unsigned long long>(lobby), onlineinvite::HowName(s.kept.how));
    onlinetry::Note("a Steam invite (the invite box)");
    ForgetInvite(nullptr);
    d.outcome = Outcome::StartNativeMercenaries;
    return d;
}

// Where the player is now (online_invite.h Where).
onlineinvite::Where InviteWhere() {
    using nativemenu::ScreenId;
    const bool entryIdle = autopilot::OnlineEntryStatus() == autopilot::OnlineEntryPhase::Idle;
    const bool menuUp = nativemenu::MenuAtInput();
    // RE5's own menus with the Rogue menu not up count as the menus: the Rogue menu opens by itself with the box (OpenOnPlayMenu).
    const bool atMain = !menuUp || nativemenu::IsShowing(ScreenId::Main) || nativemenu::IsShowing(ScreenId::OnlineCoop) ||
                        nativemenu::IsShowing(ScreenId::InviteCard);
    return onlineinvite::WhereNow(g->match.inMatch, IsOnlineMercenaries(), entryIdle, atMain);
}

// The kept invite whose box opens in the menus (not NOT NOW'd, its lobby read or 3 s asked).
bool InviteCardDue() {
    const auto& s = g_invite;
    return (s.kept.Any() || !s.choices.empty()) && !s.dismissed && !s.joinAfterLeave &&
           (s.lobby.known || !s.choices.empty() || (s.askedAt >= 0.0 && Now() - s.askedAt >= 3.0));
}

void TakeInvite(std::uint64_t lobby, std::uint64_t from, onlineinvite::How how, double now) {
    auto& s = g_invite;
    const onlineinvite::How before = s.kept.how;
    const onlineinvite::Merge m = onlineinvite::MergeHeard(s.kept, lobby, from, how, now);
    if (m == onlineinvite::Merge::Same) {
        if (s.kept.how != before) RM_LOGI("invite box: the same invite, now %s", onlineinvite::HowName(s.kept.how));
        return;
    }
    const onlineinvite::Kept kept = s.kept;
    const bool startRead = s.startRead, menuOpened = s.menuOpened, ownOpen = s.ownOpen;
    nativemenu::CancelOpenAbove(nativemenu::ScreenId::InviteCard);
    s = SteamInviteState{};
    s.kept = kept;
    s.startRead = startRead;
    s.menuOpened = menuOpened;  // its ask to open the Rogue menu still waits for this one
    s.ownOpen = ownOpen;
    online_sessions::RequestLobbyInfo(lobby);
    s.askedAt = now;
    s.lastAskAt = now;
    if (nativemenu::IsShowing(nativemenu::ScreenId::InviteCard)) nativemenu::RequestRefresh();  // the box on screen: the new one
    RM_LOGI("invite box: %s (%s) from %s for lobby %llu, heard in %s", m == onlineinvite::Merge::Again ? "again" : "new",
            onlineinvite::HowName(how), InviteName().empty() ? "a friend not named yet" : s.name.c_str(),
            static_cast<unsigned long long>(lobby), onlineinvite::WhereName(InviteWhere()));
}

// Steam's start for a lobby (+connect_lobby), read once at the first tick: its lobby, or the friends' lobbies looked for.
void ReadSteamStart(double now) {
    auto& s = g_invite;
    if (s.startRead) return;
    s.startRead = true;
    const char* line = GetCommandLineA();
    const onlineinvite::StartArg arg = onlineinvite::ConnectLobbyArg(line ? std::string_view(line) : std::string_view());
    if (!arg.asked) return;
    if (arg.lobby) {
        RM_LOGI("invite box: Steam started RE5 for lobby %llu (+connect_lobby)", static_cast<unsigned long long>(arg.lobby));
        TakeInvite(arg.lobby, 0, onlineinvite::How::Started, now);
        return;
    }
    s.startLookUntil = now + 45.0;  // Steam's friends list fills in a few seconds after the start
    g_lobbyPost.askClicked = true;  // and a JOIN link clicked on Discord: the server says which lobby (DriveLobbyPost)
    s.clickWaitUntil = now + 15.0;  // its answer first: the friends' list only then (or the server not answering)
    RM_LOGI("invite box: Steam started RE5 to join a friend (+connect_lobby without its lobby: RE5's Launcher.exe drops it): looking "
            "for the friend's lobby in Steam's friends list, and asking the server whether a JOIN link was clicked here");
}

// The server's "clicked" answer (mod.cpp LobbyPostTakes): a JOIN link on Discord sent this place to `lobby` in the last 3
// minutes, so this start was for it (the player who clicked need not be the host's friend). It wins over the friends' list.
void TakeClickedLobby(std::uint64_t lobby) {
    auto& s = g_invite;
    s.clickWaitUntil = -1.0;
    if (!lobby || (s.kept.Any() && s.kept.lobby == lobby)) return;
    if (s.kept.Any() || !s.choices.empty()) {  // the friends' list answered first (the server was slow): that one stays
        RM_LOGI("invite box: the JOIN link's lobby %llu came after a friend's lobby was taken: not a second join",
                static_cast<unsigned long long>(lobby));
        return;
    }
    s.startLookUntil = -1.0;
    s.choices.clear();
    s.choiceNames.clear();
    RM_LOGI("invite box: Steam's start was for lobby %llu (its JOIN link clicked on Discord)", static_cast<unsigned long long>(lobby));
    TakeInvite(lobby, 0, onlineinvite::How::Started, Now());
}

void LookForStartLobby(double now) {
    auto& s = g_invite;
    if (s.startLookUntil < 0.0 || s.kept.Any() || now - s.startLookAt < 2.0) return;
    // The server's "clicked" first (asked once the leaderboards load): a JOIN link's lobby is the one this start was for.
    if (now < s.clickWaitUntil && (g_lobbyPost.askClicked || g_lobbyPost.clickCall != 0)) return;
    s.startLookAt = now;
    const auto found = online_sessions::FriendsInLobbies();
    if (found.size() == 1) {
        s.startLookUntil = -1.0;
        RM_LOGI("invite box: Steam's start: the friend in a lobby found (lobby %llu)", static_cast<unsigned long long>(found.front().lobby));
        TakeInvite(found.front().lobby, found.front().person, onlineinvite::How::Started, now);
        return;
    }
    if (found.size() > 1) {
        s.startLookUntil = -1.0;
        s.choices = found;
        s.choicesAt = now;
        s.choiceNames.clear();
        for (const auto& f : found) {
            std::string name = online_sessions::FriendName(f.person);
            s.choiceNames.push_back(name.empty() ? "A FRIEND" : onlineinvite::AsciiUpper(name));
        }
        RM_LOGI("invite box: Steam's start: %zu friends are in a lobby: the box lists them", found.size());
        return;
    }
    if (now >= s.startLookUntil) {
        s.startLookUntil = -1.0;
        g->toasts.Push("Steam started RE5 to join a friend, but no friend's lobby was found. ONLINE CO-OP > A FRIEND'S INVITE "
                       "takes their next invite.", 12.0);
        RM_LOGI("invite box: Steam's start: no friend in a lobby found in 45 s");
    }
}

// Each tick (g->mutex held).
void DriveSteamInvite(double now) {
    using nativemenu::ScreenId;
    auto& s = g_invite;
    online_sessions::HearInvites();
    ReadSteamStart(now);
    // A JOIN from the tick (the RUN card's, back at the menus): RE5's flow is asked for again while the Rogue menu is still up
    // with the entry begun, as the rejoin does (a frame that missed it does not leave the entry waiting behind the menu).
    if (g_inviteHandoffUntil >= 0.0) {
        if (now > g_inviteHandoffUntil || autopilot::OnlineEntryStatus() != autopilot::OnlineEntryPhase::Connecting) g_inviteHandoffUntil = -1.0;
        else if (nativemenu::MenuAtInput() && (nativemenu::IsShowing(ScreenId::Main) || nativemenu::IsShowing(ScreenId::OnlineCoop)))
            nativemenu::RequestStartNativeMercenaries();
    }
    // The RUN card's rows (g_runCardInviteRows): an invite coming or going redraws the open card (a fight's screen, match_ui).
    if (const int rows = InviteRunCardRows(); rows != g_runCardInviteRows) {
        g_runCardInviteRows = rows;
        matchui::RequestRefresh();
    }
    for (const auto& h : online_sessions::TakeHeardInvites())
        TakeInvite(h.lobby, h.from, h.accepted ? onlineinvite::How::Accepted : onlineinvite::How::Invited, now);
    LookForStartLobby(now);
    if (!s.kept.Any() && s.choices.empty()) return;
    if (s.kept.Any() ? onlineinvite::Expired(s.kept, now) : onlineinvite::ListExpired(s.choicesAt, now)) {
        ForgetInvite("5 minutes went by");
        return;
    }
    // Its lobby: read twice a second until Steam answers (asked again after 3 s), then every 2 s (its seats can change).
    if (s.kept.Any() && now - s.readAt >= (s.lobby.known ? 2.0 : 0.5)) {
        s.readAt = now;
        s.lobby = online_sessions::ReadInvitedLobby(s.kept.lobby);
        if (!s.lobby.known && now - s.lastAskAt >= 3.0) {  // Steam not up yet at a start by Steam, or the answer lost
            s.lastAskAt = now;
            online_sessions::RequestLobbyInfo(s.kept.lobby);
        }
        if (s.lobby.known && !s.known) {
            s.known = true;
            const onlineinvite::Facts f = InviteFacts();
            RM_LOGI("invite box: lobby %llu answered: %s, %d player(s), %s, arena %s, %s", static_cast<unsigned long long>(s.kept.lobby),
                    f.rogue ? "a Rogue lobby" : "not a Rogue lobby", f.members, onlineinvite::CanName(onlineinvite::CanJoin(f)),
                    f.arena.empty() ? "not said" : f.arena.c_str(), onlineinvite::RunLine(f).c_str());
            if (s.shown) nativemenu::RequestRefresh();
        }
    }
    // Not a Rogue lobby: RE5's own prompt for an accepted one, as before this mod took invites; Steam's own UI for an invite.
    if (s.kept.Any() && s.lobby.known && !s.lobby.rogue) {
        if (s.kept.how != onlineinvite::How::Invited && online_sessions::HandInviteToRe5(s.kept.lobby, s.kept.from)) {
            ForgetInvite("not a Rogue lobby (RE5's own invite prompt has it)");
        } else {
            ForgetInvite("not a Rogue lobby (left to Steam)");
        }
        return;
    }
    const onlineinvite::Where where = InviteWhere();
    const onlineinvite::Show show = onlineinvite::ShowFor(where);
    // Its note where the box can't open (once per place).
    if (onlineinvite::NoteDue(where, s.noted, s.dismissed, s.joinAfterLeave)) {
        s.noted = where;
        const std::string note = onlineinvite::NoteFor(where, InviteName());
        if (!note.empty()) g->toasts.Push(note, 12.0);
        RM_LOGI("invite box: it waits in %s (%s)", onlineinvite::WhereName(where), note.c_str());
    }
    if (show != onlineinvite::Show::Card) return;
    const bool atMain = nativemenu::MenuAtInput() && (nativemenu::IsShowing(ScreenId::Main) || nativemenu::IsShowing(ScreenId::OnlineCoop));
    // The RUN card's JOIN: back at the menus after SAVE AND LEAVE, the join goes by itself.
    if (s.joinAfterLeave) {
        if (!atMain) {
            if (!nativemenu::MenuAtInput()) OpenRogueMenuForInvite("the RUN card's JOIN, the run left");
            return;
        }
        if (!autopilot::OnlineInviteFlowAvailable()) {
            g->toasts.Push("Steam invites are not available now: your friend's invite was not answered.", 8.0);
            ForgetInvite("the RUN card's JOIN at the menus: the online invite flow is not available");
            return;
        }
        if (const onlineinvite::Can can = onlineinvite::CanJoin(InviteFacts()); can != onlineinvite::Can::Join) {
            s.joinAfterLeave = false;  // the box opens instead (next tick), with its reason
            RM_LOGI("invite box: the RUN card's JOIN at the menus: their lobby can't be joined now (%s): the box says why",
                    onlineinvite::CanName(can));
            return;
        }
        if (StartInviteJoin("the RUN card's JOIN, back at the menus").outcome == nativemenu::Outcome::StartNativeMercenaries) {
            nativemenu::RequestStartNativeMercenaries();
            g_inviteHandoffUntil = now + 3.0;
        }
        return;
    }
    const bool showing = nativemenu::IsShowing(ScreenId::InviteCard);
    if (showing) s.seen = true;
    // B on the box (or the menu closed with it): NOT NOW.
    if (s.shown && !showing && (s.seen || now - s.shownAt > 3.0)) {
        if (!s.kept.Any()) {
            ForgetInvite("B on JOIN WHICH FRIEND? (nobody joined)");
            return;
        }
        s.dismissed = true;
        RM_LOGI("invite box: NOT NOW (B): it stays on ONLINE CO-OP's invite door for %d s", onlineinvite::SecondsLeft(s.kept, now));
        return;
    }
    if (!InviteCardDue() || s.shown) {
        // The count of a yes already said in Steam: its line each second.
        if (showing && s.kept.Any()) {
            const int left = onlineinvite::GoLeft(s.shownAt, now);
            if (left != s.lastCount) {
                s.lastCount = left;
                nativemenu::RequestRefresh();
            }
        }
        return;
    }
    if (!nativemenu::MenuAtInput()) {
        OpenRogueMenuForInvite("the box waits for the Rogue menu");  // the box above its main screen (SteamInviteScreen)
        return;
    }
    if (atMain) nativemenu::OpenAbove(ScreenId::InviteCard);
}

// The box (ScreenId::InviteCard).
nativemenu::Screen InviteCardScreen() {
    using nativemenu::Item;
    auto& s = g_invite;
    nativemenu::Screen screen;
    screen.motion = "invite card";
    const double now = Now();
    if (!s.shown) {
        s.shown = true;
        s.shownAt = now;
        s.shownTick = GetTickCount64();
        RM_LOGI("invite box: shown (%s)", s.choices.empty() ? onlineinvite::HowName(s.kept.how) : "Steam's start, several friends");
    }
    if (!s.kept.Any() && !s.choices.empty()) {
        // Steam started RE5 for a friend's lobby and several friends are in one: which.
        screen.header = "JOIN WHICH FRIEND?";
        for (std::size_t i = 0; i < s.choices.size(); ++i) {
            Item row{"JOIN " + s.choiceNames[i] + "'S GAME", "Steam started RE5 to join a friend's game.\nThese friends are in an RE5 lobby now.",
                     false, 0, "person"};
            row.key = "invite:choice/" + std::to_string(i);
            screen.items.push_back(std::move(row));
        }
        Item stay{"STAY IN THE MENUS", "Joins nobody. A friend's invite still opens this box.", false, 0, ""};
        stay.key = "invite:stay";
        screen.items.push_back(std::move(stay));
        return screen;
    }
    screen.confirm = true;  // the confirm card's look: A JOIN, B NOT NOW
    screen.header = onlineinvite::Header(s.kept.how, InviteName());
    const onlineinvite::Facts f = InviteFacts();
    const onlineinvite::Can can = onlineinvite::CanJoin(f);
    const bool goes = onlineinvite::GoesByItself(s.kept.how, can);
    const int left = onlineinvite::GoLeft(s.shownAt, now);
    std::string text = onlineinvite::CardText(f, s.kept.how, left);
    const onlineinvite::Where where = InviteWhere();
    if (where == onlineinvite::Where::Menus && g->run && g->run->HasActiveRun() == false && g->run->OnlineContinue() != nullptr)
        text += "\nYour saved online run waits: CONTINUE ONLINE RUN goes on with it later.";
    Item join{"JOIN", text, can != onlineinvite::Can::Join, 0, ""};
    join.key = "invite:join";
    screen.items.push_back(std::move(join));
    Item later{"NOT NOW", text + (text.empty() ? "" : "\n") + "It stays on ONLINE CO-OP for its 5 minutes.", false, 0, ""};
    later.key = "invite:later";
    screen.items.push_back(std::move(later));
    screen.focus = "invite:join";
    screen.portrait = InviteBust();
    if (screen.portrait < 0 && f.stage >= 0) screen.stage = f.stage;
    if (goes) screen.goAt = s.shownTick + static_cast<std::uint64_t>(onlineinvite::kGoSeconds) * 1000;
    return screen;
}

// ONLINE CO-OP's A FRIEND'S INVITE door reads JOIN <NAME>'S GAME while an invite is kept.
bool InviteRowKept() { return g_invite.kept.Any() && !g_invite.joinAfterLeave && !onlineinvite::Expired(g_invite.kept, Now()); }

// Model::Build's, after the new version's card: the box when the Rogue menu opens, the box itself, ONLINE CO-OP's invite door.
void SteamInviteScreen(nativemenu::ScreenId id, nativemenu::Screen& screen) {
    using nativemenu::ScreenId;
    if (id == ScreenId::Main && InviteCardDue() && !g_invite.shown && !g->match.inMatch &&
        autopilot::OnlineEntryStatus() == autopilot::OnlineEntryPhase::Idle)
        screen.openAbove = static_cast<int>(ScreenId::InviteCard);  // before the others: an invite waits 5 minutes at most
    else if (id == ScreenId::InviteCard)
        screen = InviteCardScreen();
    else if (id == ScreenId::OnlineCoop && InviteRowKept()) {
        for (nativemenu::Item& row : screen.items) {
            if (row.key != "online:invite") continue;  // the Online view's small door (its Decide: InviteDoorJoin)
            const onlineinvite::Facts f = InviteFacts();
            const onlineinvite::Can can = onlineinvite::CanJoin(f);
            const std::string name = InviteName();
            row.label = "JOIN " + (name.empty() ? std::string("A FRIEND") : onlineinvite::AsciiUpper(name)) + "'S GAME";
            row.help = onlineinvite::CardText(f, onlineinvite::How::Invited, 0) + "\nTheir invite waits " +
                       std::to_string(onlineinvite::SecondsLeft(g_invite.kept, Now())) + " s more.";
            row.detail = "STEAM INVITE";
            row.locked = row.locked || can != onlineinvite::Can::Join;
            break;
        }
    }
}

// ONLINE CO-OP's A FRIEND'S INVITE door while an invite is kept (mod.cpp's door Decide asks InviteRowKept first).
nativemenu::Decision InviteDoorJoin() {
    nativemenu::Decision d;
    if (onlineinvite::CanJoin(InviteFacts()) != onlineinvite::Can::Join) {
        d.outcome = nativemenu::Outcome::Denied;
        return d;
    }
    return StartInviteJoin("ONLINE CO-OP's invite door");
}

// Model::Decide's for the box (true: `d` says what came of it).
bool SteamInviteDecide(nativemenu::ScreenId id, int index, nativemenu::Decision& d) {
    using nativemenu::Outcome;
    using nativemenu::ScreenId;
    auto& s = g_invite;
    if (id != ScreenId::InviteCard) return false;
    if (!s.kept.Any() && !s.choices.empty()) {
        if (index >= 0 && index < static_cast<int>(s.choices.size())) {
            const online_sessions::FriendLobby pick = s.choices[static_cast<std::size_t>(index)];
            RM_LOGI("invite box: Steam's start: the player chose friend %d of %zu", index + 1, s.choices.size());
            TakeInvite(pick.lobby, pick.person, onlineinvite::How::Started, Now());
            d.outcome = Outcome::Refresh;  // the box for that one (its lobby read, its count)
            d.focus = "invite:join";       // the cursor on JOIN, not the row it was on (its count presses the cursor's row)
            return true;
        }
        RM_LOGI("invite box: Steam's start: STAY IN THE MENUS");
        ForgetInvite(nullptr);
        d.outcome = Outcome::Back;
        return true;
    }
    if (index == 0 && s.kept.Any()) {
        if (onlineinvite::CanJoin(InviteFacts()) != onlineinvite::Can::Join) {
            d.outcome = Outcome::Denied;
            return true;
        }
        d = StartInviteJoin(GetTickCount64() >= s.shownTick + static_cast<std::uint64_t>(onlineinvite::kGoSeconds) * 1000 &&
                                    onlineinvite::GoesByItself(s.kept.how, onlineinvite::Can::Join)
                                ? "the box, by itself after its count"
                                : "the box's A");
        return true;
    }
    s.dismissed = true;
    RM_LOGI("invite box: NOT NOW: it stays on ONLINE CO-OP's invite door for %d s", onlineinvite::SecondsLeft(s.kept, Now()));
    d.outcome = Outcome::Back;
    return true;
}

// Model::Press's for the box: every button but View stays on it (MUSIC over it would leave it).
bool SteamInvitePress(nativemenu::ScreenId id, const std::string& button) {
    return id == nativemenu::ScreenId::InviteCard && button != "VIEW";
}

// The RUN card's rows while an invite waits in a solo run (the RUN card is offline only): JOIN <NAME>'S GAME (held: it leaves
// with SAVE AND LEAVE, then joins at the menus) and NOT NOW, on top. 0 while none.
int InviteRunCardRows() {
    return g_invite.kept.Any() && !g_invite.joinAfterLeave && !g_invite.dismissed && !onlineinvite::Expired(g_invite.kept, Now()) &&
                   InviteWhere() == onlineinvite::Where::SoloRun
               ? 2
               : 0;
}

void InsertInviteRunCardRows(nativemenu::Screen& screen, bool active) {
    if (g_runCardInviteRows == 0) return;  // the rows the tick set, as drawn (their presses check the invite)
    const onlineinvite::Facts f = InviteFacts();
    const onlineinvite::Can can = onlineinvite::CanJoin(f);
    const std::string name = InviteName();
    const std::string who = name.empty() ? std::string("A FRIEND") : onlineinvite::AsciiUpper(name);
    std::string text = onlineinvite::CardText(f, onlineinvite::How::Invited, 0);
    nativemenu::Item join{"JOIN " + who + "'S GAME",
                          text + (text.empty() ? "" : "\n") + "Hold: leaves with your run saved (SAVE AND LEAVE), then joins them.",
                          !active || can != onlineinvite::Can::Join || !autopilot::OnlineInviteFlowAvailable(), 0, "person"};
    join.hold = 1.0f;
    join.key = "invite:run/join";
    nativemenu::Item later{"NOT NOW", "Their invite stays on ONLINE CO-OP for " +
                                          std::to_string(onlineinvite::SecondsLeft(g_invite.kept, Now())) + " s.",
                           false, 0, ""};
    later.key = "invite:run/later";
    screen.items.insert(screen.items.begin(), {std::move(join), std::move(later)});
}

// The invite rows on the RUN card (g_runCardInviteRows, the tick's): its Decide maps its rows by them.
int InviteRunCardBuiltRows() { return g_runCardInviteRows; }

// The RUN card's JOIN (the SAVE AND LEAVE that follows is the card's own) and NOT NOW.
bool InviteRunCardJoin() {
    if (!g_invite.kept.Any() || onlineinvite::CanJoin(InviteFacts()) != onlineinvite::Can::Join || !autopilot::OnlineInviteFlowAvailable())
        return false;
    g_invite.joinAfterLeave = true;
    g_invite.menuOpened = false;
    RM_LOGI("invite box: the RUN card's JOIN: SAVE AND LEAVE, then the join at the menus");
    return true;
}
void InviteRunCardNotNow() {
    g_invite.dismissed = true;
    g_invite.noted = onlineinvite::Where::SoloRun;
    RM_LOGI("invite box: the RUN card's NOT NOW: it stays on ONLINE CO-OP's invite door for %d s",
            onlineinvite::SecondsLeft(g_invite.kept, Now()));
}
