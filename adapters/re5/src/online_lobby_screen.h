#pragma once

#include <algorithm>
#include <array>
#include <memory>
#include <string>

#include "native_menu.h"
#include "online_lobby_browser.h"
#include "online_lobby_input.h"
#include "online_maps.h"
#include "online_rejoin.h"
#include "online_sessions.h"

namespace rmre5::online_lobby {

// What this machine makes of a listed host's pick (the menus fill it from the content: mod.cpp HostLookOf).
struct HostLook {
    std::string character, skin;  // "HUNK", "RE2 Remake" (empty: not known here)
    int portrait = -1;            // its bust: what this PC shows (the slot's own when the mod is missing here)
    std::string missing, seenAs;  // MODEL MISSING's line and what is shown instead (empty: none)
    std::vector<nativemenu::LobbyPerk> perks;
    std::shared_ptr<const namelook::Look> look;  // the host's Season Shop look (none: plain)
};
struct HostLooks {
    std::array<HostLook, kMaxRows> rows;  // by native row
    HostLook joining;                     // Browser::joining's
};

// One host as Browse Hosts shows it.
inline nativemenu::BrowseHost BrowseHostOf(const Row& r, int index, const HostLook* look) {
    nativemenu::BrowseHost h;
    h.name = r.DisplayName(index);
    if (r.members && r.members <= 4 && r.capacity >= 2 && r.capacity <= 4) h.seats = std::to_string(r.members) + "/" + std::to_string(r.capacity);
    if (look) {
        h.character = look->character;
        h.skin = look->skin;
        h.portrait = look->portrait;
        h.missing = look->missing;
        h.seenAs = look->seenAs;
        h.perks = look->perks;
        h.look = look->look;
    }
    if (online_maps::Supported(r.stage)) {
        h.stage = r.stage;
        h.arena = online_maps::Name(r.stage);
    }
    h.run = RunLabel(r.arenas);
    h.ascension = r.ascension;
    h.unranked = r.unranked;
    h.bingo = r.bingo;
    h.savedArena = r.savedArena;
    h.ping = r.ping;
    h.blocked = FitLabel(r.fit, r.version);
    if (h.blocked.empty() && r.Full()) h.blocked = "ROOM FULL";
    return h;
}

// The joining card's screen: the host (as it was chosen) big, the steps (q-joining); Quick Join's pick before it joins
// counts down (q-quick).
inline void JoiningCard(nativemenu::Screen& screen, const Row& row, int index, const HostLook* look, int step, std::string countdown) {
    auto browse = std::make_shared<nativemenu::Browse>();
    browse->hosts.push_back(BrowseHostOf(row, index, look));
    browse->step = step;
    browse->countdown = std::move(countdown);
    screen.panel = nativemenu::Panel::Menu;
    screen.browse = std::move(browse);
}

// `rejoin`: a one-press rejoin under way on this machine (online_rejoin.h), its card's facts; null for every other entry.
// `looks`: each listed host's pick as this machine shows it (null: names only).
inline nativemenu::Screen LobbyScreen(autopilot::OnlineEntryPhase phase, int mode, bool host, int selectedStage,
                                      int rematchStage, const Browser& browser,
                                      online_sessions::InviteStatus invite = online_sessions::InviteStatus::Waiting,
                                      int lobbyStage = -1, const online_rejoin::Card* rejoin = nullptr,
                                      const HostLooks* looks = nullptr) {
    using Phase = autopilot::OnlineEntryPhase;
    using InviteStatus = online_sessions::InviteStatus;
    nativemenu::Screen screen;
    screen.panel = nativemenu::Panel::Waiting;
    screen.owner = "ONLINE CO-OP";
    const auto action = [&](std::string key, std::string title, std::string help) {
        nativemenu::Item row{std::move(title), std::move(help), false, 0, "radio"};
        row.key = std::move(key);
        screen.items.push_back(std::move(row));
    };
    const std::string arena = rematchStage >= 0 ? online_maps::Name(rematchStage) :
                              host ? online_maps::Name(selectedStage) : "the host's arena";
    switch (phase) {
        case Phase::Idle: break;
        case Phase::Connecting:
            if (rejoin && !rejoin->host && mode == 2) {
                // N5 "press": WAITING FOR <HOST> while their lobby is not listed, REJOIN <HOST>'S RUN (A) once it is. RE5's
                // own list holds the one row the run's filter lets through, so A there is RE5's join and B its cancel.
                const bool found = browser.state == State::Browsing && browser.count > 0;
                if (browser.state == State::Joining) {
                    screen.header = "REJOINING";
                    screen.empty_help = "Connecting to " + rejoin->name + "'s lobby of your saved run.";
                    break;
                }
                screen.header = online_rejoin::Title(*rejoin, found, found ? browser.rows[0].Text() : std::string());
                if (found) {
                    action("rejoin", "REJOIN", online_rejoin::Line(*rejoin, true) + "\nA: go on with your saved run together.");
                    screen.items.back().button = "A";
                    if (online_maps::Supported(browser.rows[0].stage)) screen.items.back().stage = browser.rows[0].stage;
                }
                action("back", "NOT NOW", (found ? std::string() : online_rejoin::Line(*rejoin, false) + "\n") +
                                              (found ? std::string("B: back to Online Co-op. CONTINUE ONLINE RUN stays there.")
                                                     : online_rejoin::WaitingHelp(*rejoin)));
                screen.items.back().button = "B";
            } else if (mode == 6) {
                if (browser.state == State::Joining || invite == InviteStatus::Loading || invite == InviteStatus::Ready) {
                    screen.header = "JOINING PRIVATE PARTY";
                    screen.empty_help = "Connecting to your friend's Rogue lobby.";
                } else {
                    screen.header = "JOIN A PRIVATE PARTY";
                    action("friends", "OPEN STEAM FRIENDS", "Accept your partner's RE5 invitation in Steam, then return here.");
                }
            } else if (host && rejoin && rejoin->host) {
                screen.header = online_rejoin::Title(*rejoin, false);
                screen.empty_help = online_rejoin::HostingHelp(*rejoin);
            } else if (host) {
                screen.header = mode == 4 ? "PRIVATE PARTY" : "PUBLIC LOBBY";
                screen.empty_help = "Opening your lobby on Steam.";
            } else if (browser.state == State::Joining) {
                screen.header = "JOINING HOST";
                screen.empty_help = "Connecting to the selected Rogue lobby.";
                // q-joining: the host's card with the steps, when the row it chose is known.
                if (browser.joining.name[0] != '\0')
                    JoiningCard(screen, browser.joining, 0, looks ? &looks->joining : nullptr, JoinStep(browser.nativeState), {});
            } else {
                screen.header = mode == 1 ? "QUICK JOIN" : "BROWSE HOSTS";
                auto browse = std::make_shared<nativemenu::Browse>();
                screen.panel = nativemenu::Panel::Menu;
                const int count = browser.state == State::Browsing ? std::clamp(browser.count, 0, kMaxRows) : 0;
                int joinable = 0;
                for (int i = 0; i < count; ++i) joinable += browser.rows[static_cast<std::size_t>(i)].Available() ? 1 : 0;
                if (browser.state != State::Browsing) {
                    browse->status = "SEARCHING STEAM WORLDWIDE";
                    browse->statusLine = "Looking for Rogue lobbies.";
                    browse->searching = true;
                } else if (mode == 1 && browser.quickRow >= 0 && browser.quickRow < count) {
                    // q-quick: the host it picked, a moment before it joins (B cancels).
                    const int seconds = std::max(1, (browser.quickLeftMs + 999) / 1000);
                    JoiningCard(screen, browser.rows[static_cast<std::size_t>(browser.quickRow)], browser.quickRow,
                                looks ? &looks->rows[static_cast<std::size_t>(browser.quickRow)] : nullptr, -1,
                                "JOINING IN " + std::to_string(seconds));
                    screen.header = "QUICK JOIN";
                    break;
                } else if (mode == 1 && browser.fourthSeat) {
                    browse->status = browser.offerWider ? "NO THREE-PLAYER ROOM YET" : "LOOKING FOR 3 OF 4";
                    browse->statusLine = browser.offerWider ? "A  Search all rooms     B  Back" : "Looking for the last open seat.";
                    browse->searching = !browser.offerWider;
                    if (browser.offerWider) {
                        action("wider", "SEARCH ALL ROOMS", "Join the best connection with a free seat.");
                        screen.items.back().button = "A";
                    }
                } else if ((mode == 1 && joinable == 0) || count == 0) {
                    // q-empty: nobody to join yet; A hosts a public lobby, the search goes again by itself.
                    browse->status = "NO HOSTS RIGHT NOW";
                    browse->statusLine = browser.searchInMs >= 0
                                             ? "Searching again in " + std::to_string(std::max(1, (browser.searchInMs + 999) / 1000)) + " s"
                                             : "Searching again";
                    action("hostpublic", "HOST PUBLIC", "Open your own public lobby: your partner finds it in Browse Hosts.");
                    screen.items.back().button = "A";
                    action("refresh", "SEARCH NOW", "Search Steam for Rogue lobbies again.");
                    screen.items.back().button = "Y";
                } else if (mode == 1) {
                    browse->status = "CHECKING CONNECTIONS";
                    browse->statusLine = "Picking the host with the best connection.";
                    browse->searching = true;
                } else {
                    // B1 "list": each host, best connection first (B4), other versions greyed (B5).
                    for (const int i : DisplayOrder(browser.rows, count)) {
                        const auto& hostRow = browser.rows[static_cast<std::size_t>(i)];
                        browse->hosts.push_back(BrowseHostOf(hostRow, i, looks ? &looks->rows[static_cast<std::size_t>(i)] : nullptr));
                        const auto& h = browse->hosts.back();
                        action("host/" + std::to_string(i), h.name, h.blocked.empty() ? "Join this host's Rogue run." : hostRow.Full() ? "All seats are taken." :
                               "Both players need the same Rogue version and files.");
                        auto& item = screen.items.back();
                        item.stage = h.stage;
                        item.portrait = h.portrait;
                        item.locked = !h.blocked.empty();
                        if (h.ping >= 0) item.detail = std::to_string(h.ping) + " ms";
                    }
                    screen.owner = std::to_string(count) + (count == 1 ? " HOST" : " HOSTS") + "   BEST PING FIRST";
                    screen.chooseWord = "Join";
                }
                screen.browse = std::move(browse);
            }
            break;
        case Phase::ChoosingStage:
        case Phase::Starting: {
            screen.header = phase == Phase::Starting ? "STARTING ARENA" : "PREPARING ARENA";
            screen.empty_help = "Loading " + arena + ".";
            // The loading card: the arena's picture (the guest's first from the host's lobby data).
            screen.stage = rematchStage >= 0 ? rematchStage : host ? selectedStage : lobbyStage;
            screen.loading = true;
            break;
        }
        case Phase::WaitingForPartner:
            if (rematchStage >= 0) {
                screen.header = "NEXT ARENA";
                screen.empty_help = "Getting both players ready for " + arena + ".";
                screen.stage = rematchStage;
                screen.loading = true;
            } else if (host && mode == 4) {
                screen.header = "PRIVATE PARTY";
                action("invite", "INVITE A FRIEND", "Choose your partner in Steam. Your arena starts when they join.");
            } else {
                screen.header = "ROGUE LOBBY";
                screen.empty_help = host && rejoin && rejoin->host ? rejoin->name + "'s game finds this lobby and rejoins with one press."
                                    : host ? "Your partner can join with Browse Hosts or Quick Join." : "Connected. Getting both players ready.";
            }
            break;
        case Phase::Failed:
            if (rejoin && !rejoin->host && mode == 2) {
                // The rejoin's own retry (online_rejoin::Wait): this card shows a moment, then the search starts again.
                screen.header = "NOT REJOINED YET";
                action("back", "NOT NOW", "Looking for " + rejoin->name + " again in a moment.\nB: back to Online Co-op.");
                screen.items.back().button = "B";
            } else if (mode == 6 && invite == InviteStatus::Incompatible) {
                screen.header = "ROGUE BUILD MISMATCH";
                action("back", "BACK TO ONLINE CO-OP", "Both players need the same Rogue version and gameplay files.");
            } else if (mode == 6 && invite == InviteStatus::Unavailable) {
                screen.header = "INVITED LOBBY UNAVAILABLE";
                action("back", "BACK TO ONLINE CO-OP", "Ask your host to keep the private party open and send a fresh invite.");
            } else if (browser.timedOut) {
                screen.header = "HOST SEARCH TIMED OUT";
                action("back", "BACK TO ONLINE CO-OP", "Close this search and try again.");
            } else {
                screen.header = "LOBBY UNAVAILABLE";
                action("back", "BACK TO ONLINE CO-OP", "Return to the Rogue menu to try again.");
            }
            break;
        case Phase::Returning:
            screen.header = "LEAVING LOBBY";
            screen.empty_help = "Returning to Online Co-op.";
            break;
    }
    return screen;
}

}  // namespace rmre5::online_lobby
