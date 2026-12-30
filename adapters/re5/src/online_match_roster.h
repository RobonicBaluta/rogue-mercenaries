#pragma once

// Translate RE5's player slots into run seats once, at the beginning of a match.
// Both sides include the same ordered member/slot pairs in their RMH3 hello.
#include "match_check.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace rmre5::online_roster {
inline constexpr int kMaxPlayers = match_check::kSeats;
inline constexpr int kMaxPeers = kMaxPlayers - 1;
inline constexpr int kNowhere = -100;
using Roster = std::array<std::uint8_t, kMaxPlayers>;

inline std::string PlayerLabel(int seat) { return "P" + std::to_string(seat + 1); }

struct Group {
    int players = 2;
    int localRunSeat = -1;
    Roster members{255, 255, 255, 255};
    std::array<int, kMaxPlayers> seats{-1, -1, -1, -1};

    bool Pair() const { return players == 2; }
    int MissingPlayer(unsigned seen) const {
        if (players > 2 && players <= kMaxPlayers)
            for (int seat = 0; seat < players; ++seat)
                if (!(seen & (1u << seat))) return seat;
        return -1;
    }
    bool Host() const { return localRunSeat == 0; }
    int Peers() const { return Host() ? players - 1 : 1; }
    int RemoteSeat(int peer) const { return Host() ? peer + 1 : 0; }
    // Only the host forwards a signal. A guest cannot name another sender, or hear itself back.
    int SignalSeat(bool host, int peer, int relayed) const {
        if (peer < 0 || peer >= (host ? players - 1 : 1)) return -1;
        if (!relayed) return host ? peer + 1 : 0;
        if (host || Pair() || relayed < 1 || relayed >= players || relayed == localRunSeat) return -1;
        return relayed;
    }
    // Pairs use zero for absence. A trio can also use native slot zero, provided all
    // three human seats are bound elsewhere. Never borrow a temporarily absent human.
    bool CanAddBackup(int slot) const {
        if (players == 2) return slot > 0 && slot < kMaxPlayers && RunSeat(slot) < 0;
        if (players != 3 || slot < 0 || slot >= kMaxPlayers) return false;
        for (int i = 0; i < players; ++i)
            if (RunSeat(seats[i]) != i) return false;
        return RunSeat(slot) < 0;
    }
    template<class Empty>
    int BackupSlot(int wanted, Empty empty) const {
        for (int slot = 0; slot < kMaxPlayers; ++slot)
            if ((wanted < 0 || wanted == slot) && CanAddBackup(slot) && empty(slot)) return slot;
        return -1;
    }
    int RunSeat(int slot) const {
        if (slot >= 0 && slot < kMaxPlayers)
            for (int i = 0; i < players; ++i)
                if (seats[i] == slot) return i;
        return -1;
    }
};

// Preserve RE5 broadcast (-2) for the original pair protocol. Never send a group's private data to a missing peer.
inline int Destination(const Group& g, int peer) {
    if (peer < 0 || peer >= g.Peers()) return kNowhere;
    if (g.Pair()) return -2;
    const int seat = g.RemoteSeat(peer);
    return seat < kMaxPlayers && g.members[seat] < match_check::kMembers ? g.members[seat] : kNowhere;
}

inline int PeerFor(const Group& g, std::uint8_t member) {
    if (member >= match_check::kMembers) return -1;
    // Pair sends still broadcast, but once the native roster is bound only that partner may reply.
    if (g.Pair()) return g.localRunSeat < 0 || g.members[g.RemoteSeat(0)] == member ? 0 : -1;
    for (int p = 0; p < g.Peers(); ++p)
        if (Destination(g, p) == member) return p;
    return -1;
}

// RE5 keeps the seated bit for a while after a slot goes empty, gone or removed.
inline bool ActiveSeat(int state) { return state == 1 || state == 2; }

// Menus can ask before the handshake. Guest seats are sorted by native slot, skipping the host and holes.
inline int LobbySeat(const match_check::View& native, int host, int local) {
    if (host < 0 || host >= kMaxPlayers || local < 0 || local >= kMaxPlayers) return -1;
    if (host == local) return 0;
    int seat = 1;
    for (int slot = 0; slot < local; ++slot) {
        if (slot == host) continue;
        if (native.seatState[slot] < 0) return -1;
        if (ActiveSeat(native.seatState[slot])) ++seat;
    }
    return seat;
}

inline bool SavedSeatMatches(const Group& g, bool host, int players, int seat) {
    if (players != g.players) return false;
    if (g.Pair()) return seat == (host ? 0 : 1);
    return seat >= 0 && seat < players && g.localRunSeat == seat && g.Host() == host;
}

inline std::optional<Group> Match(const match_check::View& native, int host, int local) {
    if (host < 0 || host >= kMaxPlayers || local < 0 || local >= kMaxPlayers) return std::nullopt;
    Group g;
    g.players = 0;
    for (int i = -1; i < kMaxPlayers; ++i) {
        if (i == host) continue;
        const int slot = i < 0 ? host : i;
        const auto state = native.seatState[slot];
        if (!ActiveSeat(state)) {
            if (slot == host || slot == local || (state != 0 && state != 3 && state != 5)) return std::nullopt;
            continue;
        }
        const auto member = match_check::SeatMember(native, slot);
        if (member == 255) return std::nullopt;  // still joining, retry before freezing the order
        // A seat in transition must not bind to whichever of two occupants happens to be listed first.
        for (int m = member + 1; m < match_check::kMembers; ++m)
            if ((native.seatByte[m] & 0x83) == (0x80 | slot)) return std::nullopt;
        if (slot == local) {
            if (native.own != member) return std::nullopt;
            g.localRunSeat = g.players;
        }
        g.members[g.players] = member;
        g.seats[g.players++] = slot;
    }
    if (g.players < 2) return std::nullopt;
    return g;
}

inline std::optional<Roster> DescribeSeats(const Group& g) {
    if (g.players < 3 || g.players > kMaxPlayers || g.localRunSeat < 0 || g.localRunSeat >= g.players) return std::nullopt;
    Roster bytes{255, 255, 255, 255};
    unsigned members = 0;
    for (int i = 0; i < g.players; ++i) {
        const auto member = g.members[i];
        if (member >= match_check::kMembers || (members & (1u << member)) || g.RunSeat(g.seats[i]) != i) return std::nullopt;
        bytes[i] = static_cast<std::uint8_t>((member << 2) | g.seats[i]);
        members |= 1u << member;
    }
    return bytes;
}

inline std::string Describe(const Group& g) {
    std::string text = std::to_string(g.players) + " players, local run seat " + std::to_string(g.localRunSeat);
    for (int s = 0; s < g.players; ++s)
        text += ", P" + std::to_string(s + 1) + " slot " + std::to_string(g.seats[s]) + " member " + std::to_string(g.members[s]);
    return text;
}
}  // namespace rmre5::online_roster
