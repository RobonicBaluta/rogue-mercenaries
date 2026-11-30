#pragma once

#include "online_maps.h"
#include <cstdint>

namespace rmre5::online_maps {

// The native Duo session must survive replay, but the game work and players
// have to belong to a newly observed match before restoring a run.
enum class Transfer { OldMatch, Loading, NewMatch, WrongSession, WrongStage, TimedOut };
struct Replay {
    std::uintptr_t session;
    int previousGeneration;
    int destination;
    double deadline;
    int origin = -1;  // the stage being left (-1: unknown)

    Transfer Observe(std::uintptr_t live, bool inMatch, int generation, int stage, double now) const {
        if (now >= deadline) return Transfer::TimedOut;
        if (live && live != session) return Transfer::WrongSession;
        if (!inMatch || !live) return Transfer::Loading;
        if (generation == previousGeneration) return Transfer::OldMatch;
        if (stage != destination || generation != previousGeneration + 1) return Transfer::WrongStage;
        return Transfer::NewMatch;
    }

    // A newer match on the stage being left, for another destination, is that match coming back as it ends (2026-11-30
    // 11:56:44: its countdown read 58.9 s again with its players still there, and the change to Public Assembly stopped,
    // "Duo loaded a different arena than the route vote"): the change waits on with that match as its base. True when so.
    bool StaleOrigin(int generation, int stage) {
        if (origin < 0 || origin == destination || stage != origin || generation == previousGeneration) return false;
        previousGeneration = generation;
        return true;
    }
};
}
