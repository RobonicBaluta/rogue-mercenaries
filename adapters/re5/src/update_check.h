#pragma once

// "A new version is out" (roadmap a-mod-launcher; the user's answer on the "A mod launcher" workshop, 2026-12-17: a card in
// the game): once a start, Rogue Launcher's server is asked for its newest versions (rm/launcher.h kLatestPath) on a thread
// of its own, so the game never waits on the network. Windows' own HTTPS client (winhttp.dll, loaded then, as
// leaderboard_net.cpp loads it). The request carries nothing of the player's: a GET with the mod's version as its client
// name. update_notice.inc decides on the card.

#include <optional>
#include <string>

namespace rmre5::updatecheck {

/// Starts the one request of this game start (later calls do nothing).
void Start();
/// Once the answer came: its text when the server answered 200, "" when it didn't (no connection, another status); then
/// std::nullopt again. std::nullopt while it is under way or before Start.
std::optional<std::string> Take();

}  // namespace rmre5::updatecheck
