#pragma once

// The Quartermaster's Bet online (2026-12-22, card E, "Online: the rest of the run"; the user's "whatever is left from the
// solo so it is more like it"). Solo's rules (round_bet.h): no ammo drops in the next arena (Double or nothing: no herbs
// either), and at the clear every round in the team's guns and bags pays. Online each PC keeps its own drops out (its own
// ground items: world.cpp SetDropBlock) and counts its own player's rounds; the guest's count reaches the host in its crates'
// message (online_supply.h), the host's run pays both together (one bet, one pay, as split screen's) and its heartbeat's stop
// block says the bet and the team's count to both PCs (netprobe::ArenaStop kRounds). No engine here.

#include <array>
#include <cstdint>

#include "round_bet.h"

namespace rmre5::online_bet {

// Which drops this PC keeps out. The stop's choice arms it on both PCs (online_stage_intermission.inc ApplyLocalStop) for the
// arena after it: that stage's own items are made as it loads, before the host's heartbeat says anything. Once an arena of
// another epoch than the one at arming runs and its heartbeat came, the heartbeat's stop block says it (its bet's flags, or
// none): the arming is spent.
struct Watch {
    bool armed = false;
    bool armedAmmo = false, armedHerbs = false;
    std::uint64_t armedAt = 0;  // the arena epoch when it was armed (the arena before the stop's)

    void Arm(bool ammo, bool herbs, std::uint64_t epochNow) {
        armed = ammo || herbs;
        armedAmmo = ammo;
        armedHerbs = herbs;
        armedAt = epochNow;
    }
    // `fighting` an arena of `epoch` runs and `heard` its heartbeat came; `ammo`/`herbs` its stop block's flags.
    roundbet::DropBlock Now(bool fighting, std::uint64_t epoch, bool heard, bool ammo, bool herbs) {
        if (fighting && heard && epoch != armedAt) armed = false;
        roundbet::DropBlock b;
        if (armed) {
            b.ammo = armedAmmo;
            b.healing = armedHerbs;
        }
        if (fighting && heard) {
            b.ammo = b.ammo || ammo;
            b.healing = b.healing || herbs;
        }
        return b;
    }
    void Reset() { *this = {}; }
};

// The team's rounds the host's run pays: the host's own count and the guest's as its last crates' message said it (-1: not
// heard). A count this PC could not read (-1) is no count: the last one noted stands. The guest's unheard: the host's alone
// (`guestHeard` false says so for the log).
struct Team {
    int rounds = -1;
    bool guestHeard = false;
};
inline Team TeamRounds(int host, int guest) {
    if (host < 0) return {};
    if (guest < 0) return {host, false};
    return {host + guest, true};
}

// The guest's rounds the host goes by: its last count heard in this arena (`epoch`). A message without one (-1: the guest's
// PC could not count, or not yet) keeps it, so the team's count never drops to the host's alone once the guest's was heard; a
// new arena starts unheard (the guest says -1 between arenas, and two bets never come in a row).
struct GuestHeard {
    std::uint64_t epoch = 0;
    int rounds = -1;
    int Note(std::uint64_t now, int heard) {
        if (epoch != now) {
            epoch = now;
            rounds = -1;
        }
        if (heard >= 0) rounds = heard;
        return rounds;
    }
};

// Retain each PC's last usable count independently. Never carry a count over to the next arena.
struct GuestCounts {
    std::array<GuestHeard, 3> guests{};
    void Note(int peer, std::uint64_t epoch, int rounds) {
        if (peer >= 0 && peer < 3) guests[peer].Note(epoch, rounds);
    }
    int Total(std::uint64_t epoch, int players) const {
        if (!epoch || players < 2 || players > 4) return -1;
        int total = -1;
        for (int p = 0; p < players - 1; ++p) {
            if (guests[p].epoch != epoch || guests[p].rounds < 0) continue;
            if (total < 0) total = 0;
            total += guests[p].rounds;
        }
        return total;
    }
};

}  // namespace rmre5::online_bet
