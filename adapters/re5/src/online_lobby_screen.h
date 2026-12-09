#pragma once

#include "native_menu.h"
#include "online_lobby_browser.h"
#include "online_lobby_input.h"
#include "online_maps.h"
#include "online_rejoin.h"
#include "online_sessions.h"

namespace rmre5::online_lobby {

// `rejoin`: a one-press rejoin under way on this machine (online_rejoin.h), its card's facts; null for every other entry.
inline nativemenu::Screen LobbyScreen(autopilot::OnlineEntryPhase phase, int mode, bool host, int selectedStage,
                                      int rematchStage, const Browser& browser,
                                      online_sessions::InviteStatus invite = online_sessions::InviteStatus::Waiting,
                                      int lobbyStage = -1, const online_rejoin::Card* rejoin = nullptr) {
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
            } else {
                screen.header = mode == 1 ? "QUICK JOIN" : "BROWSE HOSTS";
                if (browser.state != State::Browsing) screen.empty_help = "Searching Steam worldwide for compatible Rogue lobbies.";
                else if (browser.count == 0) {
                    action("refresh", "SEARCH AGAIN", mode == 1 ? "No open lobbies yet. Quick Join also retries automatically."
                                                                : "No open lobbies found. Your partner can choose Host Public.");
                } else if (mode == 1) screen.empty_help = "Joining the host with the best connection.";
                else {
                    // M11b C3: each host's arena (its picture on the row), character (its bust with the cursor here) and
                    // Steam's ping estimate, as its lobby published them.
                    screen.panel = nativemenu::Panel::Menu;
                    for (int i = 0; i < std::min(browser.count, kMaxRows); ++i) {
                        const auto& hostRow = browser.rows[i];
                        std::string about;
                        const auto add = [&about](const std::string& part) { about += (about.empty() ? "" : ",   ") + part; };
                        if (!hostRow.who.empty()) add(hostRow.who);
                        if (online_maps::Supported(hostRow.stage)) add(online_maps::Name(hostRow.stage));
                        if (hostRow.ping >= 0) add("ping " + std::to_string(hostRow.ping) + " ms");
                        action("host/" + std::to_string(i), hostRow.DisplayName(i),
                               about.empty() ? "Join this host's Rogue run." : about + "\nJoin this host's Rogue run.");
                        auto& item = screen.items.back();
                        if (online_maps::Supported(hostRow.stage)) item.stage = hostRow.stage;
                        item.portrait = hostRow.portrait;
                        if (hostRow.ping >= 0) item.detail = std::to_string(hostRow.ping) + " ms";
                        else if (hostRow.capacity && hostRow.members <= hostRow.capacity)
                            item.detail = std::to_string(hostRow.members) + " / " + std::to_string(hostRow.capacity);
                    }
                }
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
