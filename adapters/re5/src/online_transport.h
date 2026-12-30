#pragma once

#include "online_match_roster.h"

namespace rmre5::online_transport {

// NetworkSession::update iterates all 16 connections, including the host's own slot.
// A null connection is skipped. A non-null connection with a zero vtable faults at 00417F11
// and again in the later pass at 00418D60. Detach only a confirmed, unchanged dead entry.
inline constexpr std::uintptr_t kConnection = 0x508C4, kSlotStride = 0x2170;
template<class Read, class Detach>
unsigned DetachDeadConnections(std::uintptr_t session, Read read, Detach detach) {
    unsigned lost = 0;
    for (int i = 0; session && i < match_check::kMembers; ++i) {
        const auto entry = session + i * kSlotStride + kConnection;
        std::uintptr_t connection = 0, table = 0;
        if (!read(entry, connection) || !connection || !read(connection, table) || table) continue;
        if (read(connection, table) && !table && detach(entry, connection)) lost |= 1u << i;
    }
    return lost;
}

// RE5's Steam manager names players by member ID. NetworkSession routes by a
// connection index local to this machine. In particular, connection 0 can be
// this guest, even though member 0 is the host.
struct Connection {
    std::uint8_t active = 0;
    std::uint8_t member = 0xFF;
};
static_assert(sizeof(Connection) == 2);

struct Table {
    std::uint8_t local = 0xFF;
    std::array<Connection, match_check::kMembers> slots{};
};

inline int Destination(const online_roster::Group& group, int peer, int localMember, const Table& table) {
    constexpr int none = online_roster::kNowhere;
    if (group.players < 2 || group.players > online_roster::kMaxPlayers) return none;
    const int member = online_roster::Destination(group, peer);
    if (group.Pair()) return member; // original -2 broadcast, including pre-match lobby traffic
    if (member < 0 || member == localMember || localMember < 0 || localMember >= match_check::kMembers ||
        group.localRunSeat < 0 || group.localRunSeat >= group.players ||
        group.members[group.localRunSeat] != localMember || table.local >= table.slots.size() ||
        !table.slots[table.local].active || table.slots[table.local].member != localMember) return none;
    int destination = none;
    for (int i = 0; i < match_check::kMembers; ++i) {
        const auto& slot = table.slots[i];
        if (!slot.active) continue;
        if (slot.member == localMember && i != table.local) return none;
        if (slot.member != member) continue;
        if (destination != none) return none; // ambiguous during a join or leave
        destination = i;
    }
    return destination;
}

}  // namespace rmre5::online_transport
