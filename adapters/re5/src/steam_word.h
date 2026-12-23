#pragma once

// Steam's word that the partner is gone, weighed against the partner's game still talking (online_steam_word.h; 2026-12-23,
// MrPatriot's report "Seemingly Timed Disconnection Between Players"), and this PC's own connection to Steam's servers.
#include <cstdint>
#include <string>

namespace rmre5::steamword {

// Queues the hooks on RE5's two Steam callbacks that remove a member (before MH_ApplyQueued). False: the code is not the Steam
// build's (another mod changed it): RE5 handles them as before.
bool Install();
// Each game tick (hooks_input's, which runs on when a fault stops the mod's): the held words' outcomes; once a second, "still
// here" to the partner while a Rogue pair shares RE5's session, and whether this PC's Steam is logged on.
void Tick();
// Steam's last word on a player and what became of it, for the connection-lost line ("none" when none came this run).
std::string LastWordText();
// RE5 refused the host's member list as a match started ("match" or "match other", its verdict below 0) within the last `ms`.
bool MatchRefusedWithin(std::uint32_t ms);
// How many times RE5 removed the other member this run ("drop other", "leave other", "kick").
std::uint32_t Removals();

}  // namespace rmre5::steamword
