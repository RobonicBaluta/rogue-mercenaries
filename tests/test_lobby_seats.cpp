// Rogue lobbies out of RE5's own lobby search (adapters/re5/src/lobby_seats.h; desk online-2, the Online: The Next Things
// workshop, V1 "hide"): what a game without the mod finds and what a Rogue search finds, through a stand-in for Steam's
// numerical filters (a lobby without the key is left out, as with a string filter).
#include <catch_amalgamated.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../adapters/re5/src/lobby_seats.h"

namespace ls = rmre5::lobbyseats;

namespace {
using Data = std::map<std::string, std::string>;

// A host's game: RE5's own writes, through the mod's rules when the lobby is a Rogue one.
struct Host {
    Data lobby;
    bool hidden = false;
    void Set(const std::string& key, const std::string& value) {
        const auto writes = ls::HostWrites(key, value, hidden);
        if (writes.empty()) lobby[key] = value;
        for (const auto& w : writes) lobby[w.key] = w.value;
    }
    // RE5 makes the lobby (0x0040E580: max and open seats), then a partner takes a seat (consumeSlots).
    void Make(int seats) {
        Set("SlotPublicMax", std::to_string(seats));
        Set(ls::kSeatKey, std::to_string(seats - 1));
        Set("RogueMercenariesListed", "1");
    }
};

bool Passes(const Data& lobby, const ls::Filter& f) {
    const auto it = lobby.find(f.key);
    if (it == lobby.end() || it->second.empty()) return false;
    const int v = std::stoi(it->second);
    switch (f.comparison) {
        case -2: return v <= f.value;
        case -1: return v < f.value;
        case 0: return v == f.value;
        case 1: return v > f.value;
        case 2: return v >= f.value;
        case 3: return v != f.value;
    }
    return false;
}

// RE5's search: "SlotPublicOpen" at least 1, through the mod's rules on a Rogue search.
bool Found(const Data& lobby, bool rogueSearch, int need = 1) {
    auto filters = ls::SearchFilters(ls::kSeatKey, need, ls::kAtLeast, rogueSearch);
    if (filters.empty()) filters.push_back({ls::kSeatKey, need, ls::kAtLeast});
    for (const auto& f : filters)
        if (!Passes(lobby, f)) return false;
    return true;
}

// A game's read of the seats: the Rogue key first when the mod is there.
std::string Seats(const Data& lobby, bool mod) {
    if (mod && ls::ReadsRogueSeats(ls::kSeatKey)) {
        const auto it = lobby.find(ls::kRogueSeatKey);
        if (it != lobby.end() && !it->second.empty()) return it->second;
    }
    const auto it = lobby.find(ls::kSeatKey);
    return it == lobby.end() ? std::string() : it->second;
}
}  // namespace

TEST_CASE("a Rogue lobby is never found by RE5's own search, always by a Rogue search while a seat is open", "[online][lobby-seats]") {
    Host rogue;
    rogue.hidden = true;
    rogue.Make(2);
    CHECK(rogue.lobby.at(ls::kSeatKey) == "0");
    CHECK(rogue.lobby.at(ls::kRogueSeatKey) == "1");
    CHECK_FALSE(Found(rogue.lobby, false));        // a game without the mod: never offered
    CHECK(Found(rogue.lobby, true));               // a Rogue search finds it
    CHECK(Seats(rogue.lobby, true) == "1");        // and RE5's own count there reads the real seats
    CHECK(Seats(rogue.lobby, false) == "0");       // a game without the mod reads it full
    // The partner takes the seat (consumeSlots writes 0): full for everyone.
    rogue.Set(ls::kSeatKey, "0");
    CHECK_FALSE(Found(rogue.lobby, true));
    CHECK_FALSE(Found(rogue.lobby, false));
    // The partner leaves: open again, for Rogue searches only.
    rogue.Set(ls::kSeatKey, "1");
    CHECK(Found(rogue.lobby, true));
    CHECK_FALSE(Found(rogue.lobby, false));
    // The host leaves (0x004135C8 writes ""): both keys cleared.
    rogue.Set(ls::kSeatKey, "");
    CHECK(rogue.lobby.at(ls::kSeatKey).empty());
    CHECK(rogue.lobby.at(ls::kRogueSeatKey).empty());
    CHECK_FALSE(Found(rogue.lobby, true));
}

TEST_CASE("a lobby that isn't a Rogue one is as RE5 makes it; other keys and other searches are untouched", "[online][lobby-seats]") {
    Host plain;
    plain.Make(2);
    CHECK(plain.lobby.at(ls::kSeatKey) == "1");
    CHECK(plain.lobby.count(ls::kRogueSeatKey) == 0);
    CHECK(Found(plain.lobby, false));
    CHECK(Seats(plain.lobby, true) == "1");  // the mod's read falls back to RE5's key
    CHECK(ls::HostWrites("SlotPublicMax", "2", true).empty());
    CHECK(ls::HostWrites("SearchKey0", "3", true).empty());
    CHECK(ls::HostWrites(ls::kSeatKey, "1", false).empty());
    CHECK(ls::SearchFilters("SearchKey0", 3, 0, true).empty());
    CHECK(ls::SearchFilters(ls::kSeatKey, 1, ls::kAtLeast, false).empty());
    CHECK_FALSE(ls::ReadsRogueSeats("SlotPublicMax"));
    // A Rogue search keeps RE5's own ask (its value and comparison) on the Rogue key.
    const auto filters = ls::SearchFilters(ls::kSeatKey, 2, ls::kAtLeast, true);
    REQUIRE(filters.size() == 2);
    CHECK(filters[0] == ls::Filter{ls::kSeatKey, 0, ls::kAtLeast});
    CHECK(filters[1] == ls::Filter{ls::kRogueSeatKey, 2, ls::kAtLeast});
}
