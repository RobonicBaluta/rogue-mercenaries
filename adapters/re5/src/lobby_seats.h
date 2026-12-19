#pragma once

// Rogue lobbies out of RE5's own lobby search (desk online-2, the Online: The Next Things workshop, V1 "hide": "Players
// without the mod never find a Rogue lobby: it is hidden from RE5's own search"; 2026-12-19). This header holds the rules
// only, with no game or Steam call, so the tests run them; online_sessions.cpp applies them: the host's writes and every
// read in ISteamMatchmaking's GetLobbyData and SetLobbyData, the search by lowering RE5's own floor in its search
// conditions for a Rogue search's call and asking for the Rogue key itself (read from the dump on 2026-12-19, re5dx9 Steam
// build 11465250):
//
// - RE5's search (moveSearchSession 0x0040EB80) asks Steam for lobbies whose "SlotPublicOpen" is at least 1 (the numerical
//   filter, ISteamMatchmaking +0x18, comparison 2: k_ELobbyComparisonEqualToOrGreaterThan; at least +0x13234 when the
//   search's flag 8 is set; the menus' search conditions, 0x74 bytes copied to +0x13230 by the manager's slot at 0x010A5BB0,
//   0x00413820), then its "SearchKey%d" filters. A game without the mod searches this way.
// - The host writes "SlotPublicOpen" (SetLobbyData, +0x50) as the lobby is made (0x0040E9DA), as a seat is taken or freed
//   (consumeSlots 0x00413159) and as it is left (0x004135C8, with ""). Only those three.
// - A searching game reads it back from each result (GetLobbyData, +0x4C; 0x0041087C) to count the seats.
//
// So a Rogue host's lobby publishes "SlotPublicOpen" as 0, which no search of RE5's own matches, and its real open seats
// under "RogueMercenariesOpen". A Rogue search (the one whose Rogue filter went on: online_sessions FilterRogueSearch) asks
// for "SlotPublicOpen" at least 0 and "RogueMercenariesOpen" as RE5 asked for "SlotPublicOpen"; every read of
// "SlotPublicOpen" in a game with the mod gives "RogueMercenariesOpen" when the lobby has it. RE5's own code on both sides
// sees the real seats; a game without the mod sees a full lobby it is never offered. A host whose game could not take the
// two calls over keeps RE5's seats and copies them under "RogueMercenariesOpen" too: Rogue searches still find it.
//
// Versions apart: a search by a build without this asks for "SlotPublicOpen" at least 1 and never lists a host with it;
// a search with it asks for "RogueMercenariesOpen", which a host without it does not say. Both lists lose the other's grey
// row once, at this upgrade.

#include <string>
#include <string_view>
#include <vector>

namespace rmre5::lobbyseats {

inline constexpr char kSeatKey[] = "SlotPublicOpen";              // RE5's own (its search's filter)
inline constexpr char kRogueSeatKey[] = "RogueMercenariesOpen";   // a Rogue lobby's real open seats
inline constexpr char kHiddenSeats[] = "0";                       // what RE5's own search sees: never at least 1
inline constexpr int kAtLeast = 2;                                // k_ELobbyComparisonEqualToOrGreaterThan
inline constexpr int kAnySeats = 0;                               // a Rogue search's floor on kSeatKey

struct Write {
    std::string key;
    std::string value;
    bool operator==(const Write&) const = default;
};

// The host's write of `key` = `value` to a lobby: the writes to make instead (none: the write as it is). `hidden`: a Rogue
// lobby this game made. Its seats go under kRogueSeatKey and RE5's key says 0; leaving ("" for both) clears both.
inline std::vector<Write> HostWrites(std::string_view key, std::string_view value, bool hidden) {
    if (!hidden || key != kSeatKey) return {};
    return {Write{kRogueSeatKey, std::string(value)}, Write{kSeatKey, value.empty() ? std::string() : std::string(kHiddenSeats)}};
}

struct Filter {
    std::string key;
    int value = 0;
    int comparison = 0;
    bool operator==(const Filter&) const = default;
};

// A numerical filter RE5's search adds: the filters to add instead (none: as it is). `rogueSearch`: the search whose Rogue
// filter went on. RE5's floor on its own key becomes 0 (every Rogue lobby has 0 there) and RE5's ask moves to kRogueSeatKey.
inline std::vector<Filter> SearchFilters(std::string_view key, int value, int comparison, bool rogueSearch) {
    if (!rogueSearch || key != kSeatKey) return {};
    return {Filter{kSeatKey, kAnySeats, kAtLeast}, Filter{kRogueSeatKey, value, comparison}};
}

// A read of `key` from a lobby: whether kRogueSeatKey is read first (and given when the lobby has it).
inline bool ReadsRogueSeats(std::string_view key) { return key == kSeatKey; }

}  // namespace rmre5::lobbyseats
