#pragma once

// Which side of its Steam lobby this PC is on. RE5's own menus know it (the entry's role) until the match loads: there the entry
// is over and its role is -1, which "is it the host?" read as no. In the host's log of 2026-12-20, 16:43:22, the second its
// DAILY FOR TWO loaded, the host so published its partner's pick and perks of the day as its own and its session was logged as
// a guest's. The last role of the same lobby stays until the entry says another or the lobby is gone. Pure: mod.cpp feeds it.

#include <cstdint>

namespace rmre5::online_lobby {

struct Role {
    std::uint64_t lobby = 0;
    int role = -1;

    /// `entry`: the entry's role now (0 host, 1 guest, -1 none); `current`: the Steam lobby this PC is in (0 none). The role.
    int Seen(int entry, std::uint64_t current) {
        if (entry >= 0) {
            role = entry;
            lobby = current;
        } else if (current == 0 || current != lobby) {
            role = -1;
            lobby = 0;
        }
        return role;
    }
};

}  // namespace rmre5::online_lobby
