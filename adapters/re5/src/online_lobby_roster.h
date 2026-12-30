#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "online_lobby_input.h"

namespace rmre5::online_sessions {

// Display data only. Native seat state and the lobby handshake still control the start.
struct LobbySeat {
    std::string name;  // encoded as PartnerName()
    std::string wear;  // character/skin
    int ping = -1;
    bool ready = false;
    bool present = false;
    std::string perks, bingo, build, crate, look;
    std::uint64_t member = 0;
};

namespace lobby_roster {

// The original trial key remains "4" for fresh trials. A saved group's rejoin
// has a separate capacity so an invitation never treats it as an open trial.
inline int Capacity(std::string_view trial, std::string_view saved) {
    if (saved == "3") return 3;
    return saved == "4" || trial == "4" ? 4 : 2;
}

// Steam enumeration order is unrelated to RE5 seat numbers. Rebuild on each
// sample, suppressing ambiguous seats until the member claims agree again.
struct Sample {
    std::array<LobbySeat, 4> seats{};
    unsigned seen = 0;

    LobbySeat* Claim(int slot, bool owner, int mine, int capacity) {
        if (slot < 0 || slot >= capacity || slot >= 4 || slot == mine || (slot == 0) != owner) return nullptr;
        const unsigned bit = 1u << slot;
        if (seen & bit) {
            seats[slot] = {};
            return nullptr;
        }
        seen |= bit;
        seats[slot].present = true;
        return &seats[slot];
    }
};

// Include the seat in READY so a delayed update from a previous seat is ignored.
inline bool Ready(std::string_view text, int slot) {
    return text.size() == 2 && text[0] == '0' + slot && text[1] == '1';
}

// A blank sample is a Steam update still in flight. The normal handshake remains authoritative.
inline int Mismatch(const std::array<LobbySeat, 4>& seats, std::string_view build, unsigned present) {
    if (!build.empty()) for (int i = 0; i < 4; ++i)
        if ((present & (1u << i)) && seats[i].present && !seats[i].build.empty() && seats[i].build != build) return i;
    return -1;
}

inline std::string LeaveLine(int mine, unsigned present) {
    if (mine == 0) return "P1 leaves and closes the lobby for everyone. Press again to leave.";
    std::string others;
    for (int i = 0; i < 4; ++i) {
        if (i == mine || !(present & (1u << i))) continue;
        if (!others.empty()) others += ", ";
        others += "P" + std::to_string(i + 1);
    }
    return "P" + std::to_string(mine + 1) + " leaves. Still here - " + others + ". Press again to leave.";
}

inline std::string RuleLine(int arena, bool unranked, bool resume) {
    const bool test = !resume && arena > 1;
    return std::string(resume ? "RESUME" : test ? "TEST" : "CO-OP TRIAL") + " / A" + std::to_string(arena) +
        (test || unranked ? " / NO POST" : " / RANKED");
}

// No Steam identities or player names go into a public search result.
inline std::string Kits(const std::array<LobbySeat, 4>& seats) {
    std::string out;
    for (const auto& seat : seats) {
        if (seat.present && !seat.wear.empty() && seat.wear.size() <= 100 && seat.perks.size() <= 200 &&
            seat.wear.find_first_of("|;") == std::string::npos && seat.perks.find_first_of("|;") == std::string::npos)
            out += seat.wear + "|" + seat.perks;
        out += ';';
    }
    return out;
}

inline std::array<LobbySeat, 4> ReadKits(std::string_view text) {
    std::array<LobbySeat, 4> out{};
    if (text.size() > 1210) return out;
    for (auto& seat : out) {
        const auto next = text.find(';');
        if (next == text.npos) return {};
        const auto part = text.substr(0, next);
        text.remove_prefix(next + 1);
        if (part.empty()) continue;
        const auto bar = part.find('|');
        if (!bar || bar > 100 || part.size() - bar - 1 > 200 || part.find('|', bar + 1) != part.npos) return {};
        seat.wear = part.substr(0, bar);
        seat.perks = part.substr(bar + 1);
        seat.present = true;
    }
    return text.empty() ? out : std::array<LobbySeat, 4>{};
}

struct Row {
    int mine;
    unsigned present;
    unsigned ready;
    int Players() const { return autopilot::entry::Party{present, 0}.Players(); }
    bool Occupied(int slot) const { return (present & (1u << slot)) != 0; }
    bool IsReady(int slot) const { return (ready & (1u << slot)) != 0; }
};

// Keep holes where RE5 has them. Steam member data may outlive a departing guest.
// The native guest mask omits the host and may lag this PC's own choice.
inline Row Describe(int capacity, bool host, int slot, bool localReady, autopilot::entry::Party native, int partner,
                    const std::array<LobbySeat, 4>& members) {
    const int mine = host ? 0 : (slot > 0 && slot < capacity ? slot : 1);
    const unsigned self = 1u << mine;
    unsigned present = (native.present | 1u | self) & ((1u << capacity) - 1u);
    unsigned ready = native.ready & ~1u;
    // The pair mirror can report P2 before its seat is copied into game work.
    if (host && !native.Group() && partner >= 0 && !(present & 2u)) {
        present |= 2u;
        if (partner == 2) ready |= 2u;
    }
    if (!host && members[0].ready) ready |= 1u;
    return {mine, present, (ready & present & ~self) | (localReady ? self : 0u)};
}

}  // namespace lobby_roster
}  // namespace rmre5::online_sessions
